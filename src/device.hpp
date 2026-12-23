#pragma once
#include "audio.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <charconv>
#include <cstdio>
#include <memory>
#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>
#include <thread>
#include <xcb/xcb.h>

namespace audio {
template <class Mixer> struct Output {
  Mixer &engine;
  pw_thread_loop *loop = nullptr;
  pw_stream *stream = nullptr;
  bool started = false;
  std::atomic<unsigned> streamRate{};
  std::atomic<bool> failed{};
  std::atomic<int64_t> frames{}, audible{};
  explicit Output(Mixer &e) : engine(e) { pw_init(nullptr, nullptr); }
  ~Output() {
    if (started)
      pw_thread_loop_stop(loop);
    if (stream)
      pw_stream_destroy(stream);
    if (loop)
      pw_thread_loop_destroy(loop);
    pw_deinit();
  }
  static void process(void *data) {
    auto &self = *static_cast<Output *>(data);
    auto stream = self.stream;
    if constexpr (std::is_same_v<Mixer, Engine>)
      self.engine.beginCallback();
    auto buf = pw_stream_dequeue_buffer(stream);
    if (!buf) {
      if constexpr (std::is_same_v<Mixer, Engine>)
        self.engine.skippedBuffer();
      return;
    }
    auto &d = buf->buffer->datas[0];
    constexpr unsigned stride = 2 * sizeof(float);
    unsigned n = d.maxsize / stride;
    if (buf->requested)
      n = std::min<uint64_t>(n, buf->requested);
    bool skipped = false;
    pw_time time{};
    if (!d.data || !n || pw_stream_get_time_n(stream, &time, sizeof time) < 0 ||
        !time.rate.denom || time.now <= 0) {
      skipped = true;
      d.chunk->size = 0;
      buf->size = 0;
    } else {
      auto presentation =
          origin(time.now / 1000, time.delay, time.rate.num, time.rate.denom,
                 time.queued + time.buffered, 0);
      std::span<float> samples(static_cast<float *>(d.data), n * 2);
      if constexpr (std::is_same_v<Mixer, Engine>) {
        self.engine.blockFormat(
            time.rate.num, time.rate.denom, n,
            self.streamRate.load(std::memory_order_relaxed));
        self.engine.graphDelay(presentation - time.now / 1000);
      }
      self.engine.mix(samples, presentation);
      self.frames += n;
      if (std::ranges::any_of(samples, [](float v) { return v != 0; }))
        ++self.audible;
      buf->size = n;
      d.chunk->offset = 0;
      d.chunk->stride = stride;
      d.chunk->size = n * stride;
    }
    if (pw_stream_queue_buffer(stream, buf) < 0) {
      skipped = true;
      self.failed = true;
    }
    if constexpr (std::is_same_v<Mixer, Engine>)
      if (skipped)
        self.engine.skippedBuffer();
  }
  static void stateChanged(void *data, pw_stream_state, pw_stream_state state,
                           const char *) {
    if (state == PW_STREAM_STATE_ERROR || state == PW_STREAM_STATE_UNCONNECTED)
      static_cast<Output *>(data)->failed = true;
  }
  static void formatChanged(void *data, uint32_t id, const spa_pod *param) {
    if (id != SPA_PARAM_Format)
      return;
    spa_audio_info_raw info{};
    auto rate =
        param && spa_format_audio_raw_parse(param, &info) >= 0 ? info.rate : 0;
    static_cast<Output *>(data)->streamRate.store(rate,
                                                  std::memory_order_relaxed);
  }
  void open() {
    static const pw_stream_events events{.version = PW_VERSION_STREAM_EVENTS,
                                         .state_changed = stateChanged,
                                         .param_changed = formatChanged,
                                         .process = process};
    loop = pw_thread_loop_new("septone", nullptr);
    if (!loop)
      throw std::runtime_error("PipeWire loop unavailable");
    stream = pw_stream_new_simple(
        pw_thread_loop_get_loop(loop), "Septone",
        pw_properties_new(PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY,
                          "Playback", PW_KEY_MEDIA_ROLE, "Game",
                          PW_KEY_NODE_LATENCY, "256/48000", nullptr),
        &events, this);
    if (!stream)
      throw std::runtime_error("PipeWire stream unavailable");
    alignas(8) uint8_t storage[1024];
    spa_pod_builder builder = SPA_POD_BUILDER_INIT(storage, sizeof storage);
    spa_audio_info_raw spec{};
    spec.format = SPA_AUDIO_FORMAT_F32;
    spec.rate = 48000;
    spec.channels = 2;
    spec.position[0] = SPA_AUDIO_CHANNEL_FL;
    spec.position[1] = SPA_AUDIO_CHANNEL_FR;
    const spa_pod *params[] = {
        spa_format_audio_raw_build(&builder, SPA_PARAM_EnumFormat, &spec)};
    if (pw_stream_connect(stream, PW_DIRECTION_OUTPUT, PW_ID_ANY,
                          pw_stream_flags(PW_STREAM_FLAG_AUTOCONNECT |
                                          PW_STREAM_FLAG_MAP_BUFFERS),
                          params, 1) < 0 ||
        pw_thread_loop_start(loop) < 0)
      throw std::runtime_error("cannot start PipeWire playback");
    started = true;
  }
};
using Device = Output<Engine>;
inline int64_t capture(uint64_t ticks, Engine *engine = nullptr,
                       std::optional<uint64_t> raw = {}) {
  auto before = SDL_GetTicksNS();
  timespec ts{};
  clock_gettime(CLOCK_MONOTONIC, &ts);
  auto after = SDL_GetTicksNS();
  if (engine)
    engine->inputStamp({raw.value_or(ticks), before, after,
                        ts.tv_sec * 1000000000LL + ts.tv_nsec});
  auto mid = before + (after - before) / 2;
  return ts.tv_sec * 1000000 +
         (ts.tv_nsec + int64_t(ticks) - int64_t(mid)) / 1000;
}
} // namespace audio
