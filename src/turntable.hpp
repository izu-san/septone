#pragma once
#include <cstdint>
#include <cstdlib>
#include <optional>

namespace settings {
struct Calibration {
    int axis = 0; // One-based, zero disables motion.
    bool inverted = false;
    int travel = 512, noise = 32, stopMs = 100;
    bool operator==(const Calibration &) const = default;
};

// Main thread. Advance through each event time before feeding its sample.
struct Turntable {
    int direction = 0;
    int64_t deadline = 0;

    bool expire(int64_t us) {
        if (!direction || us < deadline) {
            return false;
        }

        direction = partial = 0;
        return true;
    }

    // Returns a fresh attack only. Same-direction travel extends the hold.
    int sample(const Calibration &c, int value, int64_t us) {
        if (!position) {
            position = value;
            return 0;
        }

        int delta = value - *position;
        if (delta > 32767) {
            delta -= 65536;
        }

        if (delta < -32768) {
            delta += 65536;
        }

        if (std::abs(delta) <= c.noise) {
            return 0;
        }

        position = value;
        if (std::abs(delta) > 16384) {
            partial = 0;
            return 0;
        }

        if (c.inverted) {
            delta = -delta;
        }

        if (!partial || us >= windowEnd || (partial < 0) != (delta < 0)) {
            partial = 0;
            windowEnd = us + c.stopMs * 1000;
        }
        partial += delta;
        if (std::abs(partial) < c.travel) {
            return 0;
        }

        partial = 0;
        deadline = us + c.stopMs * 1000;
        int next = delta > 0 ? 1 : -1;
        if (next == direction) {
            return 0;
        }

        return direction = next;
    }

private:
    std::optional<int> position;
    int partial = 0;
    int64_t windowEnd = 0;
};
} // namespace settings
