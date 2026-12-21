#include "play.hpp"
#include <gtest/gtest.h>

TEST(Play, Timeline) {
  auto chart = bms::parse("#BPM 120\n#BMP00 poor.png\n#BMP01 "
                          "film.mp4\n#00004:0101\n#00007:0001\n#00058:0101\n",
                          0, true);
  play::Timeline t(chart);
  EXPECT_EQ(t.notes.at(0).end, 1000000);
  EXPECT_EQ(t.images.at(1), "film.mp4");
  EXPECT_FALSE(t.at(-1, {})[0]);
  EXPECT_EQ(t.at(999999, {})[0]->time, 0);
  EXPECT_EQ(t.at(1000000, {})[0]->time, 1000000);
  EXPECT_EQ(t.at(1000000, {})[1]->id, 1);
  EXPECT_EQ(t.at(1000000, 999999)[2]->id, 0);
  EXPECT_FALSE(t.at(1500000, 1000000)[2]);
  EXPECT_EQ(t.finish, 2000000);
}
TEST(Play, Pulses) {
  play::Timeline t(bms::load(BMSON_FIXTURE, 0, true));
  EXPECT_EQ(t.notes.at(1).end, 2000000);
  EXPECT_EQ(t.at(2000000, {})[1]->time, 2000000);
}
TEST(Play, Live) {
  std::vector<scoring::Note> notes{{0, 0}, {1, 1000000}, {2, 2000000, 2500000}};
  std::vector<scoring::Edge> edges{
      {0, 280000}, {2, 2000000}, {2, 2500000, false}};
  scoring::Live live(notes, {300});
  live.advance(270000);
  EXPECT_TRUE(live.result().trace.empty());
  live.input(edges[0]);
  live.advance(1280001);
  EXPECT_EQ(live.result().trace.size(), 2);
  live.input(edges[1]);
  live.input(edges[2]);
  live.advance(3000000);
  EXPECT_EQ(live.result().trace, scoring::evaluate(notes, edges, {300}).trace);
}
TEST(Play, Layout) {
  std::mt19937 a(12), b(12);
  auto m = bms::layout(bms::Mode::Normal, 0);
  for (int i = 0; i < 1000; i++) {
    auto next = play::reroll(m, a);
    EXPECT_EQ(next, play::reroll(m, b));
    EXPECT_NE(next, m);
    EXPECT_EQ(next[7], 7);
    m = next;
  }
}
#include "audio.hpp"
TEST(Play, Controls) {
  auto keys = audio::bindings("zsxdcfva");
  EXPECT_EQ(keys['v' - 'a'], 6);
  EXPECT_EQ(keys['b' - 'a'], -1);
}
TEST(Play, InvalidVisualChannels) {
  auto chart = bms::parse(
      "#BPM 120\n#00004:0\n#00106:??\n#00007:01\n#00019:01\n", 0, true);
  EXPECT_EQ(chart.timed.size(), 1);
  EXPECT_EQ(chart.visuals.size(), 1);
}
TEST(Play, UnsortedVisuals) {
  auto chart = bms::parseBmson(
      R"({"version":"1.0.0","info":{"mode_hint":"beat-7k","init_bpm":120,"resolution":240},"sound_channels":[{"name":"n.wav","notes":[{"x":1,"y":0}]}],"bga":{"bga_header":[{"id":1,"name":"a.png"},{"id":2,"name":"b.png"}],"bga_events":[{"y":240,"id":2},{"y":0,"id":1}]}})");
  play::Timeline t(chart);
  EXPECT_EQ(t.at(0, {})[0]->id, 1);
  EXPECT_EQ(t.at(500000, {})[0]->id, 2);
}
