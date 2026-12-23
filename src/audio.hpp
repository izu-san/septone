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
  // Callback only
  int64_t submitted = 0;
  size_t background = 0;
  struct Voice {
    Clip clip;
    const Group *group;
    bool muted = false;
  };
  std::array<Voice, 512> voices{};
  size_t live = 0;
  void start(Clip, const Group *group = nullptr);

public:
  explicit Engine(const Song &s) : song(s) {}
  std::atomic<bool> overloaded{};
  bool lost = false;
  unsigned generation() const { return requested.load(); }
  bool active() const { return ready == requested.load(); }
  int64_t songTime(int64_t now) const { return now - anchor.load(); }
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
