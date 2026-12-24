#pragma once
#include "audio.hpp"
#include <SDL3/SDL_timer.h>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <memory>
#include <stdexcept>
#include <unistd.h>

namespace audio {
// Construct before the device so that the PipeWire loop joins before export.
class LatencyFile {
    std::unique_ptr<LatencyTrace> data;
    FILE *file = nullptr;
    // Input thread only. Keep anchor storage off the audio thread.
    std::vector<LatencyTrace::Stamp> anchors;
    uint64_t nextAnchor = 0;

    void sample() {
        if (anchors.size() == anchors.capacity()) {
            ++data->dropped;
            return;
        }

        LatencyTrace::Stamp best{};
        for (int i = 0; i < 3; ++i) {
            auto before = SDL_GetTicksNS();
            timespec now{};
            clock_gettime(CLOCK_MONOTONIC, &now);
            auto after = SDL_GetTicksNS();
            if (!i || after - before < best.after - best.before) {
                best = {0, before, after, now.tv_sec * 1000000000LL + now.tv_nsec};
            }
        }
        anchors.push_back(best);
        nextAnchor = best.after + 500000000;
    }

public:
    explicit LatencyFile(bool enabled = true) {
        auto dir = std::getenv("SEPTONE_LATENCY_DIR");
        if (!enabled || !dir || !*dir) {
            return;
        }

        data = std::make_unique<LatencyTrace>();
        anchors.reserve(8192);
        sample();
        auto path = std::string(dir) + "/latency-XXXXXX";
        int fd = mkstemp(path.data());
        if (fd < 0) {
            throw std::runtime_error("Cannot create latency trace");
        }

        file = fdopen(fd, "w");
        if (!file) {
            close(fd);
            unlink(path.c_str());
            throw std::runtime_error("Cannot open latency trace");
        }
    }

    void poll() {
        if (data && SDL_GetTicksNS() >= nextAnchor) {
            sample();
        }
    }

    LatencyTrace *get() const {
        return data.get();
    }

    ~LatencyFile() {
        if (!file) {
            return;
        }

        sample();
        for (auto &point : anchors) {
            fprintf(file, "# anchor=%" PRIu64 ",%" PRIu64 ",%" PRId64 "\n", point.before,
                    point.after, point.monotonic);
        }

        for (unsigned i = 0; i < data->formats; ++i) {
            auto &f = data->history[i];
            fprintf(file, "# format=%" PRIu64 ",%u,%u,%u,%u,%u\n", f.firstBlock, f.numerator,
                    f.denominator, f.frames, f.streamRate, f.maxFrames);
        }

        for (unsigned i = 0; i < data->stallCount; ++i) {
            fprintf(file, "# stall=%" PRId64 ",%" PRId64 "\n", data->stalls[i].first,
                    data->stalls[i].second);
        }

        if (data->formatOverflow || data->stallOverflow) {
            ++data->dropped;
        }
        fprintf(file, "id,generation,lane,capture_us,dispatch_us,selected_song_us,"
                      "enqueue_us,accepted,consumed_us,block_presentation_us,"
                      "offset_frames,block_frames,block,complete,graph_delay_us,"
                      "raw_ns,sdl_before_ns,sdl_after_ns,monotonic_ns\n");
        for (unsigned i = 0; i < data->count; ++i) {
            auto &e = data->events[i];
            auto &m = data->mixed[i];
            fprintf(file,
                    "%u,%u,%d,%" PRId64 ",%" PRId64 ",%" PRId64 ",%" PRId64 ",%d,%" PRId64
                    ",%" PRId64 ",%zu,%zu,%" PRIu64 ",%d,%" PRId64 ",%" PRIu64 ",%" PRIu64
                    ",%" PRIu64 ",%" PRId64 "\n",
                    i, e.generation, e.lane, e.capture, e.dispatch, e.selected, e.enqueue,
                    e.accepted, m.consumed, m.presentation, m.offset, m.frames, m.block, m.complete,
                    m.graphDelayUs, e.stamp.raw, e.stamp.before, e.stamp.after, e.stamp.monotonic);
        }
        fprintf(file,
                "# skipped=%u rejected=%u voice_loss=%u start_us=%" PRId64
                " warmup_skips=%u late_audition=%" PRIu64 " late_endpoint=%" PRIu64
                " late_bgm=%" PRIu64 " deferred_input=%" PRIu64 " deferred_bgm=%" PRIu64 "\n",
                data->skipped, data->rejected, data->voiceLoss, data->measurementStart,
                data->warmupSkips, data->lateAudition, data->lateEndpoint, data->lateBgm,
                data->deferredInput, data->deferredBgm);
        fprintf(file, "# events=%u dropped=%u\n", data->count, data->dropped);
        bool failed = ferror(file);
        if (fclose(file) || failed || data->dropped) {
            fprintf(stderr, "Incomplete latency trace\n");
        }
    }
};
} // namespace audio
