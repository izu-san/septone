#pragma once
#include "chart.hpp"
#include <atomic>
#include <limits>
#include <span>
namespace audio {
using Clip = std::span<const float>;
using Group = std::vector<Clip>;
struct Song {
  std::vector<std::string> warnings;
  std::map<std::filesystem::path, std::vector<float>> pcm;
  std::vector<std::pair<int64_t, Clip>> bgm;
  std::array<std::map<int64_t, Group>, 16> keys;
  std::array<std::map<int64_t, Group>, 8> hidden, mines;
  Song() = default;
  Song(Song &&) = default;
};
int64_t frame(int64_t us);
Song prepare(const bms::Chart &, const std::filesystem::path &);
std::array<int, 26> bindings(std::string_view);
int64_t origin(int64_t nowUs, int64_t delay, unsigned num, unsigned den,
               int64_t queued, int64_t submitted);

// One producer, one consumer. The producer never overwrites an unread slot.
template <class T> class Ring {
  std::array<T, 257> data{};
  std::atomic<unsigned> head{}, tail{};

public:
  bool push(T item) {
    auto i = tail.load(), next = (i + 1) % 257;
    if (next == head)
      return false;
    data[i] = item;
    tail = next;
    return true;
  }
  const T *front() const {
    auto i = head.load();
    return i == tail ? nullptr : &data[i];
  }
  void pop() { head = (head + 1) % 257; }
  void discard() { head = tail.load(); }
};
static_assert(std::atomic<unsigned>::is_always_lock_free &&
              std::atomic<int64_t>::is_always_lock_free &&
              std::atomic<bool>::is_always_lock_free);
class Engine {
  // Borrowed immutable storage outlives both threads.
  const Song &song;
  struct Command {
    int64_t frame;
    const Group *group;
    std::optional<bool> mute = {};
  };
  Ring<Command> commands;
  std::atomic<unsigned> requested{1}, ready{};
  std::atomic<int64_t> anchor{};
  int64_t previous = std::numeric_limits<int64_t>::min(); // input only
  // Main thread requests a rate. The callback publishes the rate actually
  // applied with the presentation timestamp of each queued buffer.
  const bool automatic;
  std::atomic<unsigned> requestedStep{4};
  struct Clock {
    int64_t presentation, song;
    unsigned step, generation;
  };
  Ring<Clock> clocks;
  std::optional<Clock> current; // main thread
  // Callback only, in quarter frames at 48 kHz.
  unsigned step = 4;
  int64_t quarters = 0;
  size_t background = 0;
  struct Voice {
    Clip clip;
    const Group *group;
    bool muted = false;
    unsigned phase = 0;
  };
  std::array<Voice, 512> voices{};
  size_t live = 0;
  void start(Clip, const Group *group = nullptr);

public:
  explicit Engine(const Song &s, bool autoplay = false)
      : song(s), automatic(autoplay) {}
  void speed(unsigned held) {
    requestedStep = held & 1   ? 1
                    : held & 2 ? 2
                    : held & 4 ? 8
                    : held & 8 ? 12
                               : 4;
  }
  std::atomic<bool> overloaded{};
  bool lost = false;
  unsigned generation() const { return requested.load(); }
  bool active() const { return ready == requested.load(); }
  int64_t songTime(int64_t now);
  void retry();
  std::optional<int64_t> edge(int lane, bool up, int64_t captureUs,
                              int offsetUs, bool audition = true);
  void auditionKey(int lane, bool up, int64_t scheduled, int64_t time);
  void extra(int lane, bool mine, int64_t scheduled, int64_t time);
  void endpoint(int lane, bool up, int64_t scheduled, int64_t time,
                std::optional<bool> mute = {});
  void mix(std::span<float> stereo, int64_t presentationUs);
};
int probe(int argc, char **argv);
} // namespace audio
