#pragma once
#include "time_units.hpp"
#include "failure.hpp"
#include "audio.hpp"
#include "output_policy.hpp"
#include "sinks.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <charconv>
#include <cstdio>
#include <memory>
#include <pipewire/pipewire.h>
#include <spa/node/io.h>
#include <spa/param/audio/format-utils.h>
#include <thread>
#include <xcb/xcb.h>

namespace audio {
template <class Mixer> struct Output {
    Mixer &engine;
    pw_thread_loop *loop = nullptr;
    pw_stream *stream = nullptr;
    bool started = false;
    OutputPolicy policy;
    std::atomic<unsigned> streamRate{};
    std::atomic<bool> failed{};
    std::atomic<int64_t> frames{}, audible{};
    // Loop-owned. The control thread copies the snapshot under the loop lock.
    spa_io_position *position = nullptr;
    OutputSnapshot snapshot;
    uint64_t opened{};

    OutputSnapshot read() {
        pw_thread_loop_lock(loop);
        auto result = snapshot;
        pw_thread_loop_unlock(loop);
        return result;
    }

    explicit Output(Mixer &e) : engine(e) {
        pw_init(nullptr, nullptr);
    }

    ~Output() {
        if (started) {
            pw_thread_loop_stop(loop);
            if constexpr (std::is_same_v<Mixer, Engine>) {
                engine.finishOutput(policy);
            }
        }

        if (stream) {
            pw_stream_destroy(stream);
        }

        if (loop) {
            pw_thread_loop_destroy(loop);
        }
        pw_deinit();
    }

    static void process(void *data) {
        auto &self = *static_cast<Output *>(data);
        auto stream = self.stream;
        if constexpr (std::is_same_v<Mixer, Engine>) {
            self.engine.beginCallback();
        }

        auto buf = pw_stream_dequeue_buffer(stream);
        if (!buf) {
            if constexpr (std::is_same_v<Mixer, Engine>) {
                self.engine.skippedBuffer();
            }

            return;
        }

        auto &d = buf->buffer->datas[0];
        constexpr unsigned stride = 2 * sizeof(float);
        unsigned n = d.maxsize / stride;
        if (buf->requested) {
            n = std::min<uint64_t>(n, buf->requested);
        }
        bool skipped = false;
        pw_time time{};
        if (!d.data || !n || pw_stream_get_time_n(stream, &time, sizeof time) < 0 ||
            !time.rate.num || !time.rate.denom || time.now <= 0) {
            skipped = true;
            d.chunk->size = 0;
            buf->size = 0;
        } else {
            auto presentation = origin(time.now / 1000, time.delay, time.rate.num, time.rate.denom,
                                       time.queued + time.buffered, 0);
            std::span<float> samples(static_cast<float *>(d.data), n * 2);
            if constexpr (std::is_same_v<Mixer, Engine>) {
                self.engine.blockFormat(time.rate.num, time.rate.denom, n,
                                        self.streamRate.load(std::memory_order_relaxed));
                self.engine.graphDelay(presentation - time.now / 1000);
            }
            self.engine.mix(samples, presentation);
            self.snapshot = {self.streamRate.load(), time.rate.denom / time.rate.num,
                             self.position ? self.position->clock.duration : 0, SDL_GetTicks(),
                             presentation - time.now / 1000};
            if (std::ranges::any_of(samples, [](float v) { return v != 0; })) {
                ++self.audible;
            }
            buf->size = n;
            d.chunk->offset = 0;
            d.chunk->stride = stride;
            d.chunk->size = n * stride;
        }

        if (pw_stream_queue_buffer(stream, buf) < 0) {
            skipped = true;
            self.failed = true;
        }

        if (!skipped) {
            self.frames += n;
        }

        if constexpr (std::is_same_v<Mixer, Engine>) {
            if (skipped) {
                self.engine.skippedBuffer();
            }
        }
    }

    static void stateChanged(void *data, pw_stream_state, pw_stream_state state, const char *) {
        if (state == PW_STREAM_STATE_ERROR || state == PW_STREAM_STATE_UNCONNECTED) {
            static_cast<Output *>(data)->failed = true;
            return;
        }

        auto &self = *static_cast<Output *>(data);
        if ((state == PW_STREAM_STATE_PAUSED || state == PW_STREAM_STATE_STREAMING) &&
            pw_thread_loop_in_thread(self.loop) && self.policy.node == PW_ID_ANY) {
            const auto id = pw_stream_get_node_id(self.stream);
            if (id != PW_ID_ANY) {
                self.policy.configure(id);
            }
        }
    }

    static void formatChanged(void *data, uint32_t id, const spa_pod *param) {
        if (id != SPA_PARAM_Format) {
            return;
        }

        static_cast<Output *>(data)->snapshot.resetFormat();
        spa_audio_info_raw info{};
        auto rate = param && spa_format_audio_raw_parse(param, &info) >= 0 ? info.rate : 0;
        static_cast<Output *>(data)->streamRate.store(rate, std::memory_order_relaxed);
    }

    // The standalone probe keeps its independent session-manager routing.
    void open() {
        connect("", 256);
    }

    void open(std::string sink, int bufferFrames) {
        if (bufferFrames != 64 && bufferFrames != 128 && bufferFrames != 256 &&
            bufferFrames != 512) {
            throw failure::Error(failure::Kind::AudioOutput, "PipeWire buffer request rejected");
        }

        auto sinks = discover(sink.empty() ? &sink : nullptr);
        if (!sinks.contains(sink) || sinks.at(sink).empty()) {
            throw failure::Error(failure::Kind::AudioOutput,
                                 "PipeWire output missing or ambiguous");
        }

        connect(sinks.at(sink), bufferFrames);
    }

private:
    void connect(const std::string &serial, int bufferFrames) {
        auto latency = std::to_string(bufferFrames) + "/" + std::to_string(audio::sampleRateHz);
        static const pw_stream_events events{
            .version = PW_VERSION_STREAM_EVENTS,
            .state_changed = stateChanged,
            .io_changed =
                [](void *d, uint32_t id, void *area, uint32_t size) {
                    if (id == SPA_IO_Position) {
                        static_cast<Output *>(d)->position =
                            size >= sizeof(spa_io_position) ? static_cast<spa_io_position *>(area)
                                                            : nullptr;
                    }
                },
            .param_changed = formatChanged,
            .process = process};
        loop = pw_thread_loop_new("septone", nullptr);
        if (!loop) {
            throw failure::Error(failure::Kind::AudioOutput, "PipeWire loop unavailable");
        }

        auto props = pw_properties_new(PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY,
                                       "Playback", PW_KEY_MEDIA_ROLE, "Game", PW_KEY_NODE_LATENCY,
                                       latency.c_str(), nullptr);
        if (!props) {
            throw std::bad_alloc();
        }

        if (!serial.empty() &&
            (pw_properties_set(props, "node.dont-move", "true") < 0 ||
             pw_properties_set(props, PW_KEY_NODE_DONT_RECONNECT, "true") < 0 ||
             pw_properties_set(props, PW_KEY_TARGET_OBJECT, serial.c_str()) < 0 ||
             pw_properties_set(props, "node.dont-fallback", "true") < 0)) {
            pw_properties_free(props);
            throw failure::Error(failure::Kind::AudioOutput, "PipeWire target rejected");
        }

        stream =
            pw_stream_new_simple(pw_thread_loop_get_loop(loop), "Septone", props, &events, this);
        if (!stream) {
            throw failure::Error(failure::Kind::AudioOutput, "PipeWire stream unavailable");
        }

        alignas(8) uint8_t storage[1024];
        spa_pod_builder builder = SPA_POD_BUILDER_INIT(storage, sizeof storage);
        spa_audio_info_raw spec{};
        spec.format = SPA_AUDIO_FORMAT_F32;
        spec.rate = audio::sampleRateHz;
        spec.channels = 2;
        spec.position[0] = SPA_AUDIO_CHANNEL_FL;
        spec.position[1] = SPA_AUDIO_CHANNEL_FR;
        const spa_pod *params[] = {
            spa_format_audio_raw_build(&builder, SPA_PARAM_EnumFormat, &spec)};
        if (pw_stream_connect(stream, PW_DIRECTION_OUTPUT, PW_ID_ANY,
                              pw_stream_flags(PW_STREAM_FLAG_AUTOCONNECT |
                                              (serial.empty() ? 0 : PW_STREAM_FLAG_DONT_RECONNECT) |
                                              PW_STREAM_FLAG_MAP_BUFFERS),
                              params, 1) < 0 ||
            pw_thread_loop_start(loop) < 0) {
            throw failure::Error(failure::Kind::AudioOutput, "cannot start PipeWire playback");
        }

        opened = SDL_GetTicks();
        started = true;
    }
};

using Device = Output<Engine>;

inline int64_t capture(uint64_t ticks, Engine *engine = nullptr, std::optional<uint64_t> raw = {}) {
    auto before = SDL_GetTicksNS();
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    auto after = SDL_GetTicksNS();
    if (engine) {
        engine->inputStamp(
            {raw.value_or(ticks), before, after, ts.tv_sec * 1000000000LL + ts.tv_nsec});
    }

    auto mid = before + (after - before) / 2;
    return ts.tv_sec * 1000000 + (ts.tv_nsec + int64_t(ticks) - int64_t(mid)) / 1000;
}
} // namespace audio
