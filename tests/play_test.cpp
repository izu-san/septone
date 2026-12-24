#include "main_bpm.hpp"
#include "play.hpp"
#include <format>
#include <gtest/gtest.h>

TEST(Play, Timeline) {
    auto chart = bms::parse("#BPM 120\n#BMP00 poor.png\n#BMP01 "
                            "film.mp4\n#00004:0101\n#00007:0001\n#00058:0101\n",
                            0, true);
    play::Timeline t(chart);
    EXPECT_EQ(t.notes.at(0).endUs, 1000000);
    EXPECT_EQ(t.images.at(1), "film.mp4");
    EXPECT_FALSE(t.at(-1, {})[0]);
    EXPECT_EQ(t.at(999999, {})[0]->timeUs, 0);
    EXPECT_EQ(t.at(1000000, {})[0]->timeUs, 1000000);
    EXPECT_EQ(t.at(1000000, {})[1]->id, 1);
    EXPECT_EQ(t.at(1000000, 999999)[2]->id, 0);
    EXPECT_FALSE(t.at(1500000, 1000000)[2]);
    EXPECT_EQ(t.finishUs, 6000000);
}

TEST(Play, Pulses) {
    play::Timeline t(bms::load(BMSON_FIXTURE, 0, true));
    EXPECT_EQ(t.notes.at(1).endUs, 2000000);
    EXPECT_EQ(t.at(2000000, {})[1]->timeUs, 2000000);
}

TEST(Play, Live) {
    std::vector<scoring::Note> notes{{0, 0}, {1, 1000000}, {2, 2000000, 2500000}};
    std::vector<scoring::Edge> edges{{0, 280000}, {2, 2000000}, {2, 2500000, false}};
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

#include "audio.hpp"

TEST(Play, Controls) {
    auto keys = audio::bindings("zsxdcfva");
    EXPECT_EQ(keys['v' - 'a'], 6);
    EXPECT_EQ(keys['b' - 'a'], -1);
}

TEST(Play, InvalidVisualChannels) {
    auto chart = bms::parse("#BPM 120\n#00004:0\n#00106:??\n#00007:01\n#00019:01\n", 0, true);
    EXPECT_EQ(chart.timed.size(), 1);
    EXPECT_EQ(chart.visuals.size(), 1);
}

TEST(Play, UnsortedVisuals) {
    auto chart =
        bms::parseBmson(R"({"version":"1.0.0","info":{"mode_hint":"beat-7k","init_bpm":120,)"
                        R"("resolution":240},"sound_channels":[{"name":"n.wav",)"
                        R"("notes":[{"x":1,"y":0}]}],"bga":{"bga_header":[{"id":1,)"
                        R"("name":"a.png"},{"id":2,"name":"b.png"}],)"
                        R"("bga_events":[{"y":240,"id":2},{"y":0,"id":1}]}})");
    play::Timeline t(chart);
    EXPECT_EQ(t.at(0, {})[0]->id, 1);
    EXPECT_EQ(t.at(500000, {})[0]->id, 2);
}

TEST(Play, TempoAndStop) {
    play::Timeline t(bms::parse("#BPM 120\n#STOP01 "
                                "96\n#00009:0001\n#00103:F0\n#00011:0101\n#00119:01010101",
                                0, true));
    EXPECT_DOUBLE_EQ(t.distance(1000000), t.distance(2000000));
    EXPECT_DOUBLE_EQ(t.distance(3500000) - t.distance(3000000), 0.5);
    EXPECT_EQ(t.base[3], 240);
    EXPECT_EQ(t.base[1], 120);
}

TEST(Play, PlacementModes) {
    auto chart =
        bms::parse("#BPM 120\n#00051:0101\n#00019:01010101\n#00016:01010101\n#00111:0101", 0, true);
    EXPECT_EQ(play::arrange(chart, bms::Mode::Random, 5489), bms::layout(bms::Mode::Random, 5489));
    for (int mode = 0; mode < 10; ++mode) {
        auto a = chart, b = chart;
        auto m = play::arrange(a, bms::Mode(mode), 10);
        EXPECT_EQ(m, play::arrange(b, bms::Mode(mode), 10));
        EXPECT_EQ(a, b);
        play::Timeline t(a);
        std::array<int64_t, 8> until;
        until.fill(-1);
        for (auto n : t.notes) {
            EXPECT_LT(until.at(n.lane), n.startUs);
            until[n.lane] = n.endUs.value_or(n.startUs);
        }
        if (mode < 7) {
            EXPECT_EQ(m[7], 7);
        }
    }
}

TEST(Play, AssistedPlacement) {
    play::Timeline plain(bms::parse("#BPM 120\n#00019:01", 0, true));
    for (int mode = 0; mode < 10; ++mode) {
        EXPECT_EQ(plain.assisted(bms::Mode(mode), play::Assist::None), mode >= 5);
    }
    EXPECT_FALSE(plain.assisted(bms::Mode::Random, play::Assist::Constant | play::Assist::Legacy));
    EXPECT_TRUE(plain.assisted(bms::Mode::Random, play::Assist::WidenJudgment));
    play::Timeline holds(bms::parse("#BPM 120\n#00059:0101", 0, true), play::Assist::Legacy);
    EXPECT_TRUE(holds.assisted(bms::Mode::Random, play::Assist::Legacy));
    play::Timeline stop(bms::parse("#BPM 120\n#STOP01 96\n#00009:0001\n#00019:01", 0, true),
                        play::Assist::Constant);
    EXPECT_TRUE(stop.assisted(bms::Mode::Random, play::Assist::Constant));
}

TEST(Play, HeaderReplacedAtZero) {
    play::Timeline t(bms::parse("#BPM 120\n#00003:F0\n#00019:01", 0, true), play::Assist::Constant);
    EXPECT_FALSE(t.assisted(bms::Mode::Random, play::Assist::Constant));
}

TEST(Play, RetrySeeds) {
    for (bool reroll : {false, true}) {
        for (bool assisted : {false, true}) {
            for (bool branches : {false, true}) {
                std::mt19937 rng(31), expected(31);
                auto seeds = play::retrySeeds(7, reroll, assisted, branches, rng);
                EXPECT_EQ(seeds.placement, reroll || assisted ? expected() % 16777216 : 7);
                EXPECT_EQ(seeds.branch.has_value(), branches && (reroll || assisted));
                if (branches && (reroll || assisted)) {
                    EXPECT_EQ(*seeds.branch, expected());
                }
                EXPECT_EQ(seeds.reload, reroll || assisted);
                EXPECT_EQ(rng, expected);
            }
        }
    }
}

TEST(Play, EffectiveAssist) {
    play::Timeline speed(bms::parse("#BPM 120\n#00003:00F0\n#00019:01", 0, true),
                         play::Assist::Constant | play::Assist::BpmGuide);
    EXPECT_EQ(speed.assistLevel(bms::Mode::Normal, play::Assist::BpmGuide), 1);
    EXPECT_EQ(speed.assistLevel(bms::Mode::Normal,
                                play::Assist::JudgmentGuide | play::Assist::ShowProcessed),
              0);
    EXPECT_EQ(
        speed.assistLevel(bms::Mode::Spiral, play::Assist::WidenJudgment | play::Assist::BpmGuide),
        2);
    std::mt19937 rng(42), expected(42);
    auto seed = expected() % 16777216;
    auto again = play::retrySeeds(seed, true, false, true, rng);
    EXPECT_TRUE(again.reload);
    EXPECT_EQ(again.placement, seed);
    EXPECT_EQ(again.branch, expected());
}

TEST(Play, MainTempoCountsChargeTails) {
    for (int mode : {0, 1, 2, 3}) {
        auto chart = bms::parse("#BPM 120\n" + (mode ? "#LNMODE " + std::to_string(mode) : "") +
                                    "\n#00059:01\n#00051:01\n#00103:F0\n#00159:"
                                    "01\n#00151:01\n#00112:01",
                                0, true);
        play::Timeline t(chart);
        EXPECT_EQ(t.base[3], mode <= 1 ? 120 : 240);
    }
}

TEST(Play, TempoExtremesIncludeHeader) {
    for (auto [header, other] : {std::pair{120, 240}, std::pair{240, 120}}) {
        auto chart = bms::parse("#BPM " + std::to_string(header) +
                                    "\n#00003:" + (other == 120 ? "78" : "F0") + "\n#00019:01",
                                0, true);
        play::Timeline t(chart);
        EXPECT_EQ(t.base[1], header);
        EXPECT_EQ(t.base[2], 240);
        EXPECT_EQ(t.base[4], 120);
        EXPECT_EQ(t.base[3], other);
    }
}

TEST(Play, EffectiveSpeedAndDuration) {
    auto chart = bms::parse("#BPM 120\n#00019:01", 0, true);
    chart.tempo = {{0, 120}, {1000000, 0}, {1500000, 120}, {2000000, 240}};
    chart.rates = {{2500000, 2}, {3000000, 0}};
    play::Timeline t(chart);
    settings::LaneView v{.fix = 1};
    EXPECT_FLOAT_EQ(t.hispeed(v), 3.2f);
    EXPECT_EQ(t.durationAt(-500000, t.hispeed(v), .2), 500);
    for (int time : {999999, 1000000, 1499999, 1500000, 1999999}) {
        EXPECT_EQ(t.durationAt(time, t.hispeed(v), .2), 500);
    }
    EXPECT_EQ(t.durationAt(2000000, t.hispeed(v), .2), 250);
    EXPECT_EQ(t.durationAt(2500000, t.hispeed(v), .2), 125);
    EXPECT_EQ(t.durationAt(3000000, t.hispeed(v), .2), 0);
    v.sudden = false;
    EXPECT_FLOAT_EQ(t.hispeed(v), 4);
    v.fix = 2;
    EXPECT_FLOAT_EQ(t.hispeed(v), 2);
    v.fix = 4;
    EXPECT_FLOAT_EQ(t.hispeed(v), 4);
    v.fix = 0;
    v.speed = 225;
    EXPECT_FLOAT_EQ(t.hispeed(v), 2.25f);
}

TEST(Play, MainTempoTie) {
    // Java 21 Double buckets visit 180 before 120 and 120 before 240.
    for (double next : {180., 240.}) {
        auto chart = bms::parse("#BPM 120\n#00019:0101", 0, true);
        chart.tempo.push_back({500000, next});
        EXPECT_EQ(play::Timeline(chart).base[3], next == 180 ? 180 : 120);
    }
}

TEST(Play, MainTempoBucketSplit) {
    auto chart = bms::parse("#BPM 120\n#00019:0101", 0, true);
    for (int i = 0; i < 8; ++i) {
        chart.tempo.push_back({1000000 + i * 10000, 240. + i});
    }
    EXPECT_EQ(play::Timeline(chart).base[3], 240);
}

TEST(Play, MainTempoTreeTie) {
    std::string text = "#BPM 240\n";
    for (int i = 1; i <= 10; ++i) {
        text += std::format("#BPM{:02} {}\n", i, 240 + i * .5);
    }
    auto chart = bms::parse(text + "#00019:0001\n#00108:01020304050607080910\n#"
                                   "00119:01010101010101010101",
                            0, true);
    EXPECT_DOUBLE_EQ(play::Timeline(chart).base[3], 240.5);
}

TEST(Play, MainTempoTreeGrowth) {
    // First maximum in Java 21 for each prefix, including table expansion.
    play::detail::TempoOrder order;
    std::map<double, int> counts;
    const std::map<int, double> expected{{11, 262.8125}, {25, 244.5},    {49, 244.5},
                                         {97, 243.9375}, {193, 244.125}, {385, 246.5}};
    for (int i = 0; i < 385; ++i) {
        double bpm = 240. + (i * 73 % 512) / 16.;
        counts[bpm] = i % 3;
        order.add(bpm);
        if (expected.contains(i + 1)) {
            EXPECT_DOUBLE_EQ(order.first(counts, 2), expected.at(i + 1));
        }
    }
}

TEST(Play, SeededLaneSequences) {
    const auto source = bms::parse("#BPM 120\n#00051:0101\n#00019:01010101\n#00016:01010101\n"
                                   "#00111:0101\n#00132:01",
                                   0, true);
    // Source order, followed by the hidden event. Includes a hold and scratch.
    constexpr std::string_view expected[][10] = {
        {"067676767001", "607070707665", "527272727556", "217171717223", "547374707504",
         "107070717344", "547374707504", "754144273772", "745454545772", "521720616573"},
        {"067676767001", "607070707665", "357575757330", "327272727334", "147370737046",
         "327272757253", "147370737046", "714311371774", "213131313226", "560763032445"},
        {"067676767001", "607070707665", "647474747662", "347474747332", "437572717520",
         "437373707526", "437572717520", "743461572773", "514141414550", "162722327041"}};
    constexpr uint32_t seeds[]{0, 42, UINT32_MAX};
    for (size_t i = 0; i < std::size(seeds); ++i) {
        for (int mode = 0; mode < 10; ++mode) {
            auto chart = source;
            const auto mapping = play::arrange(chart, bms::Mode(mode), seeds[i]);
            std::string lanes;
            for (const auto &note : chart.notes) {
                lanes += '0' + mapping.at(note.lane);
            }
            for (const auto &event : chart.events) {
                lanes += '0' + mapping.at(event.lane);
            }
            EXPECT_EQ(lanes, expected[i][mode]) << seeds[i] << " mode " << mode;
        }
    }
}

TEST(Play, RoundedStopAndNoImplicitBmsonPoor) {
    for (auto extra : {"", R"(,"lines":[{"y":101}])",
                       R"(,"key_channels":[{"name":"k","notes":[{"x":2,"y":101}]}])"}) {
        auto chart = bms::parseBmson(std::string(R"({"version":"1.0.0",
            "info":{"init_bpm":10000,"resolution":1000000},
            "sound_channels":[{"name":"a","notes":[{"x":1,"y":0}]}],
            "bga":{"bga_header":[{"name":"a","id":0}]},
            "stop_events":[{"y":100,"duration":100}])") +
                                     extra + "}");
        play::Timeline timeline(chart);
        EXPECT_TRUE(timeline.tracks[2].empty());
        ASSERT_EQ(timeline.scroll.size(), 3u);
        EXPECT_EQ(timeline.scroll[1].timeUs, 1);
        EXPECT_EQ(timeline.scroll[2].timeUs, *extra ? 1 : 2);
    }
}
