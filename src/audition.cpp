#include "audition.hpp"
#include "pcm_budget.hpp"
#include "resolver.hpp"
#include "time_units.hpp"
#include <array>
#include <stdexcept>

namespace audio {
namespace {
constexpr size_t stride = sampleRateHz / 1000;
constexpr size_t duration = 15 * sampleRateHz;
constexpr size_t workLimit = 64000000;

struct Meter {
    double energy{};
    size_t count{};
    float peak{};

    void add(float x) {
        if (std::abs(x) >= .001f) {
            energy += double(x) * x;
            peak = std::max(peak, std::abs(x));
            ++count;
        }
    }

    float gain() const {
        return count ? std::min({4.f, .85f / peak, float(.1 / std::sqrt(energy / count))}) : 1.f;
    }
};

void scheduled(const Song &song, auto visit) {
    for (const auto &event : song.bgm) {
        visit(event.frame, event.clip, false);
    }
    for (const auto &lane : song.keys) {
        for (const auto &[time, group] : lane) {
            for (auto clip : group) {
                visit(frame(time), clip, true);
            }
        }
    }
}

Audition render(const Song &song, std::stop_token stop) {
    int64_t start = INT64_MAX;
    scheduled(song, [&](int64_t at, Clip clip, bool) {
        if (!clip.empty()) {
            start = std::min(start, at);
        }
    });
    Audition result;
    size_t remaining = workLimit;
    scheduled(song, [&](int64_t at, Clip clip, bool key) {
        if (clip.empty() || at - start >= int64_t(duration)) {
            return;
        }
        const size_t offset = 2 * (at - start);
        const size_t n = std::min(clip.size(), 2 * duration - offset);
        if (n / 2 > remaining) {
            throw std::runtime_error("Preview mix too dense");
        }
        remaining -= n / 2;
        auto &out = key ? result.keys : result.music;
        if (out.size() < offset + n) {
            out.resize(offset + n);
        }
        for (size_t i = 0; i < n; i++) {
            if (i % 8192 == 0 && stop.stop_requested()) {
                throw std::runtime_error("Cancelled");
            }
            out[offset + i] += clip[i];
        }
    });
    auto size = std::max(result.music.size(), result.keys.size());
    result.music.resize(size);
    result.keys.resize(size);
    return result;
}

std::vector<float> dedicated(const bms::Chart &chart, assets::Resolver &resolver,
                             std::stop_token stop) {
    for (const auto &name : std::array<std::string, 5>{chart.preview, "preview.wav", "preview.ogg",
                                                       "preview.flac", "preview.mp3"}) {
        if (name.empty() || stop.stop_requested()) {
            continue;
        }
        try {
            const auto path = resolver.resolve(name, {""});
            if (!path.empty()) {
                PcmBudget budget(8);
                auto pcm = decode(path, budget, stop, true);
                if (!pcm.empty()) {
                    return pcm;
                }
            }
        } catch (const std::exception &) {
            // A broken optional preview must not suppress a usable alternative.
        }
    }
    return {};
}
}

float chartGain(const Song &song) {
    std::vector<std::array<float, 2>> mix(600000);
    size_t remaining = workLimit;
    scheduled(song, [&](int64_t at, Clip clip, bool) {
        if (at < 0 || !remaining) {
            return;
        }
        size_t index = at / stride;
        for (size_t i = 0; i + 1 < clip.size() && index < mix.size(); i += 2 * stride, ++index) {
            if (!--remaining) {
                return;
            }
            mix[index][0] += clip[i];
            mix[index][1] += clip[i + 1];
        }
    });
    Meter meter;
    if (remaining) {
        for (auto pair : mix) {
            meter.add(pair[0]);
            meter.add(pair[1]);
        }
    }
    return meter.gain();
}

Audition previewSong(const std::filesystem::path &path, std::stop_token stop) {
    std::stop_source fallback(std::nostopstate);
    if (!stop.stop_possible()) {
        fallback = std::stop_source{};
        stop = fallback.get_token();
    }
    auto chart = bms::load(path, 0, true);
    assets::Resolver resolver{std::filesystem::canonical(path.parent_path())};
    Audition result{dedicated(chart, resolver, stop)};
    if (result.music.empty()) {
        chart.events.clear();
        result = render(prepare(chart, resolver.root, stop), stop);
    }
    Meter meter;
    for (size_t i = 0; i < result.music.size(); i++) {
        meter.add(result.music[i] + (result.keys.empty() ? 0 : result.keys[i]));
    }
    result.gain = meter.gain();
    return result;
}
}
