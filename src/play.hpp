#pragma once
#include "chart.hpp"
#include "lane_view.hpp"
#include "scoring.hpp"
#include <random>
#include <stdexcept>

namespace play {
struct Cue {
    int64_t timeUs;
    uint32_t id;
    bool operator==(const Cue &) const = default;
};

using Frame = std::array<std::optional<Cue>, 3>;

struct UnsupportedRules : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct Timeline {
    const bms::ChartRules rules;
    const bool autoplay;

    struct Action {
        int64_t timeUs;
        size_t note;
        bool tail;
    };

    std::vector<Action> actions;
    std::vector<scoring::Note> notes;
    std::map<uint32_t, std::string> images;
    std::array<std::vector<Cue>, 3> tracks;
    int64_t finishUs = 0;
    size_t judgments = 0;
    enum class Sound { Head, Hidden, Mine };
    std::array<std::map<int64_t, Sound>, 8> assignments;
    std::vector<bms::LaneEvent> mines;
    bool hasMines = false;
    bool hasHolds = false, variableSpeed = false;
    bool variableBpm = false;
    int assistLevel(bms::Mode mode, Assist flags) const;

    bool assisted(bms::Mode mode, Assist flags) const {
        return assistLevel(mode, flags) != 0;
    }

    struct Segment {
        int64_t timeUs;
        double bpm, bars, running;
    };

    std::vector<Segment> scroll;
    std::array<double, 5> base{};
    const Segment &segment(int64_t) const;

    struct Rate {
        int64_t timeUs;
        double multiplier, bars, position;
    };

    std::vector<Rate> rates;
    double musicalDistance(int64_t) const;
    double distance(int64_t) const;
    static float fixedSpeed(const settings::LaneView &, double bpm);
    float hispeed(const settings::LaneView &) const;
    int durationAt(int64_t visualUs, float speed, double cover) const;
    explicit Timeline(const bms::Chart &, Assist assist = Assist::None, bool autoplay = false);
    Frame at(int64_t now, std::optional<int64_t> miss) const;
};

struct RetrySeeds {
    uint32_t placement;
    std::optional<uint32_t> branch;
    bool reload;
};

RetrySeeds retrySeeds(uint32_t, bool reroll, bool assisted, bool branches, std::mt19937 &);
bms::Mapping arrange(bms::Chart &, bms::Mode mode, uint32_t seed, Assist flags = Assist::None);
} // namespace play
