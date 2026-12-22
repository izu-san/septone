#include "play.hpp"
#include "resolver.hpp"
#include "selection.hpp"
#include <algorithm>
#include <cmath>
#include <iconv.h>

namespace {
std::string label(const std::string &raw) {
  if (raw.size() > 4096 || raw.empty())
    return {};
  for (auto charset : {"UTF-8", "CP932"}) {
    std::string buffer(raw.size() * 4, '\0');
    auto decoder = iconv_open("UTF-8", charset);
    if (decoder == (iconv_t)-1)
      continue;
    auto src = const_cast<char *>(raw.data()), dst = buffer.data();
    auto size = raw.size(), room = buffer.size();
    auto converted = iconv(decoder, &src, &size, &dst, &room);
    iconv_close(decoder);
    if (converted != size_t(-1)) {
      buffer.resize(buffer.size() - room);
      return buffer;
    }
  }
  return {};
}
int namedDifficulty(const std::string &raw) {
  auto name = assets::fold(raw);
  constexpr std::string_view labels[] = {"beginner", "normal", "hyper",
                                         "another",  "insane", "leggendaria"};
  for (int i = 0; i < 6; ++i)
    if (name.contains(labels[i]))
      return std::min(5, i + 1);
  return 0;
}
} // namespace
SongDetails::SongDetails(const bms::Chart &chart, bool graphs) {
  play::Timeline timeline(chart);
  level = chart.level;
  rank = std::clamp((chart.rules.rank - 10) / 25, 0, 4);
  artist = label(chart.artist);
  subartist = label(chart.subartist);
  genre = label(chart.genre);
  total = static_cast<int>(chart.rules.total);
  notes = static_cast<int>(timeline.notes.size());
  difficulty = chart.difficulty;
  if (!difficulty)
    difficulty = namedDifficulty(chart.subtitle);
  if (!difficulty)
    difficulty = namedDifficulty(chart.title);
  if (!difficulty) {
    constexpr int thresholds[] = {250, 600, 1000, 2000};
    difficulty = 1 + std::ranges::count_if(thresholds,
                                           [&](int n) { return notes >= n; });
  }
  auto bpm = [](double value) {
    return static_cast<int>(std::min(value, 1e9));
  };
  minimum = bpm(timeline.base[4]);
  maximum = bpm(timeline.base[2]);
  mainBpm = bpm(timeline.base[3]);
  std::map<int, int> buckets;
  for (const auto &note : timeline.notes) {
    ++types[(note.lane == 7 ? 2 : 0) + note.end.has_value()];
    seconds = std::max(
        seconds, static_cast<int>(note.end.value_or(note.start) / 1000000));
    peak = std::max(peak, ++buckets[static_cast<int>(note.start / 1000000)]);
  }
  int threshold = notes / (seconds + 2) / 4;
  int included = 0, heads = 0;
  for (const auto &[second, count] : buckets) {
    if (count >= threshold) {
      included++;
      heads += count;
    }
  }
  average = threshold ? heads / std::max(1, included) : notes / (seconds + 2);
  int window = std::min(5, seconds + 1);
  int tail = 0;
  for (int i = 0; i < window; i++)
    tail += buckets[seconds - i];
  ending = tail / window;
  // One column per song second, including a trailing empty column.
  if (!graphs || seconds < 0 || seconds > 3600)
    return;
  // PlayerResource delays the first note to at least one second when
  // loading the model for the graph. The indexed song length is unchanged.
  int64_t margin = 0;
  if (!timeline.notes.empty())
    margin = std::max<int64_t>(
        0, 1000000 - std::ranges::min_element(timeline.notes, {},
                                              &scoring::Note::start)
                         ->start);
  int columns = seconds + 2;
  for (const auto &note : timeline.notes)
    columns = std::max(
        columns, int((note.end.value_or(note.start) + margin) / 1000000) + 2);
  std::vector<std::array<int, 4>> counts(columns);
  for (const auto &note : timeline.notes) {
    auto second = (note.start + margin) / 1000000;
    if (second >= 0 && second < columns)
      ++counts[second][(note.lane == 7 ? 0 : 2) + !note.end];
  }
  int rows = peak <= 20 ? 20 : std::min(100, 10 * (peak / 10 + 1));
  auto graph = std::make_shared<skin::Sheet>(0u);
  graph->width = std::min(4096, columns * 5);
  graph->height = rows * 5;
  graph->pixels.resize(graph->width * graph->height);
  constexpr uint32_t colors[] = {0xff44ff44, 0xffff4444, 0xff4444ff,
                                 0xffcccccc};
  for (int x = 0; x < graph->width; x++) {
    int sourceX = x * columns * 5 / graph->width;
    auto column = counts[sourceX / 5];
    int category = 0;
    for (int y = 0; y < graph->height; y++) {
      if (y % 5 == 0) {
        while (category < 4 && !column[category])
          ++category;
        if (category < 4)
          --column[category];
      }
      unsigned shade = static_cast<unsigned>(17.85 * (y / 50));
      uint32_t color =
          y < 50 ? 0xcc000000 : 0xff000000 | (shade << 16) | (shade << 8);
      if (sourceX % 50 == 0)
        color = sourceX % 300 == 0 ? 0xff3f3f3f : 0xff1f1f1f;
      if (category < 4 && sourceX % 5 != 4 && y % 5 != 4)
        color = colors[category];
      graph->pixels[(graph->height - 1 - y) * graph->width + x] = color;
    }
  }
  distribution = std::move(graph);

  // Sample the scroll timeline on a logarithmic scale, +/- three octaves.
  auto line = std::make_shared<skin::Sheet>(0u);
  line->width = std::min(4096, columns * 100);
  line->height = 120;
  line->pixels.resize(line->width * line->height);
  int previous = -1;
  for (int x = 0; x < line->width; x++) {
    double value =
        timeline.segment(int64_t(x) * (seconds + 1) * 1000000 / line->width)
            .bpm;
    double octaves =
        value > 0 ? std::clamp(std::log2(value / timeline.base[3]), -3., 3.)
                  : -3.;
    int y = 118 - static_cast<int>((octaves + 3) * 118 / 6);
    uint32_t color = value == 0                  ? 0xffff00ff
                     : value == timeline.base[3] ? 0xff00ff00
                     : value == timeline.base[4] ? 0xff0000ff
                     : value == timeline.base[2] ? 0xffff0000
                                                 : 0xffffff00;
    if (previous >= 0)
      for (int j = std::min(y, previous); j < std::max(y, previous); j++)
        line->pixels[j * line->width + x] = 0xff7f7f7f;
    for (int j = y; j < y + 2; j++)
      line->pixels[j * line->width + x] = color;
    previous = y;
  }
  tempo = std::move(line);
}
