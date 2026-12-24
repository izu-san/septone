#pragma once
#include "stage.hpp"

namespace play {
struct LaneReadings {
    int bpm{}, duration{};
};

struct Projection {
    SkinFrame frame;
    int graph;
    int64_t display;
    float speed;
    double cover;
};

Projection projectFrame(const Snapshot &s, const Timeline &t, Screen initial, bms::Mapping mapping,
                        LaneReadings prior, bool comparisonUnavailable);
} // namespace play
