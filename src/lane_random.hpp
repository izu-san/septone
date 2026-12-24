#pragma once
#include <cstdint>
#include <stdexcept>

// Java Random draws used by the lane modifiers. Placement maps source to
// destination, the inverse of the index used when reading a shuffled lane.
namespace bms {
class LaneRandom {
    uint64_t state;

    uint32_t bits() {
        state = (state * 0x5deece66dULL + 11) & ((1ULL << 48) - 1);
        return state >> 17;
    }

public:
    explicit LaneRandom(uint32_t seed) : state(seed ^ 0x5deece66dULL) {
    }

    double fraction() {
        auto high = bits() >> 5;
        auto low = bits() >> 4;
        return (high * 134217728. + low) / 9007199254740992.;
    }

    int pick(int bound) {
        if (bound < 1 || bound > 8) {
            throw std::invalid_argument("No available lane");
        }

        return bounded(bound);
    }

    int bounded(int bound) {
        if (bound <= 0) {
            throw std::invalid_argument("Invalid random range");
        }

        if ((bound & (bound - 1)) == 0) {
            return (uint64_t(bits()) * bound) >> 31;
        }

        uint32_t n;
        do {
            n = bits();
        } while (n >= 0x80000000u - 0x80000000u % bound);
        return n % bound;
    }
};
} // namespace bms
