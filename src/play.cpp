#include "play.hpp"
#include <algorithm>
namespace play {
Timeline::Timeline(const bms::Chart &chart)
    : rules(chart.rules), images(chart.images) {
  if (!rules.supported())
    throw UnsupportedRules(
        "Unsupported " + rules.label() +
        ". Requires rank 25-125% and TOTAL above 0 up to 1000000.");
  auto &events = chart.pulses ? chart.pulses->sounds : chart.timed;
  for (auto &e : events)
    finish = std::max(finish, e.timeUs);
  if (chart.pulses) {
    auto &p = *chart.pulses;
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
                       n.end ? std::optional(time(*n.end)) : std::nullopt});
  } else {
    if (images.contains(0))
      tracks[2].push_back({0, 0});
    for (auto [us, track, id] : chart.visuals)
      tracks[track].push_back({us, id});
    for (size_t i = 0; i < chart.notes.size(); ++i)
      notes.push_back({chart.notes[i].lane, chart.times.at(i).first,
                       chart.times.at(i).second});
  }
  for (auto &n : notes)
    finish = std::max({finish, n.start + 300000, n.end.value_or(0)});
  finish += 1000000;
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
bms::Mapping reroll(bms::Mapping previous, std::mt19937 &rng) {
  for (;;) {
    auto next = bms::layout(bms::Mode::Random, rng());
    if (next != previous)
      return next;
  }
}
} // namespace play
