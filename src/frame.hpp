#pragma once

#include <algorithm>
#include <array>
#include <chrono>

namespace play {
inline int displayRate(float hz) {
    return hz >= 24 && hz <= 1000 ? int(hz * 1000 + .5f) : 0;
}

// Both times are elapsed since stage entry. Round deadlines up so a wake
// exactly on a fractional boundary always belongs to the new slot.
inline std::chrono::nanoseconds nextFrame(std::chrono::nanoseconds started,
                                          std::chrono::nanoseconds finished,
                                          int milliHz) {
    using namespace std::chrono;
    using Block = duration<nanoseconds::rep, std::kilo>;
    constexpr auto block = nanoseconds(Block(1)).count();
    if (milliHz < 24000 || milliHz > 1000000)
        milliHz = 144000;
    auto whole = floor<Block>(started);
    auto slot = (started - whole).count() * milliHz / block;
    auto deadline =
        whole + nanoseconds(((slot + 1) * block + milliHz - 1) / milliHz);
    return std::max(finished, deadline);
}

// A driver may ignore interval one. Allow short swap queue bursts without
// competing with vblank and guard sustained rates above 4/3 of refresh.
class SwapGuard {
    std::array<std::chrono::nanoseconds, 32> history{};
    int rate{}, count{}, index{}, timed{};
    int interval = 256;
    bool probing{};

public:
    bool needsTimer(std::chrono::nanoseconds work, int milliHz) {
        if (rate != milliHz) {
            *this = SwapGuard{};
            rate = milliHz;
        }
        if (!rate)
            return false;
        const auto period = nextFrame({}, {}, rate);
        if (timed == interval) {
            // A software wait can hide restored vsync. Sample a fresh window.
            probing = true;
            timed = count = index = 0;
        }
        // One stall must not disable the guard for the next 31 frames.
        history[index] = std::min(work, 4 * period);
        index = (index + 1) % history.size();
        if (count < 32 && ++count < 32)
            return false;
        auto total = std::chrono::nanoseconds::zero();
        for (auto sample : history)
            total += sample;
        if (total < (timed ? 27 : 24) * period) {
            if (probing)
                interval = std::min(2048, interval * 2);
            ++timed;
        } else {
            timed = 0;
            interval = 256;
        }
        probing = false;
        return timed != 0;
    }

    // Only live GPU windows use this policy. Do not apply the software
    // renderer's 144 Hz default to a display whose mode is unknown.
    std::chrono::nanoseconds wake(std::chrono::nanoseconds started,
                                  std::chrono::nanoseconds finished,
                                  int milliHz) {
        if (needsTimer(finished - started, milliHz))
            return nextFrame(started, finished, milliHz);
        if (!rate)
            return std::max(finished, started + std::chrono::milliseconds(1));
        // Leave room to fill a four-frame queue at any vblank phase.
        // Bound both initial detection and recovery to four times refresh.
        if (count < 32)
            return std::max(finished, started + nextFrame({}, {}, rate) / 4);
        return finished;
    }
};

inline std::chrono::nanoseconds frameInterval(int cap) {
    return std::chrono::nanoseconds(cap > 0 ? (1000000000LL + cap - 1) / cap
                                            : 0);
}
} // namespace play
