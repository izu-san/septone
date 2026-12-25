#pragma once
#include "history.hpp"
#include <chrono>
#include <cstdint>
#include <list>
#include <utility>

namespace play {
struct Snapshot;
enum class Screen;

// One owner per client session, on the main thread. Only call outside active play.
// Times are monotonic milliseconds.
class ScoreSaves {
    static constexpr size_t capacity = 8;
    std::filesystem::path path;

    struct Pending {
        history::Record record;
        uint64_t attempt;
        std::chrono::steady_clock::time_point lastReport{};
        uint64_t repeats{};
        bool conflict{}, reported{};
        void failure(bool isConflict);
        void summary();
    };

    std::list<Pending> pending;
    uint64_t next{};
    void retry(Snapshot *current = nullptr) noexcept;

public:
    explicit ScoreSaves(std::filesystem::path file = {}) : path(std::move(file)) {
    }

    ScoreSaves(const ScoreSaves &) = delete;
    ScoreSaves &operator=(const ScoreSaves &) = delete;
    ~ScoreSaves();

    size_t pendingCount() const {
        return pending.size();
    }

    bool full() const {
        return pending.size() == capacity;
    }

    bool available();
    void submit(Snapshot &, history::Record, uint64_t now);
    void poll(Snapshot &, uint64_t now);

    void leave() {
        retry();
    }
};

// One guard per stage generation. Only a scoring Result retries on exit,
// including early returns, song restarts and exception unwinding.
class ScoreStage {
    ScoreSaves &scores;
    const bool scoring;
    const Screen screen;

public:
    ScoreStage(ScoreSaves &, Screen, bool course, bool autoplay, bool playback);
    ScoreStage(const ScoreStage &) = delete;
    ScoreStage &operator=(const ScoreStage &) = delete;
    ~ScoreStage();
    bool allowed();
    void poll(Snapshot &, uint64_t now);
};
} // namespace play
