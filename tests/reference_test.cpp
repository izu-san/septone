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

TEST(Reference, ChargeEndpoints) {
  using scoring::Lamp;
  for (std::string name : {"charge", "cn"})
    for (std::string ext : {".bms", ".bmson"}) {
      SCOPED_TRACE(name + ext);
      auto chart = bms::load(directory / (name + ext), 0, true);
      play::Timeline t(chart);
      ASSERT_EQ(t.notes.size(), 3u);
      ASSERT_EQ(t.judgments, 5u);
      auto actual = std::format("{} {:.1f}\n", t.judgments, t.rules.total);
      for (size_t i : {0, 1}) {
        auto &n = t.notes[i];
        ASSERT_TRUE(n.end);
        EXPECT_EQ(chart.notes[i].release, 2);
        for (auto time : {n.start, *n.end})
          actual += std::format("{} {} {}\n", n.lane, time, int(n.type));
      }
      audio::Song song;
      auto mapping = bms::layout(bms::Mode::Normal, 0);
      for (int release : {1500000, 750001, 1670000})
        for (int reverse : {3400000, 3680000, 3800000}) {
          play::Attempt a(t, song, mapping, {.gauge = 2});
          std::array<float, 2> out{};
          a.engine.mix(out, 0);
          a.input(0, true, 500000);
          a.input(0, false, release);
          if (release == 750001)
            a.input(0, true, 1200002);
          a.button(settings::Scratch, true, 2500000);
          a.button(settings::SecondScratch, true, reverse);
          a.input(6, true, 4000000);
          a.tick(t.finish + 30000);
          auto &r = a.result();
          ASSERT_EQ(r.trace.size(), 5u);
          actual += std::format("{} {}", release, reverse);
          int bp = 0;
          for (auto &e : r.trace) {
            bp += e.grade >= scoring::Grade::Bad;
            actual += std::format(" {}/{}/{}/{}/{}", int(e.grade), e.combo,
                                  e.ex, bp, std::lround(e.levels[2] * 100));
          }
          actual += "\n";
          auto record =
              history::finish("charge", 0, 0, mapping, false, r, t.rules);
          EXPECT_EQ(record.bp, bp);
          EXPECT_EQ(r.lamp, r.trace.back().levels[2] < 80 ? Lamp::Failed
                            : bp                          ? Lamp::Normal
                            : r.trace.back().ex == 10     ? Lamp::Max
                                                          : Lamp::FullCombo);
        }
      std::ifstream expected(directory / (name + ".txt"));
      ASSERT_TRUE(expected);
      EXPECT_EQ(actual,
                std::string(std::istreambuf_iterator<char>(expected), {}));
    }
}

TEST(Reference, ChargeSoundAndRetry) {
  for (std::string name : {"charge", "cn"})
    for (std::string ext : {".bms", ".bmson"}) {
      auto chart = bms::load(directory / (name + ext), 0, true);
      play::Timeline t(chart);
      audio::Song song;
      std::vector<float> head(120000, .125f), tail(2, .5f);
      song.keys[0][500000] = {head, head};
      song.keys[8][1500000] = {tail};
      for (int retry = 0; retry < 2; retry++) {
        play::Attempt a(t, song, bms::layout(bms::Mode::Normal, 0),
                        {.gauge = 2});
        std::vector<float> out(96000);
        a.engine.mix(std::span(out).first(48000), 0);
        ASSERT_TRUE(std::ranges::all_of(out, [](float v) { return v == 0; }));
        EXPECT_TRUE(a.result().trace.empty());
        a.input(0, true, 500000);
        a.input(0, false, 750000);
        a.tick(1000000);
        EXPECT_FALSE(a.view.gaining[0]);
        EXPECT_EQ(a.view.passing[0].has_value(), name == "charge");
        if (name == "charge")
          a.input(0, true, 1200000);
        a.engine.mix(out, 500000);
        EXPECT_EQ(out[0], .25f);
        EXPECT_EQ(out[24000], .5f);
        EXPECT_EQ(out[24002], 0);
        EXPECT_EQ(out[67200], name == "charge" ? .25f : 0);
      }
    }
}

TEST(Reference, LocalChargeFrames) {
  auto root = std::getenv("SEPTONE_PLAY_ROOT");
  if (!root)
    GTEST_SKIP();
  for (std::string name : {"charge", "cn"}) {
    std::vector<std::vector<uint32_t>> baseline;
    for (std::string ext : {".bms", ".bmson"}) {
      auto chart = bms::load(directory / (name + ext), 0, true);
      play::Timeline t(chart);
      auto mapping = bms::layout(bms::Mode::Normal, 0);
      play::Stage stage;
      auto &s = stage.state;
      s.screen = play::Screen::Game;
      s.skin.ready = 3501000;
      s.skin.play = 4702000;
      s.skin.us = 6002000;
      s.now = 800000;
      s.heldNotes[0] = 0;
      s.passing[0] = 0;
      std::stop_source stop;
      int frame = 0;
      stage.draw(stop.get_token(), 0, root, directory, t, mapping, 0,
                 [&](auto pixels, const Selection &skin) {
                   EXPECT_TRUE(std::ranges::any_of(skin.items(), [](auto &e) {
                     return e.id == "@lane:hcnbody1";
                   }));
                   if (ext == ".bms")
                     baseline.emplace_back(pixels.begin(), pixels.end());
                   else
                     EXPECT_TRUE(
                         std::ranges::equal(pixels, baseline.at(frame)));
                   s.heldNotes[0].reset();
                   s.gaining[0] = frame == 1;
                   if (++frame == 3)
                     stop.request_stop();
                 },
                 {2560, 1440});
      ASSERT_FALSE(stage.failed);
      ASSERT_EQ(frame, 3);
      EXPECT_NE(baseline[0], baseline[1]);
      if (name == "charge")
        EXPECT_NE(baseline[1], baseline[2]);
    }
  }
}

TEST(Reference, ScratchPressureAndFocus) {
  auto chart = bms::load(directory / "charge.bms", 0, true);
  play::Timeline t(chart);
  audio::Song song;
  for (auto owner : {int(settings::Scratch), settings::SecondScratch}) {
    auto other = owner == settings::Scratch ? settings::SecondScratch
                                            : settings::Scratch;
    std::array<float, 2> out{};
    play::Attempt a(t, song, bms::layout(bms::Mode::Normal, 0));
    a.engine.mix(out, 0);
    a.button(other, true, 1900000);
    a.button(owner, true, 2500000);
    a.button(owner, false, 2600000);
    a.tick(2900000);
    EXPECT_EQ(a.result().trace.back().grade, scoring::Grade::Miss);
    EXPECT_TRUE(a.view.gaining[7]);
    EXPECT_TRUE(a.view.held & 128);
    play::Attempt focus(t, song, bms::layout(bms::Mode::Normal, 0));
    focus.engine.mix(out, 0);
    focus.button(owner, true, 2500000);
    focus.blur(3400000);
    focus.button(owner, true, 3420000);
    EXPECT_NO_THROW(focus.button(owner, false, 3430000));
    focus.button(other, true, 3500000);
    EXPECT_EQ(focus.result().trace.back().grade, scoring::Grade::PG);
  }
}

TEST(Reference, ScratchAfterOwnerRelease) {
  for (int mode : {2, 3})
    for (int release : {1200000, 1950000, 2400000})
      for (int owner : {int(settings::Scratch), settings::SecondScratch}) {
        int other = owner == settings::Scratch ? settings::SecondScratch
                                               : settings::Scratch;
        auto chart = bms::parse(
            std::format("#BPM 120\n#RANK 3\n#LNMODE "
                        "{}\n#00056:0001\n#00156:01\n#00116:0001\n#00219:01\n",
                        mode),
            0, true);
        play::Timeline t(chart);
        audio::Song song;
        play::Attempt a(t, song, bms::layout(bms::Mode::Normal, 0));
        std::array<float, 2> out{};
        a.engine.mix(out, 0);
        a.button(other, true, 300000);
        a.button(owner, true, 1000000);
        a.button(owner, false, release);
        a.button(owner, true, 3000000);
        a.tick(3300000);
        ASSERT_EQ(a.result().trace.size(), 3u);
        EXPECT_EQ(a.result().trace.back().grade, scoring::Grade::PG);
      }
}

TEST(Reference, RecoveryBeforeStart) {
  auto chart = bms::load(directory / "charge.bms", 0, true);
  play::Timeline t(chart);
  audio::Song song;
  std::vector<float> pcm(96000, .25f);
  pcm[0] = .75f;
  song.keys[0][500000] = {pcm};
  play::Attempt a(t, song, bms::layout(bms::Mode::Normal, 0));
  std::vector<float> out(96000);
  a.engine.mix({}, 0);
  a.input(0, true, 360000);
  a.input(0, false, 400000);
  a.input(0, true, 450000);
  a.tick(700000);
  a.engine.mix(out, 0);
  EXPECT_EQ(out[34560], .75f);
  EXPECT_EQ(out[38400], 0);
  EXPECT_EQ(out[43200], .25f);
  EXPECT_EQ(out[57600], .25f);
}

TEST(Reference, RepeatedScratchWithOtherDirectionHeld) {
  for (int mode : {0, 2, 3}) {
    auto chart = bms::parse(
        std::format("#BPM 120\n#RANK 3\n#LNMODE {}\n{}#00116:0001\n#00219:01\n",
                    mode, mode ? "#00056:0001\n#00156:01\n" : "#00016:0001\n"),
        0, true);
    play::Timeline t(chart);
    audio::Song song;
    play::Attempt a(t, song, bms::layout(bms::Mode::Normal, 0));
    std::array<float, 2> out{};
    a.engine.mix(out, 0);
    if (!mode)
      a.button(settings::SecondScratch, true, 300000);
    a.button(settings::Scratch, true, 1000000);
    if (mode)
      a.button(settings::SecondScratch, true, 2000000);
    int key = mode ? settings::SecondScratch : settings::Scratch;
    a.button(key, false, 2400000);
    a.button(key, true, 3000000);
    a.tick(3100000);
    ASSERT_EQ(a.result().trace.size(), t.judgments - 1);
    EXPECT_EQ(a.result().trace.back().grade, scoring::Grade::PG);
  }
}

TEST(Reference, MaximumGaugeOnSustain) {
  auto chart = bms::load(directory / "charge.bms", 0, true);
  chart.rules.total = 250;
  play::Timeline t(chart);
  audio::Song song;
  play::Attempt a(t, song, bms::layout(bms::Mode::Normal, 0));
  a.engine.mix({}, 0);
  a.input(0, true, 500000);
  a.tick(750000);
  EXPECT_FALSE(a.view.skin.maximum);
  a.tick(950000);
  EXPECT_TRUE(a.view.skin.maximum);
  EXPECT_EQ(a.result().trace.size(), 1u);
}

TEST(Reference, ScratchHandoffAcrossSources) {
  for (int mode : {1, 2, 3})
    for (int release : {1200000, 1950000, 2400000}) {
      auto chart = bms::parse(
          std::format("#BPM 120\n#RANK 3\n#LNMODE "
                      "{}\n#00056:0001\n#00156:01\n#00116:0001\n#00219:01\n",
                      mode),
          0, true);
      play::Timeline t(chart);
      audio::Song song;
      play::Attempt a(t, song, bms::layout(bms::Mode::Normal, 0));
      a.engine.mix({}, 0);
      a.key(SDL_SCANCODE_A, true, 300000);
      a.button(settings::SecondScratch, true, 1000000);
      a.button(settings::SecondScratch, false, release);
      a.button(settings::Scratch, true, 3000000);
      a.tick(3100000);
      EXPECT_EQ(a.result().trace.size(), t.judgments - 1);
      EXPECT_EQ(a.result().trace.back().time, 3000000);
      EXPECT_EQ(a.result().trace.back().grade, scoring::Grade::PG);
    }
}

TEST(Reference, ScratchReleasesAfterSurvivalStop) {
  auto chart =
      bms::parse("#BPM 120\n#RANK 3\n#00056:0101\n#00019:00010000\n", 0, true);
  play::Timeline t(chart);
  audio::Song song;
  play::Attempt a(t, song, bms::layout(bms::Mode::Normal, 0), {.gauge = 5});
  a.engine.mix({}, 0);
  a.button(settings::Scratch, true, 0);
  a.button(settings::SecondScratch, true, 100000);
  a.input(6, true, 300000);
  ASSERT_TRUE(a.result().stopped);
  a.button(settings::Scratch, false, 400000);
  EXPECT_NO_THROW(a.button(settings::SecondScratch, false, 450000));
  EXPECT_EQ(a.result().trace.size(), 1u);
}
