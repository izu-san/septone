#include "chart.hpp"
#include <gtest/gtest.h>

using namespace bms;

TEST(Bmson, ReferenceTrace) {
    const auto chart = load(BMSON_FIXTURE, 1);
    ASSERT_TRUE(chart.pulses);
    const auto &p = *chart.pulses;
    EXPECT_EQ(p.resolution, 240u);
    EXPECT_EQ(p.initialBpm, 120);
    EXPECT_EQ(p.lines, (std::vector<uint32_t>{0, 720}));
    EXPECT_EQ(p.points.at(240).bpm, 60);
    EXPECT_EQ(p.points.at(240).stop, 120u);
    EXPECT_EQ(p.images.at(1), "frame.png");
    EXPECT_EQ(p.visuals, (std::vector<Visual>{{0, 1, VisualKind::Poor},
                                              {240, 1, VisualKind::Main},
                                              {480, 1, VisualKind::Layer}}));
    EXPECT_EQ(chart.wav.at(1), "stem.ogg");
    EXPECT_EQ(chart.wav.at(2), "layer.wav");
    EXPECT_EQ(chart.wav.at(3), "release.wav");
    const std::vector<Note> expected{{{0, 0, 1}, 1, 2, {}},
                                     {{0, 1, 4}, 0, 1, Position{0, 1, 2}, 3},
                                     {{0, 1, 2}, 7, 1, {}},
                                     {{0, 3, 4}, 6, 1, {}}};
    ASSERT_EQ(chart.notes, expected);
    const std::vector<SoundEvent> trace{{0, 1, {}, false, 0, 0, 500000},
                                        {0, 2, 0, false, 0, 0, {}},
                                        {240, 1, 1, false, 500000, 500000, 1500000},
                                        {480, 1, 2, false, 2000000, 2000000, {}},
                                        {480, 2, 2, false, 2000000, 0, {}},
                                        {480, 3, 1, true, 2000000, 0, {}},
                                        {720, 1, 3, false, 3000000, 0, {}}};
    ASSERT_EQ(p.sounds, trace);
    for (auto mode : {Mode::Normal, Mode::Mirror, Mode::Random}) {
        for (unsigned seed : {1u, 2u, 5489u}) {
            auto mapping = layout(mode, seed);
            auto notes = place(chart, mapping);
            EXPECT_EQ(notes, place(chart, mapping));
            for (auto &event : trace) {
                if (event.note) {
                    auto i = *event.note;
                    Note n = expected.at(i);
                    n.lane = mapping[n.lane];
                    EXPECT_EQ(notes.at(i), n);
                }
            }
            EXPECT_EQ(p.sounds, trace);
        }
    }
}

static std::string fixture(std::string notes, std::string extra = "") {
    return R"({"version":"1.0.0","info":{"init_bpm":120},"sound_channels":[{"name":"a","notes":[)" +
           notes + "]}]" + extra + "}";
}

TEST(Bmson, Validate) {
    for (auto data : {R"({"x":9,"y":0})", R"({"x":-1,"y":0})", R"({"x":1,"y":-1})",
                      R"({"x":1,"y":2147483647,"l":1})", R"({"x":1,"y":2,"c":true})",
                      R"({"x":1,"y":1,"up":true})", R"({"x":1,"y":2,"l":2},{"x":1,"y":4})",
                      R"({"x":1,"y":2,"l":2},{"x":1,"y":2})", R"({"x":1,"y":2,"c":1})",
                      R"({"x":1,"y":1,"x":2})", R"({"x":1,"y":2147483647})"}) {
        SCOPED_TRACE(data);
        EXPECT_THROW(parseBmson(fixture(data)), std::runtime_error);
    }
    for (auto extra :
         {R"(,"bpm_events":[{"y":1,"bpm":0}])", R"(,"stop_events":[{"y":1,"duration":-1}])",
          R"(,"bga":{"bga_events":[{"y":1,"id":1}]})", R"(,"lines":[{"y":1},{"y":1}])",
          R"(,"bpm_events":[{"y":0,"bpm":10},{"y":0,"bpm":90}])"}) {
        SCOPED_TRACE(extra);
        EXPECT_THROW(parseBmson(fixture(R"({"x":1,"y":1})", extra)), std::runtime_error);
    }
    EXPECT_THROW(parseBmson(std::string(34, '[') + std::string(34, ']')), std::runtime_error);
    EXPECT_THROW(parseBmson("{\"x\":\"\xff\"}"), std::runtime_error);
}

TEST(Bmson, SortAndGroup) {
    auto c = parseBmson(fixture(R"({"x":3,"y":240,"c":true},{"x":1,"y":0},{"x":2,"y":0})",
                                R"(,"bpm_events":[{"y":0,"bpm":60}],"lines":[],"extra":true)"));
    ASSERT_TRUE(c.pulses);
    EXPECT_FALSE(c.pulses->implicitLines);
    ASSERT_EQ(c.pulses->sounds.size(), 3u);
    EXPECT_EQ(c.pulses->sounds.at(2).offsetUs, 1000000);
    EXPECT_EQ(c.pulses->sounds.at(0).durationUs, 1000000);
}

TEST(Bmson, DefaultsAndAssets) {
    auto source = fixture(R"({"x":null,"y":0},{"x":7,"y":10})");
    auto chart = parseBmson(source);
    ASSERT_TRUE(chart.pulses);
    EXPECT_TRUE(chart.pulses->implicitLines);
    EXPECT_EQ(chart.pulses->resolution, 240u);
    EXPECT_EQ(chart.pulses->sounds.at(1).timeUs, 20833);
    auto info = source.find("120");
    for (auto field : {R"(120,"mode_hint":"beat-14k")", R"(120,"resolution":-1)",
                       R"(120,"resolution":1000001)", "0"}) {
        auto invalid = source;
        invalid.replace(info, 3, field);
        EXPECT_THROW(parseBmson(invalid), std::runtime_error);
    }
    for (auto name : {"../file", R"(a\\..\\b)", "/root", "C:/audio", R"(a\u0000b)"}) {
        auto invalid = source;
        invalid.replace(source.find("\"a\"") + 1, 1, name);
        EXPECT_THROW(parseBmson(invalid), std::runtime_error);
    }
}

TEST(Bmson, AllKeysAndScratch) {
    std::string notes;
    for (int i = 1; i <= 8; ++i) {
        if (i > 1) {
            notes += ",";
        }
        notes += "{\"x\":" + std::to_string(i) + ",\"y\":10}";
    }
    auto c = parseBmson(fixture(notes));
    ASSERT_EQ(c.notes.size(), 8u);
    for (int i = 0; i < 8; ++i) {
        EXPECT_EQ(c.notes.at(i).lane, i);
    }
}

TEST(Bmson, ChartRules) {
    auto rules = [](std::string fields, std::string type = "") {
        return parseBmson(R"({"version":"1.0.0","info":{"init_bpm":120)" + fields +
                          R"(},"sound_channels":[{"name":"s.wav","notes":[{"x":8,"y":0,"l":240)" +
                          type + R"(}]}]})")
            .rules;
    };
    EXPECT_EQ(parseBmson(R"({"version":"1.0.0","info":{"init_bpm":120,"ln_type":null},)"
                         R"("sound_channels":[{"name":"a","notes":[{"x":1,"y":0}]},)"
                         R"({"name":"b","notes":[{"x":1,"y":0}]}]})")
                  .notes.size(),
              1u);
    auto zero = rules(R"(,"total":0)");
    EXPECT_EQ(zero.rawTotal, 0);
    EXPECT_EQ(zero.total, 260);
    EXPECT_EQ(rules(R"(,"total":1e-310)").total, 1e-310 / 100. * 260.);
    EXPECT_EQ(rules("", R"(,"t":2)").total, 260);
    EXPECT_EQ(rules(R"(,"ln_type":3)").total, 260);
    EXPECT_EQ(rules("").rank, 100);
    EXPECT_EQ(rules("").total, 260);
    auto r = rules(R"(,"judge_rank":0,"total":50)");
    EXPECT_EQ(r.kind, RankKind::Bmson);
    EXPECT_EQ(r.rawRank, 0);
    EXPECT_EQ(r.rank, 25);
    EXPECT_EQ(r.rawTotal, 50);
    EXPECT_EQ(r.total, 130);
    EXPECT_EQ(rules(R"(,"judge_rank":-1)").rank, 75);
    EXPECT_EQ(rules(R"(,"judge_rank":4)").rank, 125);
    EXPECT_EQ(rules(R"(,"judge_rank":5)").rank, 5);
    EXPECT_FALSE(rules(R"(,"judge_rank":170)").supported());
    EXPECT_EQ(rules(R"(,"total":-1)").total, 260);
    EXPECT_EQ(rules(R"(,"ln_type":2)", R"(,"t":1)").total, 260);
    EXPECT_EQ(rules("", R"(,"t":3)").total, 260);
    for (auto bad :
         {R"(,"ln_type":null)", R"(,"judge_rank":100.0)", R"(,"judge_rank":1e2)",
          R"(,"judge_rank":null)", R"(,"judge_rank":2147483648)", R"(,"judge_rank":-2147483649)",
          R"(,"total":null)", R"(,"total":"10")", R"(,"total":1e400)", R"(,"total":1e308)",
          R"(,"total":5e-324)", R"(,"total":1,"total":2)"}) {
        EXPECT_THROW(rules(bad), std::runtime_error) << bad;
    }
}

TEST(Bmson, MixedHoldTypes) {
    auto chart =
        parseBmson(R"({"version":"1.0.0","info":{"init_bpm":120,"ln_type":2},)"
                   R"("sound_channels":[{"name":"a","notes":[{"x":1,"y":0,"l":240,)"
                   R"("t":0},{"x":2,"y":0,"l":240,"t":3},{"x":3,"y":0,"l":240,"t":1}]}]})");
    ASSERT_EQ(chart.notes.size(), 3u);
    EXPECT_EQ(chart.notes[0].type, Hold::CN);
    EXPECT_EQ(chart.notes[1].type, Hold::HCN);
    EXPECT_EQ(chart.notes[2].type, Hold::LN);
    EXPECT_TRUE(chart.rules.cn && chart.rules.hcn);
    EXPECT_THROW(parseBmson(R"({"version":"1.0.0","info":{"init_bpm":120,"ln_type":2},)"
                            R"("sound_channels":[{"name":"a","notes":[{"x":1,"y":0,)"
                            R"("l":240}]},{"name":"b","notes":[{"x":1,"y":0,"l":240,"t":3}]}]})"),
                 std::runtime_error);
}

TEST(Bmson, StampLaneEventsAndStableRates) {
    auto chart = parseBmson(fixture(R"({"x":1,"y":480})", R"(,
        "bpm_events":[{"y":240,"bpm":60}],
        "stop_events":[{"y":240,"duration":120}],
        "scroll_events":[{"y":480,"rate":3},{"y":240,"rate":2},{"y":240,"rate":0}],
        "key_channels":[{"name":"k","notes":[{"x":2,"y":240}]}],
        "mine_channels":[{"name":"m","notes":[{"x":3,"y":480,"damage":4}]}])"));
    EXPECT_EQ(chart.events, (std::vector<LaneEvent>{{500000, 1, 2, 0}, {2000000, 2, 3, 4}}));
    EXPECT_EQ(chart.rates, (decltype(chart.rates){{500000, 2}, {500000, 0}, {2000000, 3}}));
    EXPECT_EQ(chart.times.front().first, 2000000);
}

TEST(Bmson, DistinguishPulsesWithinOneMicrosecond) {
    auto chart = parseBmson(R"({"version":"1.0.0","info":{"init_bpm":10000,"resolution":1000000},
        "sound_channels":[{"name":"a","notes":[{"x":1,"y":0},{"x":2,"y":1,"c":true}]}],
        "scroll_events":[{"y":1,"rate":2},{"y":0,"rate":1}]})");
    EXPECT_EQ(chart.rates, (decltype(chart.rates){{0, 1}, {0, 2}}));
    ASSERT_EQ(chart.pulses->sounds.size(), 2u);
    EXPECT_EQ(chart.pulses->sounds.front().durationUs, 0);
}

TEST(Bmson, DurationBoundary) {
    EXPECT_EQ(parseBmson(fixture(R"({"x":1,"y":41471999})")).times.front().first, 86399997917LL);
    EXPECT_EQ(parseBmson(fixture(R"({"x":1,"y":41472000})")).times.front().first, 86400000000LL);
    EXPECT_THROW(parseBmson(fixture(R"({"x":1,"y":41472001})")), std::runtime_error);
}
