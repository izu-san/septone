#include "play.hpp"
#include "lane_random.hpp"
#include <algorithm>
#include <cmath>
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
  if (it == rates.begin())
    return !rates.empty() && rates.front().time == 0
               ? bars * rates.front().multiplier
               : bars;
  auto &r = *std::prev(it);
  return r.position + (bars - r.bars) * r.multiplier;
}
Timeline::Timeline(const bms::Chart &chart, int assist)
    : rules(chart.rules), images(chart.images) {
  if (!rules.supported())
    throw UnsupportedRules(
        "Unsupported " + rules.label() +
        ". Requires rank 25-125% and TOTAL above 0 up to 1000000.");
  auto add = [&](int64_t us, double bpm) {
    if (!std::isfinite(bpm) || bpm < 0 || (scroll.empty() && bpm == 0) ||
        (!scroll.empty() && us < scroll.back().time))
      throw UnsupportedRules("Invalid scroll timing");
    double bars = scroll.empty() ? 0 : musicalDistance(us);
    if (scroll.empty())
      base.fill(bpm);
    if (bpm > 0) {
      base[2] = std::max(base[2], bpm);
      base[4] = std::min(base[4], bpm);
    }
    scroll.push_back({us, bpm, bars, bpm > 0 ? bpm : scroll.back().running});
  };
  for (auto e : chart.tempo)
    add(e.time, e.bpm);
  if (chart.pulses) {
    auto &p = *chart.pulses;
    double bpm = p.initialBpm;
    add(0, bpm);
    for (auto &[pulse, point] : p.points) {
      if (point.bpm)
        add(point.timeUs, bpm = *point.bpm);
      if (point.stop) {
        add(point.timeUs, 0);
        auto resume = point.timeUs + std::llround(60000000.L * *point.stop /
                                                  (bpm * p.resolution));
        auto next = p.points.upper_bound(pulse);
        if (next != p.points.end())
          resume = std::min<long long>(resume, next->second.timeUs);
        add(resume, bpm);
      }
    }
    images = p.images;
    for (auto v : p.visuals)
      tracks[int(v.kind)].push_back({p.points.at(v.pulse).timeUs, v.id});
    auto time = [&](bms::Position pos) {
      uint64_t width = 4ULL * p.resolution;
      return p.points
          .at(pos.measure * width + pos.numerator * width / pos.denominator)
          .timeUs;
    };
    for (auto &n : chart.notes)
      notes.push_back({n.lane, time(n.start),
                       n.end ? std::optional(time(*n.end)) : std::nullopt,
                       n.type});
  } else {
    if (images.contains(0))
      tracks[2].push_back({0, 0});
    for (auto [us, track, id] : chart.visuals)
      tracks[track].push_back({us, id});
    for (size_t i = 0; i < chart.notes.size(); ++i)
      notes.push_back({chart.notes[i].lane, chart.times.at(i).first,
                       chart.times.at(i).second, chart.notes[i].type});
  }
  hasHolds =
      std::ranges::any_of(notes, [](auto &n) { return n.end.has_value(); });
  if (scroll.empty())
    throw UnsupportedRules("Missing chart tempo");
  double initial = segment(0).running;
  for (size_t i = 0; i < scroll.size(); ++i) {
    if (i + 1 < scroll.size() && scroll[i].time == scroll[i + 1].time)
      continue;
    if (scroll[i].bpm != initial)
      variableSpeed = true;
  }
  for (auto [time, rate] : chart.rates) {
    if (!rates.empty() && rates.back().time == time)
      rates.back().multiplier = rate;
    else
      rates.push_back({time, rate, musicalDistance(time), distance(time)});
  }
  double startRate =
      !rates.empty() && rates.front().time == 0 ? rates.front().multiplier : 1.;
  for (auto &r : rates)
    if (r.multiplier != startRate)
      variableSpeed = true;
  for (auto &e : chart.events) {
    if (e.damage) {
      hasMines = true;
      if (assist & 64)
        continue;
      mines.push_back(e);
      finish = std::max(finish, e.time);
    }
    assignments.at(e.lane)[e.time] = e.damage ? Sound::Mine : Sound::Hidden;
  }
  for (auto &n : notes)
    assignments.at(n.lane)[n.start] = Sound::Head;
  if (assist & 8)
    for (auto &n : notes) {
      n.end.reset();
      n.type = bms::Hold::LN;
    }
  for (const auto &n : notes)
    judgments += 1 + (n.type != bms::Hold::LN);
  if ((assist & 2) && !scroll.empty()) {
    double bpm = segment(0).running;
    scroll = {{0, bpm, 0, bpm}};
    base.fill(bpm);
    rates = {{0, startRate, 0, 0}};
  }
  for (auto &n : notes)
    finish = std::max({finish, n.start, n.end.value_or(0)});
  std::map<double, int> counts;
  for (auto &n : notes)
    ++counts[segment(n.start).running];
  if (!counts.empty())
    base[3] = std::ranges::max_element(counts, {}, [](auto &e) {
                return e.second;
              })->first;
  finish += 5000000;
}
bool Timeline::assisted(int mode, int flags) const {
  // SPIRAL through S-RANDOM+ always set an assist level. CONSTANT and
  // LEGACY only affect score eligibility if they modify the chart.
  return ((flags & 64) && hasMines) || mode >= 5 || (flags & 1) ||
         ((flags & 2) && variableSpeed) || ((flags & 8) && hasHolds);
}
Frame Timeline::at(int64_t now, std::optional<int64_t> miss) const {
  Frame result{};
  for (int i = 0; i < 3; ++i) {
    auto &track = tracks[i];
    auto end = std::ranges::upper_bound(track, now, {}, &Cue::time);
    if (end == track.begin())
      continue;
    auto cue = *std::prev(end);
    if (i == 2) {
      if (!miss || now < *miss || now - *miss >= 500000)
        continue;
      cue.time = std::max(cue.time, *miss);
    }
    result[i] = cue;
  }
  return result;
}
RetrySeeds retrySeeds(uint32_t placement, bool reroll, bool assisted,
                      bool branches, std::mt19937 &rng) {
  if (reroll || assisted)
    placement = rng();
  RetrySeeds next{placement, std::nullopt, reroll || assisted || branches};
  if (branches)
    next.branch = rng();
  return next;
}
bms::Mapping arrange(bms::Chart &chart, int mode, uint32_t seed) {
  if (mode < 0 || mode > 9)
    throw UnsupportedRules("Invalid layout");
  if (mode <= 2)
    return bms::layout(bms::Mode(mode), seed);
  bms::LaneRandom random(seed);
  auto mapping = bms::layout(bms::Mode::Normal, 0);
  if (mode == 3) {
    int step = random.pick(2) ? 1 : 6;
    int from = random.pick(6) + (step == 1);
    for (int i = 0; i < 7; ++i)
      mapping[(from + i * step) % 7] = i;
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

    for (auto &n : chart.notes)
      n.lane = mapping.at(n.lane);
    for (auto &e : chart.events)
      e.lane = mapping.at(e.lane);
    chart.validateEvents();
    return bms::layout(bms::Mode::Normal, 0);
  }
  if (!chart.events.empty())
    throw UnsupportedRules(
        "Dynamic placement with mines or hidden keysounds is unsupported");
  Timeline t(chart);
  int count = mode >= 7 ? 8 : 7;
  int step = mode == 5 ? random.pick(6) + 1 : 0, head = 0;
  std::array<int64_t, 8> last;
  last.fill(-10000000);
  int64_t previous = -1;
  for (size_t i = 0; i < t.notes.size(); ++i) {
    auto &n = t.notes[i];
    if (n.start != previous) {
      if (*std::max_element(last.begin(), last.begin() + count) < n.start)
        head = (head + step) % 7;
      previous = n.start;
    }
    if (n.lane >= count)
      continue;
    int dest = -1;
    if (mode == 5)
      dest = (n.lane + head) % 7;
    else if (mode == 7 && n.start / 1000 - last[7] / 1000 > 125)
      dest = 7;
    else {
      int threshold = mode == 6 ? 125 : 40;
      std::array<int, 8> choices{};
      int size = 0;
      int64_t best = -1;
      for (int lane = 0; lane < count; ++lane) {
        if (last[lane] >= n.start)
          continue;
        auto delay = std::min<int64_t>(threshold + 1,
                                       n.start / 1000 - last[lane] / 1000);
        if (delay > best) {
          best = delay;
          size = 0;
        }
        if (delay == best)
          choices[size++] = lane;
      }
      dest = choices[random.pick(size)];
    }
    if (last[dest] >= n.start)
      throw UnsupportedRules("Overlapping placement");
    last[dest] = n.end.value_or(n.start);
    chart.notes[i].lane = dest;
  }
  return mapping;
}
} // namespace play
