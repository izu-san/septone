#pragma once
#include "audio.hpp"
#include <stop_token>
#include <cmath>

namespace audio {
class PcmBudget;
std::vector<float> decode(const std::filesystem::path &, PcmBudget &, std::stop_token stop = {},
                          bool dedicated = false);

inline float limitSample(float x) {
    const float excess = std::abs(x) - .9f;
    return excess <= 0 ? x : std::copysign(.9f + .1f * excess / (excess + .1f), x);
}

struct Audition {
    std::vector<float> music, keys;
    float gain = 1;
    size_t offset = 0;
};

Audition previewSong(const std::filesystem::path &, std::stop_token);
float chartGain(const Song &);
}
