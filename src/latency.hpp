#pragma once
#include "audio.hpp"
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <stdexcept>
#include <unistd.h>

namespace audio {
// Construct before the device so that the PipeWire loop joins before export.
class LatencyFile {
  std::unique_ptr<LatencyTrace> data;
  FILE *file = nullptr;

public:
  explicit LatencyFile(bool enabled = true) {
    auto dir = std::getenv("SEPTONE_LATENCY_DIR");
    if (!enabled || !dir || !*dir)
      return;
    data = std::make_unique<LatencyTrace>();
    auto path = std::string(dir) + "/latency-XXXXXX";
    int fd = mkstemp(path.data());
    if (fd < 0)
      throw std::runtime_error("Cannot create latency trace");
    file = fdopen(fd, "w");
    if (!file) {
      close(fd);
      unlink(path.c_str());
      throw std::runtime_error("Cannot open latency trace");
    }
  }
  LatencyTrace *get() const { return data.get(); }
  ~LatencyFile() {
    if (!file)
      return;
    fprintf(file, "id,generation,lane,capture_us,dispatch_us,selected_song_us,"
                  "enqueue_us,accepted,consumed_us,block_presentation_us,"
                  "offset_frames,block_frames,block,complete,graph_delay_us,"
                  "raw_ns,sdl_before_ns,sdl_after_ns,monotonic_ns\n");
    for (unsigned i = 0; i < data->count; ++i) {
      auto &e = data->events[i];
      auto &m = data->mixed[i];
      fprintf(file,
              "%u,%u,%d,%" PRId64 ",%" PRId64 ",%" PRId64 ",%" PRId64
              ",%d,%" PRId64 ",%" PRId64 ",%zu,%zu,%" PRIu64 ",%d,%" PRId64
              ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRId64 "\n",
              i, e.generation, e.lane, e.capture, e.dispatch, e.selected,
              e.enqueue, e.accepted, m.consumed, m.presentation, m.offset,
              m.frames, m.block, m.complete, m.graphDelayUs, e.stamp.raw,
              e.stamp.before, e.stamp.after, e.stamp.monotonic);
    }
    fprintf(file, "# skipped=%u rejected=%u voice_loss=%u\n", data->skipped,
            data->rejected, data->voiceLoss);
    fprintf(file, "# events=%u dropped=%u\n", data->count, data->dropped);
    bool failed = ferror(file);
    if (fclose(file) || failed || data->dropped)
      fprintf(stderr, "Incomplete latency trace\n");
  }
};
} // namespace audio
