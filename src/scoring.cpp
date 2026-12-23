#include "scoring.hpp"
#include "chart_rules.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace scoring {
namespace {
using Levels = std::array<float, 6>;
constexpr Levels floorValue{2, 2, 2, 0, 0, 0};
constexpr Levels border{60, 80, 80, 0, 0, 0};
constexpr std::array lamps{Lamp::LightAssistEasy, Lamp::Easy,
                           Lamp::Normal,          Lamp::Hard,
                           Lamp::ExHard,          Lamp::FullCombo};
bool qualified(const Levels &levels, Gauge g) {
  auto i = std::to_underlying(g);
  return levels[i] > 0 && levels[i] >= border[i];
}
void update(Levels &levels, Grade grade, double total, size_t count) {
  // Rows follow judgment order, columns follow gauge order.
  constexpr Levels changes[] = {
      {1, 1, 1, .15f, .15f, .15f},     {1, 1, 1, .12f, .06f, .06f},
      {.5f, .5f, .5f, .03f, 0, 0},     {-1.5f, -1.5f, -3, -5, -8, -100},
      {-3, -4.5f, -6, -10, -16, -100}, {-.5f, -1, -2, -5, -8, -10}};
  auto delta = changes[std::to_underlying(grade)];
  float limit = static_cast<float>(
      std::clamp((2 * total - 320) / count, 0., double(.15f)));
  for (size_t i = 0; i < levels.size(); ++i) {
    if (levels[i] == 0)
      continue;
    float change = delta[i];
    if (change > 0) {
      if (i < 3)
        change = static_cast<float>(change * total / count);
      else if (i < 5)
        change *= limit / .15f;
    } else if (i == 3 && levels[i] < 50) {
      constexpr float factors[]{.4f, .5f, .6f, .7f, .8f};
      change *= factors[static_cast<int>(levels[i]) / 10];
    }
    levels[i] = std::clamp(levels[i] + change, floorValue[i], 100.f);
  }
}
struct Score {
  Rules rules;
  size_t count;
  Result result{};
  Levels levels{20, 20, 20, 100, 100, 100};
  Gauge active = rules.selected;
  int combo = 0, ex = 0;
  Grade worst = Grade::PG;

  void shift() {
    if (rules.shift == Shift::Best || rules.shift == Shift::Under) {
      auto top = rules.shift == Shift::Best ? Gauge::Hazard : rules.selected;
      active = std::min(active, rules.bottom);
      for (int g = std::to_underlying(top); g >= std::to_underlying(active);
           --g) {
        if (qualified(levels, Gauge(g))) {
          active = Gauge(g);
          break;
        }
      }
    } else if (levels[std::to_underlying(active)] == 0) {
      if (rules.shift == Shift::Survival)
        active = Gauge::Normal;
      result.stopped = rules.shift == Shift::None;
    }
  }
  void record(size_t index, int64_t time, int64_t offset, Grade grade) {
    if (grade != Grade::Empty) {
      worst = std::max(worst, grade);
      combo = grade <= Grade::Good ? combo + 1 : 0;
      ex += grade == Grade::PG ? 2 : grade == Grade::Great ? 1 : 0;
    }
    update(levels, grade, rules.total, count);
    shift();
    result.trace.push_back(
        {index, time, offset, grade, combo, ex, levels, active});
  }
  Lamp lamp() const {
    if (result.stopped || !qualified(levels, active))
      return Lamp::Failed;
    if (worst == Grade::PG)
      return Lamp::Max;
    if (worst == Grade::Great)
      return Lamp::Perfect;
    if (worst == Grade::Good)
      return Lamp::FullCombo;
    return lamps[std::to_underlying(active)];
  }
};

struct Windows {
  int rank, lane;
  bool custom = false;
  int us(int ms) const { return (ms + (lane == 7 ? 10 : 0)) * 10 * rank; }
  Grade classify(int64_t offset, bool tail = false) const {
    auto distance = std::abs(offset);
    int limit = us(offset > 0 ? 220 : 280);
    int pg = std::min(limit, us(tail ? 120 : 20) * (custom ? 4 : 1));
    int great = std::min(limit, us(tail ? 160 : 60) * (custom ? 4 : 1));
    if (distance <= pg)
      return Grade::PG;
    if (distance <= great)
      return Grade::Great;
    if (distance <= us(tail ? 200 : 150))
      return Grade::Good;
    if (tail || distance <= us(offset > 0 ? 220 : 280))
      return Grade::Bad;
    return Grade::Empty;
  }
};
struct Hit {
  size_t index;
  int64_t offset;
  Grade grade;
};
struct Lane {
  std::vector<size_t> notes;
  std::optional<Hit> hold;
};
struct Replay {
  std::span<const Note> notes;
  Score score;
  std::array<Lane, 8> lanes{};
  std::vector<bool> done;
  // Merge silent deadlines with input, including tails with no release.
  using Deadline = std::tuple<int64_t, int, size_t, bool>;
  std::vector<Deadline> deadlines;

  void prepare(std::span<const Edge> edges) {
    constexpr int64_t bound = 1000000000000;
    int64_t previous = 0;
    for (size_t i = 0; i < notes.size(); ++i) {
      auto [lane, start, end] = notes[i];
      if (lane < 0 || lane >= 8 || start < previous || start > bound ||
          (end && (*end <= start || *end > bound)))
        throw std::invalid_argument("Invalid note lane, time or order");
      auto &ids = lanes[lane].notes;
      if (!ids.empty()) {
        auto last = notes[ids.back()];
        if (start <= last.end.value_or(last.start))
          throw std::invalid_argument("Overlapping notes");
      }
      ids.push_back(i);
      previous = start;
      deadlines.emplace_back(
          start + Windows{score.rules.rank, lane}.us(280) + 1, lane, i, false);
      if (end)
        deadlines.emplace_back(*end + 1, lane, i, true);
    }
    previous = -bound;
    std::array<bool, 8> down{};
    for (auto [lane, time, press] : edges) {
      if (lane < 0 || lane >= 8 || time < previous || time > bound ||
          down[lane] == press)
        throw std::invalid_argument("Invalid input lane, order or transition");
      down[lane] = press;
      previous = time;
    }
    std::ranges::sort(deadlines);
  }

  std::optional<Hit> target(Windows w, int64_t time) const {
    auto &ids = lanes[w.lane].notes;
    int emptyLate = w.lane == 7 ? 160000 : 150000;
    auto first =
        std::ranges::lower_bound(ids, time - std::max(emptyLate, w.us(280)), {},
                                 [&](size_t i) { return notes[i].start; });
    std::optional<Hit> best;
    for (auto it = first; it != ids.end(); ++it) {
      size_t i = *it;
      auto offset = notes[i].start - time;
      if (offset >= 500000)
        break;
      // Combo cannot replace a pending target once later heads exceed GOOD.
      if (best && !done[best->index]) {
        if (best->offset >= -w.us(w.custom ? 240 : 150) ||
            offset > w.us(w.custom ? 220 : 150))
          break;
        if (done[i])
          continue;
      }
      if (done[i] && offset < -emptyLate) {
        best.reset();
        continue;
      }
      auto grade = done[i] ? Grade::Empty : w.classify(offset);
      if (!best || grade != Grade::Empty ||
          std::abs(offset) < std::abs(best->offset))
        best = Hit{i, offset, grade};
    }
    return best;
  }

  void input(Edge edge) {
    auto [lane, time, press] = edge;
    Windows w{score.rules.rank, lane, score.rules.custom};
    auto &hold = lanes[lane].hold;
    if (!press) {
      if (!hold)
        return;
      auto [i, head, grade] = *hold;
      auto tail = *notes[i].end - time;
      grade = std::max(grade, w.classify(tail, true));
      auto offset = std::abs(head) > std::abs(tail) ? head : tail;
      if (grade == Grade::Bad && offset > 0)
        offset = tail;
      score.record(i, time, offset, grade);
      hold.reset();
      return;
    }
    auto hit = target(w, time);
    if (!hit)
      return;
    auto [i, offset, grade] = *hit;
    if (grade != Grade::Empty)
      done[i] = true;
    if (notes[i].end && grade != Grade::Empty) {
      hold = hit;
      if (*notes[i].end >= time)
        return;
      hold.reset();
    }
    score.record(i, time, offset, grade);
  }

  void expire(Deadline event) {
    auto [time, lane, i, tail] = event;
    auto &hold = lanes[lane].hold;
    if (tail) {
      if (hold && hold->index == i) {
        score.record(i, time, hold->offset, hold->grade);
        hold.reset();
      }
    } else if (!done[i]) {
      done[i] = true;
      score.record(i, time, notes[i].start - time, Grade::Miss);
    }
  }
};
} // namespace
static void validate(std::span<const Note> notes, Rules rules) {
  auto valid = [](Gauge g) { return g >= Gauge::Assist && g <= Gauge::Hazard; };
  if (notes.empty() || notes.size() > 1000000 ||
      !bms::supportedRules(rules.rank, rules.total) || !valid(rules.selected) ||
      !valid(rules.bottom) || rules.shift < Shift::None ||
      rules.shift > Shift::Under)
    throw std::invalid_argument("Invalid note count or scoring rules");
}
struct Live::State {
  Replay replay;
  size_t next = 0;
};
Live::Live(std::span<const Note> notes, Rules rules) {
  validate(notes, rules);
  state = std::make_unique<State>(State{Replay{
      notes, {rules, notes.size()}, {}, std::vector<bool>(notes.size()), {}}});
  state->replay.prepare({});
}
Live::~Live() = default;
void Live::advance(int64_t time) {
  auto &r = state->replay;
  while (!r.score.result.stopped && state->next < r.deadlines.size() &&
         std::get<0>(r.deadlines[state->next]) <= time)
    r.expire(r.deadlines[state->next++]);
  r.score.result.lamp = r.score.lamp();
}
bool Live::holdingScratch() const { return heldNote(7).has_value(); }
std::optional<size_t> Live::heldNote(int lane) const {
  if (lane < 0 || lane >= 8)
    return {};
  const auto &hold = state->replay.lanes[lane].hold;
  if (!hold)
    return {};
  return hold->index;
}
void Live::input(Edge e) {
  if (e.lane < 0 || e.lane >= 8 || e.time < -1000000000000LL ||
      e.time > 1000000000000LL)
    throw std::invalid_argument("Invalid live edge");
  advance(e.time - 1);
  auto &r = state->replay;
  if (!r.score.result.stopped)
    r.input(e);
  r.score.result.lamp = r.score.lamp();
}
const Result &Live::result() const { return state->replay.score.result; }
Result evaluate(std::span<const Note> notes, std::span<const Edge> edges,
                Rules rules) {
  validate(notes, rules);
  Replay replay{
      notes, {rules, notes.size()}, {}, std::vector<bool>(notes.size()), {}};
  replay.prepare(edges);
  auto next = replay.deadlines.begin();
  auto end = replay.deadlines.end();
  while (!replay.score.result.stopped && (next != end || !edges.empty())) {
    if (edges.empty() ||
        (next != end && std::get<0>(*next) < edges.front().time))
      replay.expire(*next++);
    else {
      replay.input(edges.front());
      edges = edges.subspan(1);
    }
  }
  replay.score.result.lamp = replay.score.lamp();
  return std::move(replay.score.result);
}
} // namespace scoring
