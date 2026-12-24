#include "play.hpp"
#include "lane_random.hpp"
#include "main_bpm.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

namespace play {
const Timeline::Segment &Timeline::segment(int64_t time) const {
    auto it = std::ranges::upper_bound(scroll, time, {}, &Segment::timeUs);
    return it == scroll.begin() ? scroll.front() : *std::prev(it);
}

double Timeline::musicalDistance(int64_t time) const {
    auto &s = segment(time);
    return s.bars + (time - s.timeUs) * s.bpm / 240000000.;
}

double Timeline::distance(int64_t time) const {
    auto it = std::ranges::upper_bound(rates, time, {}, &Rate::timeUs);
    double bars = musicalDistance(time);
    if (it == rates.begin()) {
        return !rates.empty() && rates.front().timeUs == 0 ? bars * rates.front().multiplier : bars;
    }

    auto &r = *std::prev(it);
    return r.position + (bars - r.bars) * r.multiplier;
}

float Timeline::hispeed(const settings::LaneView &v) const {
    if (!v.fix) {
        return v.speed / 100.f;
    }

    return fixedSpeed(v, base.at(v.fix));
}

float Timeline::fixedSpeed(const settings::LaneView &v, double bpm) {
    float visible = 1 - v.effectiveCover() / 1000.f;
    double value = 240000. / bpm / v.duration * visible;
    return static_cast<float>(std::clamp(value, double(std::numeric_limits<float>::min()),
                                         double(std::numeric_limits<float>::max())));
}

int Timeline::durationAt(int64_t visualUs, float speed, double cover) const {
    auto it = std::ranges::upper_bound(rates, visualUs, {}, &Rate::timeUs);
    double scrollRate = it == rates.begin() ? 1. : std::prev(it)->multiplier;
    if (scrollRate <= 0 || speed <= 0 || cover >= 1) {
        return 0;
    }

    double ms = 240000. / segment(visualUs).running / speed / scrollRate * (1 - cover);
    return int(std::round(std::min(ms, double(std::numeric_limits<int>::max()))));
}

Timeline::Timeline(const bms::Chart &chart, Assist assist, bool automatic)
    : rules(chart.rules), autoplay(automatic), images(chart.images) {
    if (!rules.supported()) {
        throw UnsupportedRules("Unsupported " + rules.label() +
                               ". Requires rank 25-125% and TOTAL above 0 up to 1000000.");
    }

    auto add = [&](int64_t us, double bpm) {
        if (!std::isfinite(bpm) || bpm < 0 || (scroll.empty() && bpm == 0) ||
            (!scroll.empty() && us < scroll.back().timeUs)) {
            throw UnsupportedRules("Invalid scroll timing");
        }

        double bars = scroll.empty() ? 0 : musicalDistance(us);
        if (scroll.empty()) {
            base.fill(bpm);
        }

        if (bpm > 0) {
            base[2] = std::max(base[2], bpm);
            base[4] = std::min(base[4], bpm);
        }
        scroll.push_back({us, bpm, bars, bpm > 0 ? bpm : scroll.back().running});
    };
    for (auto e : chart.tempo) {
        add(e.timeUs, e.bpm);
    }

    if (!chart.bmson && images.contains(0)) {
        tracks[2].push_back({0, 0});
    }
    for (auto [us, track, id] : chart.visuals) {
        tracks[track].push_back({us, id});
    }

    for (size_t i = 0; i < chart.notes.size(); ++i) {
        notes.push_back({chart.notes[i].lane, chart.times.at(i).startUs, chart.times.at(i).endUs,
                         chart.notes[i].type});
    }
    hasHolds = std::ranges::any_of(notes, [](auto &n) { return n.endUs.has_value(); });
    if (scroll.empty()) {
        throw UnsupportedRules("Missing chart tempo");
    }

    double initial = segment(0).running;
    for (size_t i = 0; i < scroll.size(); ++i) {
        if (i + 1 < scroll.size() && scroll[i].timeUs == scroll[i + 1].timeUs) {
            continue;
        }

        if (scroll[i].running != initial) {
            variableBpm = true;
        }

        if (scroll[i].bpm != initial) {
            variableSpeed = true;
        }
    }

    for (auto [time, rate] : chart.rates) {
        if (!rates.empty() && rates.back().timeUs == time) {
            rates.back().multiplier = rate;
        } else {
            rates.push_back({time, rate, musicalDistance(time), distance(time)});
        }
    }
    double startRate = !rates.empty() && rates.front().timeUs == 0 ? rates.front().multiplier : 1.;
    for (auto &r : rates) {
        if (r.multiplier != startRate) {
            variableSpeed = true;
        }
    }

    for (auto &e : chart.events) {
        if (e.damage) {
            hasMines = true;
            if (enabled(assist, Assist::RemoveMines)) {
                continue;
            }

            mines.push_back(e);
            finishUs = std::max(finishUs, e.timeUs);
        }
        assignments.at(e.lane)[e.timeUs] = e.damage ? Sound::Mine : Sound::Hidden;
    }

    for (auto &n : notes) {
        assignments.at(n.lane)[n.startUs] = Sound::Head;
    }

    if (enabled(assist, Assist::Legacy)) {
        for (auto &n : notes) {
            n.endUs.reset();
            n.type = bms::Hold::LN;
        }
    }

    for (const auto &n : notes) {
        judgments += 1 + (n.type != bms::Hold::LN);
    }

    if (enabled(assist, Assist::Constant) && !scroll.empty()) {
        double bpm = segment(0).running;
        scroll = {{0, bpm, 0, bpm}};
        base.fill(bpm);
        rates = {{0, startRate, 0, 0}};
    }

    for (auto &n : notes) {
        finishUs = std::max({finishUs, n.startUs, n.endUs.value_or(0)});
    }
    // LaneRenderer counts timeline judgments, including charge releases.
    std::map<double, int> counts;
    for (const auto &n : notes) {
        ++counts[segment(n.startUs).running];
        if (n.endUs && n.type != bms::Hold::LN) {
            ++counts[segment(*n.endUs).running];
        }
    }

    if (!counts.empty()) {
        auto most = std::ranges::max_element(counts, {}, [](auto &e) { return e.second; });
        base[3] = most->first;
        int maximum = most->second;
        if (std::ranges::count_if(counts, [&](auto &e) { return e.second == maximum; }) > 1) {
            detail::TempoOrder order;
            std::set<double> seen;
            for (const auto &s : scroll) {
                if (!s.bpm || segment(s.timeUs).running != s.bpm || !seen.insert(s.bpm).second) {
                    continue;
                }

                counts.try_emplace(s.bpm, 0);
                order.add(s.bpm);
            }
            base[3] = order.first(counts, maximum);
        }
    }

    if (autoplay) {
        for (size_t i = 0; i < notes.size(); ++i) {
            actions.push_back({notes[i].startUs, i, false});
            if (notes[i].endUs) {
                actions.push_back({*notes[i].endUs, i, true});
            }
        }

        std::stable_sort(actions.begin(), actions.end(), [](auto a, auto b) {
            return a.timeUs != b.timeUs ? a.timeUs < b.timeUs : a.tail > b.tail;
        });
        for (auto &e : chart.events) {
            if (!e.damage) {
                finishUs = std::max(finishUs, e.timeUs);
            }
        }

        for (auto &e : chart.timed) {
            if (!e.note) {
                finishUs = std::max(finishUs, e.timeUs);
            }
        }

        for (int i : {0, 1}) {
            for (auto cue : tracks[i]) {
                finishUs = std::max(finishUs, cue.timeUs);
            }
        }
        finishUs -= finishUs % 1000;
    }
    finishUs += 5000000;
}

int Timeline::assistLevel(bms::Mode mode, Assist flags) const {
    if (enabled(flags, Assist::WidenJudgment) || (enabled(flags, Assist::Legacy) && hasHolds)) {
        return 2;
    }

    return mode >= bms::Mode::Spiral || (enabled(flags, Assist::RemoveMines) && hasMines) ||
           (enabled(flags, Assist::Constant) && variableSpeed) ||
           (enabled(flags, Assist::BpmGuide) && variableBpm);
}

Frame Timeline::at(int64_t now, std::optional<int64_t> miss) const {
    Frame result{};
    for (int i = 0; i < 3; ++i) {
        auto &track = tracks[i];
        auto end = std::ranges::upper_bound(track, now, {}, &Cue::timeUs);
        if (end == track.begin()) {
            continue;
        }

        auto cue = *std::prev(end);
        if (i == 2) {
            if (!miss || now < *miss || now - *miss >= 500000) {
                continue;
            }

            cue.timeUs = std::max(cue.timeUs, *miss);
        }
        result[i] = cue;
    }

    return result;
}

RetrySeeds retrySeeds(uint32_t placement, bool reroll, bool assisted, bool branches,
                      std::mt19937 &rng) {
    if (reroll || assisted) {
        placement = rng() % 16777216;
    }
    RetrySeeds next{placement, std::nullopt, reroll || assisted};
    if (branches && next.reload) {
        next.branch = rng();
    }

    return next;
}

bms::Mapping arrange(bms::Chart &chart, bms::Mode mode, uint32_t seed, Assist flags) {
    if (!bms::valid(mode)) {
        throw UnsupportedRules("Invalid layout");
    }

    if (bms::hasLaneMapping(mode)) {
        return bms::layout(mode, seed);
    }

    if (mode == bms::Mode::RandomEx) {
        const auto mapping = bms::layout(mode, seed);

        for (auto &n : chart.notes) {
            n.lane = mapping.at(n.lane);
        }

        for (auto &e : chart.events) {
            e.lane = mapping.at(e.lane);
        }
        chart.validateEvents();
        return bms::layout(bms::Mode::Normal, 0);
    }

    // Only occupied rows consume draws. Tails release their lanes after
    // the row, returning each lane to the end of its own free list.
    struct Row {
        std::vector<size_t> heads, events;
        std::vector<int> tails;
    };

    bms::LaneRandom random(seed);
    const auto mapping = bms::layout(bms::Mode::Normal, 0);
    Timeline t(chart, flags);
    std::map<int64_t, Row> rows;
    for (size_t i = 0; i < t.notes.size(); ++i) {
        auto &n = t.notes[i];
        rows[n.startUs].heads.push_back(i);
        if (n.endUs) {
            rows[*n.endUs].tails.push_back(n.lane);
        }
    }

    for (size_t i = 0; i < chart.events.size(); ++i) {
        auto &e = chart.events[i];
        if (!e.damage || !enabled(flags, Assist::RemoveMines)) {
            rows[e.timeUs].events.push_back(i);
        }
    }
    const int count = mode >= bms::Mode::AllScratch ? 8 : 7;
    const int repeatDelayMs =
        mode == bms::Mode::HRandom || mode == bms::Mode::AllScratch ? 125 : 40;
    int step = mode == bms::Mode::Spiral ? random.pick(6) + 1 : 0, rotation = 0;
    auto dest = mapping;
    std::vector<int> sources(mapping.begin(), mapping.begin() + count), free = sources;
    std::array<int64_t, 8> last;
    last.fill(-10000);
    for (auto &[us, row] : rows) {
        auto ms = us / 1000;
        if (auto it = chart.shuffleMillis.find(us); it != chart.shuffleMillis.end()) {
            ms = it->second;
        }

        std::array<bool, 8> hits{};
        for (auto i : row.heads) {
            hits.at(t.notes[i].lane) = true;
        }

        if (mode == bms::Mode::Spiral) {
            if (sources.size() == 7) {
                rotation = (rotation + step) % 7;
            }

            for (int lane : sources) {
                dest[lane] = (lane + rotation) % 7;
            }
        } else {
            std::vector<int> ready, recent;
            for (int lane : free) {
                (ms - last[lane] > repeatDelayMs ? ready : recent).push_back(lane);
            }

            auto draw = [&](std::vector<int> &pool) {
                int index = random.pick(pool.size());
                int lane = pool[index];
                pool.erase(pool.begin() + index);
                return lane;
            };
            for (int lane : sources) {
                if (!hits[lane]) {
                    continue;
                }

                if (mode == bms::Mode::AllScratch && ms - last[7] > 40 &&
                    std::ranges::find(free, 7) != free.end()) {
                    dest[lane] = 7;
                    std::erase(ready, 7);
                    std::erase(recent, 7);
                } else if (!ready.empty()) {
                    dest[lane] = draw(ready);
                } else {
                    auto oldest = std::ranges::min(recent, {}, [&](int l) { return last[l]; });
                    std::vector<int> tied;
                    for (int l : recent) {
                        if (last[l] == last[oldest]) {
                            tied.push_back(l);
                        }
                    }
                    dest[lane] = draw(tied);
                    std::erase(recent, dest[lane]);
                }
                last[dest[lane]] = ms;
            }
            ready.insert(ready.end(), recent.begin(), recent.end());
            for (int lane : sources) {
                if (!hits[lane]) {
                    dest[lane] = draw(ready);
                }
            }
        }

        for (auto i : row.heads) {
            auto &n = t.notes[i];
            chart.notes[i].lane = dest[n.lane];
            if (n.endUs && n.lane < count) {
                std::erase(sources, n.lane);
                std::erase(free, dest[n.lane]);
            }
        }

        for (auto i : row.events) {
            auto &lane = chart.events[i].lane;
            lane = dest.at(lane);
        }

        std::ranges::sort(row.tails);
        for (int lane : row.tails) {
            if (lane < count) {
                sources.push_back(lane);
                free.push_back(dest[lane]);
            }
        }
    }

    return mapping;
}
} // namespace play
