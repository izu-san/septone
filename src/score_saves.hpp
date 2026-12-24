#pragma once
#include "history.hpp"
#include <cstdint>
#include <list>
#include <utility>

namespace play {
struct Snapshot;

// One owner per window, on the main thread. Only call outside active play.
// Times are monotonic milliseconds.
class ScoreSaves {
    static constexpr size_t capacity = 8;
    std::filesystem::path path;
    std::list<history::Record> pending;
    uint64_t next{};
    void retry(Snapshot *current = nullptr) noexcept;

public:
    explicit ScoreSaves(std::filesystem::path file = {})
        : path(std::move(file)) {}

    ScoreSaves(const ScoreSaves &) = delete;
    ScoreSaves &operator=(const ScoreSaves &) = delete;
    ~ScoreSaves();
    bool available();
    void submit(Snapshot &, history::Record, uint64_t now);
    void poll(Snapshot &, uint64_t now);

    void leave() { retry(); }
};
} // namespace play
