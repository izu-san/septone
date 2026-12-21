#include "audio.hpp"
#include <gtest/gtest.h>
#include <thread>
using namespace audio;
TEST(Audio, TextTiming) {
  auto c = bms::parse("#BPM 120\n#BPM01 60\n#STOP01 "
                      "48\n#00002:0.5\n#00008:0001\n#00009:0001\n#00001:0002\n#"
                      "00159:0102\n#00103:78",
                      0, true);
  ASSERT_EQ(c.timed.size(), 3);
  EXPECT_EQ(c.timed[0].timeUs, 500000);
  EXPECT_EQ(c.timed[1].timeUs, 2500000);
  EXPECT_EQ(c.timed[2].timeUs, 3500000);
  EXPECT_TRUE(c.timed[2].release);
  for (auto s : {"#00008:01", "#00009:01", "#00002:0", "#BPM nan", "#STOP01 -1",
                 "#00003:ffx"})
    EXPECT_THROW(bms::parse(std::string("#BPM 120\n#00019:01\n") + s, 0, true),
                 std::runtime_error);
  EXPECT_THROW(prepare(c, "."), std::runtime_error);
}
TEST(Audio, Clock) {
  EXPECT_EQ(origin(1000000, 441, 1, 44100, 480, 960), 1000000);
  EXPECT_EQ(bindings("abcdefgh")[7], 7);
  EXPECT_THROW(bindings("abcdefgr"), std::invalid_argument);
  EXPECT_THROW(bindings("aaaaaaaa"), std::invalid_argument);
}
TEST(Audio, Playback) {
  Song s;
  float samples[] = {.25, .25, .5, .5};
  s.bgm.push_back({1, {samples, 4}});
  s.keys[0][100] = {{samples, 2}};
  s.keys[0][300] = {{samples + 2, 2}};
  s.keys[8][300] = {{samples + 2, 2}};
  Engine e(s);
  float out[6];
  EXPECT_FALSE(e.edge(0, false, 1000, 0));
  e.mix(out, 1000);
  EXPECT_EQ(out[0], 0);
  EXPECT_EQ(out[2], .25);
  EXPECT_EQ(out[4], .5);
  EXPECT_EQ(e.edge(0, false, 1150, 50), 200);
  EXPECT_EQ(e.edge(0, true, 1100, 50), 200);
  e.mix(out, 1000);
  EXPECT_EQ(out[0], 0);
  EXPECT_EQ(out[4], 0);
  float next[10];
  e.mix(next, 1000);
  EXPECT_EQ(next[8], .75);
  for (int i = 0; i < 257; i++)
    e.edge(0, false, 2000, 0);
  EXPECT_TRUE(e.lost);
  e.retry();
  EXPECT_FALSE(e.edge(0, false, 2000, 0));
  e.mix(out, 3000);
  EXPECT_EQ(out[0], 0);
  EXPECT_EQ(out[2], .25);
  EXPECT_FALSE(e.lost);
  EXPECT_EQ(e.edge(0, true, 2900, 0), -100);
}

TEST(Audio, OverloadAndConcurrentRetry) {
  Song song;
  float sample[]{.001f, .001f};
  for (int i = 0; i < 1000; ++i)
    song.bgm.emplace_back(0, sample);
  song.keys[0][0] = {sample};
  Engine engine(song);
  float out[2];
  engine.mix(out, 0);
  EXPECT_TRUE(engine.overloaded);
  EXPECT_NEAR(out[0], .128, .00001);
  engine.mix(out, 21);
  EXPECT_NEAR(out[0], .128, .00001);
  std::jthread callback([&](std::stop_token stop) {
    float buffer[64];
    while (!stop.stop_requested())
      engine.mix(buffer, 10000);
  });
  for (int i = 0; i < 100; i++) {
    engine.retry();
    while (!engine.active())
      std::this_thread::yield();
    for (int j = 0; j < 300; j++)
      engine.edge(0, false, 10000 + j, 0);
  }
}
