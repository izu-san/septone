#pragma once
#include "play_options.hpp"
#include <algorithm>

namespace settings {
struct LaneView {
    bms::Mode mode{};
    int duration = 500, cover = 200, lift = 100;
    bool sudden = true, lifted = false;
    play::Assist assist{};
    int offset = 0;
    bool autoTiming = false, autoBga = false;
    int gauge = 2, shift = 0, fix = 3,
        speed = 100; // HS in hundredths when unlocked.
    int bottom = 0;

    int effectiveLift() const {
        return lifted ? std::min(lift, 900) : 0;
    }

    int coverLimit() const {
        // Reserve at least one tenth of the original lane above the line.
        int l = effectiveLift();
        return 1000 * (900 - l) / (1000 - l);
    }

    int effectiveCover() const {
        return sudden ? std::min(cover, coverLimit()) : 0;
    }

    bool operator==(const LaneView &) const = default;
};
} // namespace settings
