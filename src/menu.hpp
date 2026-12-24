#pragma once
#include "settings.hpp"
#include <algorithm>

namespace settings {
inline int navigation(int action, bool folder) {
    switch (action) {
    case Key1:
    case Key5:
    case Key7:
        return Open;
    case Key2:
    case Key4:
        return Parent;
    case Key3:
        return folder ? Open : -1;
    case Scratch:
        return Down;
    case SecondScratch:
        return Up;
    default:
        return -1;
    }
}

// Signed skin event IDs. Negative events step backwards.
inline int panelEvent(unsigned panel, int action) {
    if (panel == 1 && (action == Scratch || action == SecondScratch)) {
        return action == Scratch ? 77 : -77;
    }

    constexpr int events[][7] = {{},
                                 {42, -42, 40, 0, 55, 0, 0},
                                 {301, 302, 303, 304, 305, 306, 307},
                                 {72, 78, 75, -59, -74, 59, 74}};
    return panel <= 3 && action >= Key1 && action <= Key7 ? events[panel][action - Key1] : 0;
}

inline void optionEvent(LaneView &v, bool &visible, int event, int step = 1) {
    int sign = event < 0 ? -1 : 1;
    auto cycle = [sign](int n, int count) { return (n + count + sign) % count; };
    switch (std::abs(event)) {
    case 40:
        v.gauge = cycle(v.gauge, 6);
        break;
    case 42:
        v.mode = bms::Mode(cycle(std::to_underlying(v.mode), bms::modeCount));
        break;
    case 55:
        v.fix = cycle(v.fix, 5);
        break;
    case 59:
        v.duration = std::clamp(v.duration + sign * step, 1, 10000);
        break;
    case 72: {
        int next = cycle(v.autoBga ? 1 : visible ? 0 : 2, 3);
        v.autoBga = next == 1;
        visible = next == 0;
        break;
    }

    case 74:
        v.autoTiming = false;
        v.offset = std::clamp(v.offset + sign, -500, 500);
        break;
    case 75:
        v.autoTiming = !v.autoTiming;
        break;
    case 78:
        v.shift = cycle(v.shift, 5);
        break;
    case 341:
        v.bottom = cycle(v.bottom, 3);
        break;
    case 330:
        v.sudden = !v.sudden;
        break;
    case 331:
        v.lifted = !v.lifted;
        break;
    default:
        for (const auto &[id, flag] : play::assistActions) {
            if (std::abs(event) == id) {
                v.assist = v.assist ^ flag;
                break;
            }
        }
    }
}

// A single digital owner. Physical key codes and pad actions use separate IDs.
struct MenuRepeat {
    int owner{}, delta{}, count{};
    uint64_t deadline{};

    void press(int source, int direction, uint64_t ms) {
        *this = {source, direction, 0, ms + 300};
    }

    void release(int source) {
        if (owner == source) {
            *this = {};
        }
    }

    int poll(uint64_t ms, bool duration) {
        if (!delta || ms <= deadline) {
            return 0;
        }

        deadline = ms + 50;
        if (duration && count < 51) {
            ++count;
        }

        return delta * (count > 50 ? 10 : 1);
    }
};
} // namespace settings
