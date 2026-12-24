#pragma once
#include "lane_view.hpp"
#include <array>
#include <filesystem>
#include <vector>

namespace replay {
constexpr int button(int action) {
    return action == 19 ? 0 : action >= 316 && action <= 318 ? action - 315 : -1;
}

constexpr size_t limit = 1000000;

// Replay inputs are relative to song start, including negative lead-in.
struct Event {
    int64_t timeUs;
    int lane;
    bool down;
    int direction;
    bool silent, otherHeld;
    bool operator==(const Event &) const = default;
};

struct Data {
    int64_t utcSeconds{};
    uint32_t placement{}, branch{};
    settings::LaneView view;
    std::array<int, 6> counts{};
    std::vector<uint32_t> choices;
    std::vector<Event> events;
};

using Path = std::filesystem::path;
Path path(const Path &, const std::string &, int);
unsigned slots(const Path &, const std::string &);
int next(unsigned, int);
Data load(const Path &, const std::string &, int);
void save(const Path &, const std::string &, int, const Data &);
} // namespace replay
