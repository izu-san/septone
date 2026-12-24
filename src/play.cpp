#include "play.hpp"
#include "lane_random.hpp"
#include "main_bpm.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

namespace play {
const Timeline::Segment &Timeline::segment(int64_t time) const {
    auto it = std::ranges::upper_bound(scroll, time, {}, &Segment::time);
    return it == scroll.begin() ? scroll.front() : *std::prev(it);
}

double Timeline::musicalDistance(int64_t time) const {
    auto &s = segment(time);
    return s.bars + (time - s.time) * s.bpm / 240000000.;
}

double Timeline::distance(int64_t time) const {
    auto it = std::ranges::upper_bound(rates, time, {}, &Rate::time);
    double bars = musicalDistance(time);
    if (it == rates.begin()) {
        return !rates.empty() && rates.front().time == 0 ? bars * rates.front().multiplier : bars;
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
    auto it = std::ranges::upper_bound(rates, visualUs, {}, &Rate::time);
    double scrollRate = it == rates.begin() ? 1. : std::prev(it)->multiplier;
    if (scrollRate <= 0 || speed <= 0 || cover >= 1) {
        return 0;
    }

    double ms = 240000. / segment(visualUs).running / speed / scrollRate * (1 - cover);
    return int(std::round(std::min(ms, double(std::numeric_limits<int>::max()))));
}

Timeline::Timeline(const bms::Chart &chart, int assist, bool automatic)
    : rules(chart.rules), autoplay(automatic), images(chart.images) {
    if (!rules.supported()) {
        throw UnsupportedRules("Unsupported " + rules.label() +
                               ". Requires rank 25-125% and TOTAL above 0 up to 1000000.");
    }

    auto add = [&](int64_t us, double bpm) {
        if (!std::isfinite(bpm) || bpm < 0 || (scroll.empty() && bpm == 0) ||
            (!scroll.empty() && us < scroll.back().time)) {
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
        add(e.time, e.bpm);
    }

    if (chart.pulses) {
        auto &p = *chart.pulses;
        double bpm = p.initialBpm;
        add(0, bpm);
        for (auto &[pulse, point] : p.points) {
            if (point.bpm) {
                add(point.timeUs, bpm = *point.bpm);
            }

            if (point.stop) {
                add(point.timeUs, 0);
                auto resume =
                    point.timeUs + std::llround(60000000.L * *point.stop / (bpm * p.resolution));
                auto next = p.points.upper_bound(pulse);
                if (next != p.points.end()) {
                    resume = std::min<long long>(resume, next->second.timeUs);
                }
                add(resume, bpm);
            }
        }
        images = p.images;
        for (auto v : p.visuals) {
            tracks[int(v.kind)].push_back({p.points.at(v.pulse).timeUs, v.id});
        }

        auto time = [&](bms::Position pos) {
            uint64_t width = 4ULL * p.resolution;
            return p.points.at(pos.measure * width + pos.numerator * width / pos.denominator)
                .timeUs;
        };
        for (auto &n : chart.notes) {
            notes.push_back({n.lane, time(n.start),
                             n.end ? std::optional(time(*n.end)) : std::nullopt, n.type});
        }
    } else {
        if (images.contains(0)) {
            tracks[2].push_back({0, 0});
        }

        for (auto [us, track, id] : chart.visuals) {
            tracks[track].push_back({us, id});
        }

        for (size_t i = 0; i < chart.notes.size(); ++i) {
            notes.push_back({chart.notes[i].lane, chart.times.at(i).first, chart.times.at(i).second,
                             chart.notes[i].type});
        }
    }
    hasHolds = std::ranges::any_of(notes, [](auto &n) { return n.end.has_value(); });
    if (scroll.empty()) {
        throw UnsupportedRules("Missing chart tempo");
    }

    double initial = segment(0).running;
    for (size_t i = 0; i < scroll.size(); ++i) {
        if (i + 1 < scroll.size() && scroll[i].time == scroll[i + 1].time) {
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
        if (!rates.empty() && rates.back().time == time) {
            rates.back().multiplier = rate;
        } else {
            rates.push_back({time, rate, musicalDistance(time), distance(time)});
        }
    }
    double startRate = !rates.empty() && rates.front().time == 0 ? rates.front().multiplier : 1.;
    for (auto &r : rates) {
        if (r.multiplier != startRate) {
            variableSpeed = true;
        }
    }

    for (auto &e : chart.events) {
        if (e.damage) {
            hasMines = true;
            if (assist & 64) {
                continue;
            }

            mines.push_back(e);
            finish = std::max(finish, e.time);
        }
        assignments.at(e.lane)[e.time] = e.damage ? Sound::Mine : Sound::Hidden;
    }

    for (auto &n : notes) {
        assignments.at(n.lane)[n.start] = Sound::Head;
    }

    if (assist & 8) {
        for (auto &n : notes) {
            n.end.reset();
            n.type = bms::Hold::LN;
        }
    }

    for (const auto &n : notes) {
        judgments += 1 + (n.type != bms::Hold::LN);
    }

    if ((assist & 2) && !scroll.empty()) {
        double bpm = segment(0).running;
        scroll = {{0, bpm, 0, bpm}};
        base.fill(bpm);
        rates = {{0, startRate, 0, 0}};
    }

    for (auto &n : notes) {
        finish = std::max({finish, n.start, n.end.value_or(0)});
    }
    // LaneRenderer counts timeline judgments, including charge releases.
    std::map<double, int> counts;
    for (const auto &n : notes) {
        ++counts[segment(n.start).running];
        if (n.end && n.type != bms::Hold::LN) {
            ++counts[segment(*n.end).running];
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
                if (!s.bpm || segment(s.time).running != s.bpm || !seen.insert(s.bpm).second) {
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
            actions.push_back({notes[i].start, i, false});
            if (notes[i].end) {
                actions.push_back({*notes[i].end, i, true});
            }
        }

        std::stable_sort(actions.begin(), actions.end(), [](auto a, auto b) {
            return a.time != b.time ? a.time < b.time : a.tail > b.tail;
        });
        for (auto &e : chart.events) {
            if (!e.damage) {
                finish = std::max(finish, e.time);
            }
        }

        for (auto &e : chart.pulses ? chart.pulses->sounds : chart.timed) {
            if (!e.note) {
                finish = std::max(finish, e.timeUs);
            }
        }

        for (int i : {0, 1}) {
            for (auto cue : tracks[i]) {
                finish = std::max(finish, cue.time);
            }
        }
        finish -= finish % 1000;
    }
    finish += 5000000;
}

int Timeline::assistLevel(int mode, int flags) const {
    if ((flags & 1) || ((flags & 8) && hasHolds)) {
        return 2;
    }

    return mode >= 5 || ((flags & 64) && hasMines) || ((flags & 2) && variableSpeed) ||
           ((flags & 32) && variableBpm);
}

Frame Timeline::at(int64_t now, std::optional<int64_t> miss) const {
    Frame result{};
    for (int i = 0; i < 3; ++i) {
        auto &track = tracks[i];
        auto end = std::ranges::upper_bound(track, now, {}, &Cue::time);
        if (end == track.begin()) {
            continue;
        }

        auto cue = *std::prev(end);
        if (i == 2) {
            if (!miss || now < *miss || now - *miss >= 500000) {
                continue;
            }

            cue.time = std::max(cue.time, *miss);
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

bms::Mapping arrange(bms::Chart &chart, int mode, uint32_t seed, int flags) {
    if (mode < 0 || mode > 9) {
        throw UnsupportedRules("Invalid layout");
    }

    if (mode <= 2) {
        return bms::layout(bms::Mode(mode), seed);
    }

    bms::LaneRandom random(seed);
    auto mapping = bms::layout(bms::Mode::Normal, 0);
    if (mode == 3) {
        int step = random.pick(2) ? 1 : 6;
        int from = random.pick(6) + (step == 1);
        for (int i = 0; i < 7; ++i) {
            mapping[(from + i * step) % 7] = i;
        }

        return mapping;
    }

    if (mode == 8) {
        int count = 8;
        auto available = mapping;
        for (int i = 0; i < count; ++i) {
            int index = random.pick(count - i);
            mapping[available[index]] = i;
            std::move(available.begin() + index + 1, available.begin() + count - i,
                      available.begin() + index);
        }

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

    Timeline t(chart, flags);
    std::map<int64_t, Row> rows;
    for (size_t i = 0; i < t.notes.size(); ++i) {
        auto &n = t.notes[i];
        rows[n.start].heads.push_back(i);
        if (n.end) {
            rows[*n.end].tails.push_back(n.lane);
        }
    }

    for (size_t i = 0; i < chart.events.size(); ++i) {
        auto &e = chart.events[i];
        if (!e.damage || !(flags & 64)) {
            rows[e.time].events.push_back(i);
        }
    }
    int count = mode >= 7 ? 8 : 7;
    int step = mode == 5 ? random.pick(6) + 1 : 0, rotation = 0;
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

        if (mode == 5) {
            if (sources.size() == 7) {
                rotation = (rotation + step) % 7;
            }

            for (int lane : sources) {
                dest[lane] = (lane + rotation) % 7;
            }
        } else {
            std::vector<int> ready, recent;
            for (int lane : free) {
                (ms - last[lane] > (mode == 6 || mode == 7 ? 125 : 40) ? ready : recent)
                    .push_back(lane);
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

                if (mode == 7 && ms - last[7] > 40 && std::ranges::find(free, 7) != free.end()) {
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
            if (n.end && n.lane < count) {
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
