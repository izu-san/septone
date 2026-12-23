#pragma once
#include "audio.hpp"
#include <random>

namespace audio {
enum Sound {
  Silence,
  Select,
  Clear,
  Fail,
  Close,
  Decide,
  Ready,
  Stop,
  Scratch,
  FolderOpen,
  FolderClose,
  PanelOpen,
  PanelClose,
  Change,
  Count
};
struct Sounds {
  // Main thread only, with the stream joined before changing sample storage.
  std::array<std::vector<float>, Count> pcm;
  bool loopResult = false;
  unsigned volume = 50;
  std::atomic<unsigned> master{100};
  bool load(const std::filesystem::path &root, std::mt19937 &);
  void play(Sound);
  void mix(std::span<float>, int64_t);

private:
  std::array<std::filesystem::path, Count> paths;
  // One producer. The low byte holds the foreground cue and the high
  // bits distinguish repeated starts. Effects cannot crowd out transitions.
  std::atomic<unsigned> requested{};
  std::array<std::atomic<bool>, 3> shots{};
  struct Event {
    unsigned revision;
    Sound cue;
  };
  Ring<Event> menu;
  // Callback only while running.
  unsigned current = 0;
  struct Voice {
    Sound cue = Silence;
    size_t offset = 0;
    bool loop = false;
  };
  Voice foreground;
  std::array<Voice, 3> transitions{};
  std::array<Voice, 32> effects{};
};
} // namespace audio
