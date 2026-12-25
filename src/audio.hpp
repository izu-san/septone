#pragma once
#include "output_policy.hpp"
#include "chart.hpp"
#include <algorithm>
#include <atomic>
#include <limits>
#include <span>
#include <stop_token>

namespace audio {
constexpr unsigned pollDelayMs(bool active, bool autoplay, bool replay) {
    return active && !autoplay && !replay ? 1 : 2;
}

enum class Health { Starting, Live, Waiting, Stalled, Failed };

inline Health health(bool failed, uint64_t stampMs, uint64_t opened, uint64_t now) {
    if (failed) {
        return Health::Failed;
    }

    auto since = stampMs ? stampMs : opened;
    auto age = now > since ? now - since : 0;
    if (age > 5000) {
        return Health::Stalled;
    }

    if (!stampMs) {
        return Health::Starting;
    }

    return age > 500 ? Health::Waiting : Health::Live;
}

struct OutputSnapshot {
    unsigned rate{}, graph{};
    uint64_t quantum{}, stampMs{};
    int64_t delayUs{};

    void resetFormat() {
        // The last successful block still sets the watchdog deadline.
        *this = {.stampMs = stampMs};
    }

    Health state(bool failed, uint64_t opened, uint64_t now) const {
        auto result = health(failed, stampMs, opened, now);
        return result == Health::Live && !rate ? Health::Waiting : result;
    }
};

using Clip = std::span<const float>;
using Group = std::vector<Clip>;

struct Song {
    float musicGain = 1, keyGain = 1;
    unsigned undefined{}, empty{}, missing{};
    std::vector<std::string> warnings;
    std::map<std::filesystem::path, std::vector<float>> pcm;

    struct Background {
        int64_t frame;
        Clip clip;
        bool key = false;
    };

    std::vector<Background> bgm;
    // Key, hidden and mine groups are indexed by song time in microseconds.
    std::array<std::map<int64_t, Group>, 16> keys;
    std::array<std::map<int64_t, Group>, 8> hidden, mines;
    Song() = default;
    Song(Song &&) = default;
};

int64_t frame(int64_t us);
Song prepare(const bms::Chart &, const std::filesystem::path &, std::stop_token stop = {},
             bool preview = false);
std::array<int, 26> bindings(std::string_view);
int64_t origin(int64_t nowUs, int64_t delay, unsigned num, unsigned den, int64_t queued,
               int64_t submitted);

// One producer, one consumer. The producer never overwrites an unread slot.
template <class T> class Ring {
    std::array<T, 257> data{};
    std::atomic<unsigned> head{}, tail{};

public:
    bool push(T item) {
        auto i = tail.load(), next = (i + 1) % 257;
        if (next == head) {
            return false;
        }

        data[i] = item;
        tail = next;
        return true;
    }

    const T *front() const {
        auto i = head.load();
        return i == tail ? nullptr : &data[i];
    }

    void pop() {
        head = (head + 1) % 257;
    }

    void discard() {
        head = tail.load();
    }
};

static_assert(std::atomic<unsigned>::is_always_lock_free &&
              std::atomic<int64_t>::is_always_lock_free && std::atomic<bool>::is_always_lock_free);

// The input thread owns events. The callback writes only mixed, indexed
// by a published command. Read both arrays only after stopping playback.
struct LatencyTrace {
    OutputPolicy output;

    // Microseconds use CLOCK_MONOTONIC except for the selected song timestamp.
    struct Stamp {
        uint64_t rawSdlNs, beforeSdlNs, afterSdlNs;
        int64_t monotonicNs;
    };

    struct Event {
        unsigned generation;
        int lane;
        int64_t captureUs, dispatchUs, selectedSongUs, enqueueUs;
        bool accepted;
        Stamp stamp;
    };

    struct Mix {
        int64_t consumedUs, presentationUs;
        size_t offset, frames;
        uint64_t block;
        bool complete;
        int64_t graphDelayUs;
    };

    static constexpr unsigned capacity = 16384;
    std::array<Event, capacity> events{};
    std::array<Mix, capacity> mixed{};
    unsigned count = 0, dropped = 0, rejected = 0; // Input only.
    // Probe renderer only. Export after the renderer joins.
    std::array<std::pair<int64_t, int64_t>, 64> stallsUs{};
    unsigned stallCount = 0;
    bool stallOverflow = false;

    // Callback only. A retry in the same stream does not restart warmup.
    struct Format {
        uint64_t firstBlock;
        unsigned numerator, denominator, frames, streamRate, maxFrames;
    };

    std::array<Format, 512> history{};
    unsigned formats = 0;
    uint64_t blocks = 0;
    bool formatOverflow = false;

    void format(unsigned num, unsigned den, unsigned frames, unsigned rate) {
        ++blocks;
        if (formats) {
            auto &last = history[formats - 1];
            if (last.numerator == num && last.denominator == den && last.streamRate == rate &&
                std::max(last.maxFrames, frames) - std::min(last.frames, frames) <= 1) {
                last.frames = std::min(last.frames, frames);
                last.maxFrames = std::max(last.maxFrames, frames);
                return;
            }
        }

        if (formats == history.size()) {
            formatOverflow = true;
            return;
        }

        history[formats++] = {blocks, num, den, frames, rate, frames};
    }

    unsigned skipped = 0, voiceLoss = 0, warmupSkips = 0;
    uint64_t lateAudition{}, lateEndpoint{}, lateBgm{};
    uint64_t deferredInput{}, deferredBgm{};

    void finishInputBlock(unsigned commandCount, int64_t lastFrame,
                          std::optional<int64_t> nextFrame) {
        if (commandCount == 256 && nextFrame && *nextFrame <= lastFrame) {
            ++deferredInput;
        }
    }

    int64_t measurementStartUs = 0;
    bool warming = true;

    void callback(int64_t now) {
        if (!measurementStartUs) {
            measurementStartUs = now + 10000000;
        }
        warming = now < measurementStartUs;
    }

    void skip() {
        ++skipped;
        if (warming) {
            ++warmupSkips;
        }
    }
};

class Engine {
    // Borrowed immutable storage outlives both threads.
    const Song &song;

    struct Command {
        int64_t frame;
        const Group *group;
        std::optional<bool> mute = {};
        unsigned tag = 0;
        bool audition = false;
    };

    Ring<Command> commands;
    LatencyTrace *trace;
    unsigned pending = 0; // Input only. Zero denotes an untracked command.
    uint64_t block = 0;   // Callback only.
    int64_t graphDelayUs = 0;
    LatencyTrace::Stamp stamp{};
    void submit(Command, int64_t selectedSongUs, int lane);
    std::atomic<unsigned> requested{1}, ready{};
    std::atomic<int64_t> songOriginUs{};
    int64_t previousSongUs = std::numeric_limits<int64_t>::min(); // input only
    // Main thread requests a rate. The callback publishes the rate actually
    // applied with the presentation timestamp of each queued buffer.
    const bool automatic;
    std::atomic<unsigned> requestedStep{4};

    struct Clock {
        int64_t presentationUs, songUs;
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
        float gain = 1;
        unsigned phase = 0;
    };

    std::array<Voice, 512> voices{};
    size_t live = 0;
    void start(Clip, const Group *group = nullptr, bool key = false);

public:
    explicit Engine(const Song &s, bool autoplay = false, LatencyTrace *record = nullptr)
        : song(s), trace(record), automatic(autoplay) {
    }

    void inputStamp(LatencyTrace::Stamp value) {
        if (trace) {
            stamp = value;
        }
    }

    void finishOutput(OutputPolicy policy) {
        if (trace) {
            trace->output = policy;
        }
    }

    void beginCallback();

    void blockFormat(unsigned num, unsigned den, unsigned frames, unsigned rate) {
        if (trace) {
            trace->format(num, den, frames, rate);
        }
    }

    void skippedBuffer() {
        skipped.fetch_add(1, std::memory_order_relaxed);
        if (trace) {
            trace->skip();
        }
    }

    void beginAttack(int lane, int64_t captureUs);

    void endAttack() {
        pending = 0;
    }

    void graphDelay(int64_t us) {
        graphDelayUs = us;
    }

    void speed(unsigned held) {
        requestedStep = held & 1 ? 1 : held & 2 ? 2 : held & 4 ? 8 : held & 8 ? 12 : 4;
    }

    std::atomic<bool> overloaded{};
    static_assert(std::atomic<uint64_t>::is_always_lock_free);
    std::atomic<uint64_t> skipped{}, voiceLoss{}, clockOverflow{}, bgmDeferred{};
    uint64_t rejected{};
    bool lost = false;

    unsigned generation() const {
        return requested.load();
    }

    bool active() const {
        return ready == requested.load();
    }

    int64_t songTime(int64_t monotonicUs);
    void retry();
    std::optional<int64_t> edge(int lane, bool up, int64_t captureUs, int offsetUs,
                                bool audition = true);
    void auditionKey(int lane, bool up, int64_t scheduledSongUs, int64_t songUs);
    void extra(int lane, bool mine, int64_t scheduledSongUs, int64_t songUs);
    void endpoint(int lane, bool up, int64_t scheduledSongUs, int64_t songUs,
                  std::optional<bool> mute = {});
    void mix(std::span<float> stereo, int64_t presentationUs);
};

int probe(int argc, char **argv);
} // namespace audio
