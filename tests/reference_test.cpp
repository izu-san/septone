#include "stage.hpp"
#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <gtest/gtest.h>

namespace {
const std::filesystem::path directory(REFERENCE_DIR);

TEST(Reference, SevenKeyTaps) {
  std::ifstream expected(directory / "expected.txt");
  ASSERT_TRUE(expected);
  const std::string reference(std::istreambuf_iterator<char>(expected), {});
  ASSERT_EQ(std::ranges::count(reference, '\n'), 9);
  std::ifstream input(directory / "presses.txt");
  ASSERT_TRUE(input);
  std::vector<scoring::Edge> presses;
  for (int lane = 0; lane < 8; ++lane) {
    scoring::Edge edge{};
    ASSERT_TRUE(input >> edge.lane >> edge.time);
    presses.push_back(edge);
  }
  input >> std::ws;
  ASSERT_TRUE(input.eof());
  for (auto file : {"taps.bms", "taps.bmson"}) {
    SCOPED_TRACE(file);
    auto chart = bms::load(directory / file, 0, true);
    auto mapping = play::arrange(chart, 2, 42);
    play::Timeline timeline(chart);
    ASSERT_EQ(timeline.notes.size(), presses.size());
    audio::Song silence;
    play::Attempt attempt(timeline, silence, mapping, {.mode = 2, .gauge = 2});
    std::array<float, 2> output{};
    attempt.engine.mix(output, 0);
    for (const auto &press : presses)
      attempt.input(press.lane, press.down, press.time);
    attempt.tick(timeline.finish + 30000);
    const auto &result = attempt.result();
    ASSERT_EQ(result.trace.size(), presses.size());
    EXPECT_DOUBLE_EQ(timeline.rules.total, 104.0);
    auto actual =
        std::format("{} {:.1f} {}\n", timeline.rules.rank, timeline.rules.total,
                    timeline.assisted(2, 0) ? "ASSIST" : "NONE");
    for (const auto &event : result.trace) {
      EXPECT_EQ(event.active, scoring::Gauge::Normal);
      actual += std::format(
          "{} {} {} {} {} {} {}\n",
          mapping.at(timeline.notes.at(event.note).lane), event.time,
          event.offset, static_cast<int>(event.grade), event.combo, event.ex,
          std::lround(event.levels.at(static_cast<int>(event.active)) * 100));
    }
    EXPECT_EQ(actual, reference);
  }
}
} // namespace
