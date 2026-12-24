#pragma once
#include <cstdint>

// Static rank thresholds are in 27ths of maximum EX.
struct ScoreTarget {
    static constexpr int maximum = 27, next = 28, rival = 29;
    int rank = maximum;
    int best = 0;

    void turn(int direction, bool comparing) {
        int count = comparing ? 13 : 12;
        rank = 17 + (rank - 17 + count + direction) % count;
    }

    int64_t score(int64_t ex) const {
        if (rank == rival) {
            return ex;
        }

        for (int i = rank == next ? 15 : rank; i < maximum; ++i) {
            auto threshold = (ex * i + 26) / 27;
            if (rank != next || threshold > best) {
                return threshold;
            }
        }

        return ex;
    }
};
