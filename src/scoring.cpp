#include "scoring.hpp"
#include "chart_rules.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace scoring {
namespace {
using Levels = std::array<float, 6>;
constexpr Levels floorValue{2, 2, 2, 0, 0, 0};
constexpr Levels border{60, 80, 80, 0, 0, 0};
constexpr std::array lamps{Lamp::LightAssistEasy, Lamp::Easy,     Lamp::Normal, Lamp::Hard,
                           Lamp::ExHard,          Lamp::FullCombo};

bool qualified(const Levels &levels, Gauge g) {
    auto i = std::to_underlying(g);
    return levels[i] > 0 && levels[i] >= border[i];
}

void update(Levels &levels, Grade grade, const Rules &rules, size_t count, float rate = 1) {
    if (rules.course) {
        auto [profile, initial, index, limit] = *rules.course;
        constexpr Levels standard[] = {{.15f, .12f, .06f, -1.5f, -3, -1.5f},
                                       {.15f, .12f, .03f, -3, -6, -3},
                                       {.15f, .06f, 0, -5, -10, -5}};
        constexpr Levels lr[] = {{.1f, .1f, .05f, -2, -3, -2},
                                 {.1f, .1f, .05f, -6, -10, -2},
                                 {.1f, .1f, .05f, -12, -20, -2}};
        auto values = standard[index];
        if (profile == CourseGauge::LR2) {
            values = lr[index];
        }

        if (profile == CourseGauge::Five) {
            constexpr float loss[]{-.5f, -1, -2.5f};
            float d = loss[index];
            values = {.01f, .01f, 0, d, 2 * d, d};
        }

        if (profile == CourseGauge::Nine) {
            values[5] = values[4];
        }

        if (profile == CourseGauge::Keyboard) {
            values[0] = .2f;
            values[1] = index == 2 ? .1f : .2f;
            values[2] = index == 2 ? 0 : .1f;
        }
        float &life = levels[3];
        float change = values[std::to_underlying(grade)];
        if (change < 0 && profile == CourseGauge::LR2 && index < 2 && life < 30) {
            change *= .6f;
        } else if (change < 0 && profile != CourseGauge::Five && profile != CourseGauge::LR2 &&
                   index == 0 && life < 25) {
            change *= std::array{.4f, .5f, .6f, .7f, .8f}[int(life) / 5];
        }

        if (life > 0) {
            life = std::clamp(life + change * rate, 0.f, 100.f);
        }

        return;
    }

    double total = rules.total;
    // Rows follow judgment order, columns follow gauge order.
    constexpr Levels changes[] = {{1, 1, 1, .15f, .15f, .15f},     {1, 1, 1, .12f, .06f, .06f},
                                  {.5f, .5f, .5f, .03f, 0, 0},     {-1.5f, -1.5f, -3, -5, -8, -100},
                                  {-3, -4.5f, -6, -10, -16, -100}, {-.5f, -1, -2, -5, -8, -10}};
    auto delta = changes[std::to_underlying(grade)];
    float limit = static_cast<float>(std::clamp((2 * total - 320) / count, 0., double(.15f)));
    for (size_t i = 0; i < levels.size(); ++i) {
        if (levels[i] == 0) {
            continue;
        }

        float change = delta[i];
        if (change > 0) {
            if (i < 3) {
                change = static_cast<float>(change * total / count);
            } else if (i < 5) {
                change *= limit / .15f;
            }
        } else if (i == 3 && levels[i] < 50) {
            constexpr float factors[]{.4f, .5f, .6f, .7f, .8f};
            change *= factors[static_cast<int>(levels[i]) / 10];
        }
        levels[i] = std::clamp(levels[i] + change * rate, floorValue[i], 100.f);
    }
}

struct Score {
    Rules rules;
    size_t count;
    Result result{};
    Levels levels{20, 20, 20, rules.course ? rules.course->initial : 100.f, 100, 100};
    Gauge active = rules.selected;
    int combo = 0, ex = 0;
    Grade worst = Grade::PG;

    void shift() {
        if (rules.shift == Shift::Best || rules.shift == Shift::Under) {
            auto top = rules.shift == Shift::Best ? Gauge::Hazard : rules.selected;
            active = std::min(active, rules.bottom);
            for (int g = std::to_underlying(top); g >= std::to_underlying(active); --g) {
                if (qualified(levels, Gauge(g))) {
                    active = Gauge(g);
                    break;
                }
            }
        } else if (levels[std::to_underlying(active)] == 0) {
            if (rules.shift == Shift::Survival) {
                active = Gauge::Normal;
            }
            result.stopped = rules.shift == Shift::None;
        }
    }

    void record(size_t index, int64_t time, int64_t offset, Grade grade, bool tail = false) {
        if (grade != Grade::Empty) {
            worst = std::max(worst, grade);
            combo = grade <= Grade::Good ? combo + 1 : 0;
            ex += grade == Grade::PG ? 2 : grade == Grade::Great ? 1 : 0;
        }
        update(levels, grade, rules, count);
        result.trace.push_back({index, time, offset, grade, combo, ex, levels, active, tail});
    }

    Lamp lamp() const {
        if (result.stopped || !qualified(levels, active)) {
            return Lamp::Failed;
        }

        if (rules.custom || rules.assistLevel == 2) {
            return Lamp::AssistEasy;
        }

        if (rules.assistLevel == 1) {
            return Lamp::LightAssistEasy;
        }

        if (worst == Grade::PG) {
            return Lamp::Max;
        }

        if (worst == Grade::Great) {
            return Lamp::Perfect;
        }

        if (worst == Grade::Good) {
            return Lamp::FullCombo;
        }

        return lamps[std::to_underlying(active)];
    }
};

struct Windows {
    int rank, lane;
    bool custom = false;
    Grade allowed = Grade::Good;

    int us(int ms) const {
        return (ms + (lane == 7 ? 10 : 0)) * 10 * rank;
    }

    Grade classify(int64_t offset, bool tail = false) const {
        auto distance = std::abs(offset);
        int limit = us(offset > 0 ? 220 : 280);
        int pg = std::min(limit, us(tail ? 120 : 20) * (custom ? 4 : 1));
        int great = std::min(limit, us(tail ? 160 : 60) * (custom ? 4 : 1));
        if (distance <= pg) {
            return Grade::PG;
        }

        if (allowed >= Grade::Great && distance <= great) {
            return Grade::Great;
        }

        if (allowed >= Grade::Good && distance <= us(tail ? 200 : 150)) {
            return Grade::Good;
        }

        if (tail || distance <= us(offset > 0 ? 220 : 280)) {
            return Grade::Bad;
        }

        return Grade::Empty;
    }
};

struct Hit {
    size_t index;
    int64_t offsetUs;
    Grade grade;
};

struct Body {
    size_t index;
    int64_t sinceUs, balanceUs = 0;
    bool cleared = false;
};

struct Lane {
    std::vector<size_t> notes;
    std::optional<Hit> hold, release;
    int owner = 0;
    unsigned pressed = 0;
    std::optional<Body> body;

    bool gaining() const {
        return pressed || (body && body->cleared);
    }
};

struct Replay {
    std::span<const Note> notes;
    Score score;
    std::array<Lane, 8> lanes{};
    std::vector<bool> done;
    // Merge silent deadlines with input, including tails with no release.
    enum class Event { Begin, Head, Tail };
    using Deadline = std::tuple<int64_t, int, size_t, Event>;
    std::vector<Deadline> deadlines;
    std::vector<bool> cleared;
    size_t cursor = 0, settled = 0;
    std::optional<int64_t> pendingUs;

    // Merge signed HCN crossings across lanes before the next discrete event.
    void sustain(int64_t time) {
        constexpr int64_t period = 200000;
        while (!score.result.stopped) {
            Lane *selected = nullptr;
            int64_t next = time;
            for (auto &lane : lanes) {
                if (!lane.body) {
                    continue;
                }

                auto &b = *lane.body;
                auto end = *notes[b.index].endUs;
                auto sign = lane.gaining() ? 1 : -1;
                auto crossing = b.sinceUs + period + 1 - sign * b.balanceUs;
                if (crossing < end && (crossing < next || (!selected && crossing == next))) {
                    selected = &lane;
                    next = crossing;
                }
            }

            for (auto &lane : lanes) {
                if (!lane.body) {
                    continue;
                }

                auto &b = *lane.body;
                if (next >= *notes[b.index].endUs) {
                    lane.body.reset();
                } else if (next > b.sinceUs) {
                    b.balanceUs += (next - b.sinceUs) * (lane.gaining() ? 1 : -1);
                    b.sinceUs = next;
                }
            }

            if (!selected) {
                break;
            }

            bool gain = selected->gaining();
            selected->body->balanceUs += gain ? -period : period;
            update(score.levels, gain ? Grade::Great : Grade::Bad, score.rules, score.count, .5f);
            score.shift();
            score.result.ticks.push_back(
                {next, score.levels, score.active, score.result.trace.size()});
        }
    }

    void startBody(size_t i, int64_t time) {
        const auto &n = notes[i];
        if (n.type == bms::Hold::HCN && time >= n.startUs && time < *n.endUs) {
            lanes[n.lane].body = Body{i, time, 0, cleared[i]};
        }
    }

    void prepare(std::span<const Edge> edges) {
        constexpr int64_t bound = 1000000000000;
        cleared.resize(notes.size());
        int64_t previous = 0;
        for (size_t i = 0; i < notes.size(); ++i) {
            auto [lane, start, end, type] = notes[i];
            if ((type != bms::Hold::LN && !end) || lane < 0 || lane >= 8 || start < previous ||
                start > bound || (end && (*end <= start || *end > bound))) {
                throw std::invalid_argument("Invalid note lane, time or order");
            }

            auto &ids = lanes[lane].notes;
            if (!ids.empty()) {
                auto last = notes[ids.back()];
                if (start <= last.endUs.value_or(last.startUs)) {
                    throw std::invalid_argument("Overlapping notes");
                }
            }
            ids.push_back(i);
            previous = start;
            deadlines.emplace_back(start + Windows{score.rules.rank, lane}.us(280) + 1, lane, i,
                                   Event::Head);
            if (type == bms::Hold::HCN) {
                deadlines.emplace_back(start, lane, i, Event::Begin);
            }
            bool charge = type != bms::Hold::LN;
            score.count += charge;
            if (end) {
                deadlines.emplace_back(*end + 1 +
                                           (charge ? Windows{score.rules.rank, lane}.us(280) : 0),
                                       lane, i, Event::Tail);
            }
        }
        previous = -bound;
        std::array<unsigned, 8> down{};
        for (auto [lane, time, press, direction] : edges) {
            unsigned bit = direction < 0 ? 2 : 1;
            if (lane < 0 || lane >= 8 || time < previous || time > bound ||
                (direction != 1 && (lane != 7 || direction != -1)) ||
                bool(down[lane] & bit) == press) {
                throw std::invalid_argument("Invalid input lane, order or transition");
            }

            down[lane] ^= bit;
            previous = time;
        }

        std::ranges::sort(deadlines);
    }

    std::optional<Hit> target(Windows w, int64_t time) const {
        auto &ids = lanes[w.lane].notes;
        int emptyLate = w.lane == 7 ? 160000 : 150000;
        auto first = std::ranges::lower_bound(ids, time - std::max(emptyLate, w.us(280)), {},
                                              [&](size_t i) { return notes[i].startUs; });
        std::optional<Hit> best;
        for (auto it = first; it != ids.end(); ++it) {
            size_t i = *it;
            auto offset = notes[i].startUs - time;
            if (offset >= 500000) {
                break;
            }
            // Combo cannot replace a pending target once later heads exceed GOOD.
            if (best && !done[best->index]) {
                if (best->offsetUs >= 0 || best->grade <= Grade::Good ||
                    (offset > 0 && w.classify(offset) > Grade::Good)) {
                    break;
                }

                if (done[i]) {
                    continue;
                }
            }

            if (done[i] && offset < -emptyLate) {
                best.reset();
                continue;
            }

            auto grade = done[i] ? Grade::Empty : w.classify(offset);
            if (!best || grade != Grade::Empty || std::abs(offset) < std::abs(best->offsetUs)) {
                best = Hit{i, offset, grade};
            }
        }

        return best;
    }

    void input(Edge edge) {
        auto [lane, time, press, direction] = edge;
        auto &state = lanes[lane];
        Windows w{score.rules.rank, lane, score.rules.custom,
                  score.rules.course ? score.rules.course->limit : Grade::Good};
        auto &hold = lanes[lane].hold;
        if (hold && notes[hold->index].type != bms::Hold::LN) {
            auto i = hold->index;
            auto offset = *notes[i].endUs - time;
            auto grade = std::abs(offset) > w.us(offset > 0 ? 220 : 280) ? Grade::Miss
                                                                         : w.classify(offset, true);
            if (press && (lane != 7 || direction == state.owner)) {
                return;
            }

            if (!press && lane == 7 && (direction != state.owner || grade != Grade::Miss)) {
                return;
            }

            score.record(i, time, offset, grade, true);
            cleared[i] = grade <= Grade::Good;
            if (state.body && state.body->index == i) {
                state.body->cleared = cleared[i];
            }
            hold.reset();
            return;
        }

        if (hold && press) {
            state.release.reset();
            return;
        }

        if (!press) {
            if (!hold || (lane == 7 && direction != state.owner)) {
                return;
            }

            auto [i, head, grade] = *hold;
            auto tail = *notes[i].endUs - time;
            grade = std::max(grade, w.classify(tail, true));
            auto offset = std::abs(head) > std::abs(tail) ? head : tail;
            state.owner = 0;
            if (offset > 0) {
                state.release = Hit{i, tail, grade};
                return;
            }

            score.record(i, time, offset, grade);
            hold.reset();
            return;
        }

        auto hit = target(w, time);
        if (!hit) {
            return;
        }

        auto [i, offset, grade] = *hit;
        if (grade != Grade::Empty) {
            done[i] = true;
        }

        if (notes[i].endUs && grade != Grade::Empty) {
            hold = hit;
            state.owner = direction;
            if (notes[i].type != bms::Hold::LN) {
                startBody(i, time);
                score.record(i, time, offset, grade);
                return;
            }

            if (*notes[i].endUs >= time) {
                return;
            }

            hold.reset();
        }
        score.record(i, time, offset, grade);
    }

    void expire(Deadline event) {
        auto [time, lane, i, kind] = event;

        auto &hold = lanes[lane].hold;
        if (kind == Event::Begin) {
            if (done[i]) {
                startBody(i, time);
            }
        } else if (kind == Event::Tail) {
            if (hold && hold->index == i) {
                if (notes[i].type == bms::Hold::LN) {
                    auto hit = lanes[lane].release.value_or(*hold);
                    score.record(i, time, hit.offsetUs, hit.grade);
                    lanes[lane].release.reset();
                } else {
                    score.record(i, time, *notes[i].endUs - time, Grade::Miss, true);
                }
                hold.reset();
            }
        } else if (!done[i]) {
            done[i] = true;
            score.record(i, time, notes[i].startUs - time, Grade::Miss);
            startBody(i, time);
            if (notes[i].type != bms::Hold::LN) {
                score.record(i, time, *notes[i].endUs - time, Grade::Miss, true);
            }
        }
    }

    // At most one input timestamp is open. Later edges and the live
    // watermark both drain it together with any coincident deadlines.
    void advance(int64_t through) {
        auto due = [&](int64_t time) {
            return cursor < deadlines.size() && std::get<0>(deadlines[cursor]) <= time;
        };
        while (!score.result.stopped && ((pendingUs && *pendingUs <= through) || due(through))) {
            auto time = pendingUs ? *pendingUs : std::get<0>(deadlines[cursor]);
            sustain(time);
            if (score.result.stopped) {
                break;
            }

            for (int lane = 0; lane < 8; ++lane) {
                auto &state = lanes[lane];
                if (state.release && state.release->grade == Grade::Bad) {
                    auto hit = *state.release;
                    score.record(hit.index, time, hit.offsetUs, hit.grade);
                    state.release.reset();
                    state.hold.reset();
                }

                while (due(time) && std::get<1>(deadlines[cursor]) == lane) {
                    expire(deadlines[cursor++]);
                }
            }
            pendingUs.reset();
            auto &trace = score.result.trace;
            if (settled < trace.size()) {
                score.shift();
                while (settled < trace.size()) {
                    trace[settled++].active = score.active;
                }
            }
        }
        sustain(through);
        score.result.lamp = score.lamp();
    }
};
} // namespace

static void validate(std::span<const Note> notes, Rules rules) {
    auto valid = [](Gauge g) { return g >= Gauge::Assist && g <= Gauge::Hazard; };
    if (rules.course &&
        (rules.selected != Gauge::Hard || rules.shift != Shift::None || rules.course->index < 0 ||
         rules.course->index > 2 || !(rules.course->initial > 0 && rules.course->initial <= 100))) {
        throw std::invalid_argument("Invalid course gauge");
    }

    if (notes.empty() || notes.size() > 1000000 || !bms::supportedRules(rules.rank, rules.total) ||
        !valid(rules.selected) || !valid(rules.bottom) || rules.shift < Shift::None ||
        rules.shift > Shift::Under) {
        throw std::invalid_argument("Invalid note count or scoring rules");
    }
}

struct Live::State {
    Replay replay;
};

Live::Live(std::span<const Note> notes, Rules rules) {
    validate(notes, rules);
    state = std::make_unique<State>(
        State{Replay{notes, {rules, notes.size()}, {}, std::vector<bool>(notes.size()), {}}});
    state->replay.prepare({});
}

Live::~Live() = default;

void Live::advance(int64_t time) {
    state->replay.advance(time);
}

void Live::mine(int64_t time, double damage) {
    auto &score = state->replay.score;
    for (size_t i = 0; i < score.levels.size(); ++i) {
        score.levels[i] = std::max(floorValue[i], score.levels[i] - float(damage));
    }
    score.shift();
    score.result.ticks.push_back({time, score.levels, score.active, score.result.trace.size()});
    score.result.lamp = score.lamp();
}

std::optional<size_t> Live::passing(int lane) const {
    const auto &body = state->replay.lanes.at(lane).body;
    if (body) {
        return body->index;
    }

    return {};
}

bool Live::gaining(int lane) const {
    return state->replay.lanes.at(lane).gaining();
}

bool Live::holdingScratch() const {
    return heldNote(7).has_value();
}

std::optional<size_t> Live::heldNote(int lane) const {
    if (lane < 0 || lane >= 8) {
        return {};
    }

    const auto &hold = state->replay.lanes[lane].hold;
    if (!hold) {
        return {};
    }

    return hold->index;
}

void Live::input(Edge e, bool otherHeld) {
    if ((e.direction != 1 && (e.lane != 7 || e.direction != -1)) || e.lane < 0 || e.lane >= 8 ||
        e.timeUs < -1000000000000LL || e.timeUs > 1000000000000LL) {
        throw std::invalid_argument("Invalid live edge");
    }

    advance(e.timeUs - 1);
    auto &r = state->replay;
    r.lanes[e.lane].pressed = e.down || otherHeld;
    r.sustain(e.timeUs);
    if (!r.score.result.stopped) {
        r.pendingUs = e.timeUs;
        r.input(e);
    }
    r.score.result.lamp = r.score.lamp();
}

size_t Live::settled() const {
    return state->replay.settled;
}

const Result &Live::result() const {
    return state->replay.score.result;
}

Result evaluate(std::span<const Note> notes, std::span<const Edge> edges, Rules rules) {
    validate(notes, rules);
    Replay replay{notes, {rules, notes.size()}, {}, std::vector<bool>(notes.size()), {}};
    replay.prepare(edges);
    while (!edges.empty()) {
        auto time = edges.front().timeUs;
        replay.advance(time - 1);
        if (replay.score.result.stopped) {
            break;
        }

        size_t count = 0;
        for (auto e : edges) {
            if (e.timeUs != time) {
                break;
            }

            auto &pressed = replay.lanes[e.lane].pressed;
            unsigned bit = e.direction > 0 ? 1 : 2;
            if (e.down) {
                pressed |= bit;
            } else {
                pressed &= ~bit;
            }
            ++count;
        }
        replay.sustain(time);
        if (replay.score.result.stopped) {
            break;
        }

        replay.pendingUs = time;
        for (auto e : edges.first(count)) {
            replay.input(e);
        }
        edges = edges.subspan(count);
    }
    replay.advance(std::numeric_limits<int64_t>::max());
    return std::move(replay.score.result);
}
} // namespace scoring
