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
        ASSERT_TRUE(input >> edge.lane >> edge.timeUs);
        presses.push_back(edge);
    }
    input >> std::ws;
    ASSERT_TRUE(input.eof());
    for (auto file : {"taps.bms", "taps.bmson"}) {
        SCOPED_TRACE(file);
        auto chart = bms::load(directory / file, 0, true);
        auto mapping = play::arrange(chart, bms::Mode::Random, 42);
        play::Timeline timeline(chart);
        ASSERT_EQ(timeline.notes.size(), presses.size());
        audio::Song silence;
        play::Attempt attempt(timeline, silence, mapping, {.mode = bms::Mode::Random, .gauge = 2});
        std::array<float, 2> output{};
        attempt.engine.mix(output, 0);
        for (const auto &press : presses) {
            attempt.input(press.lane, press.down, press.timeUs);
        }
        attempt.tick(timeline.finishUs + 30000);
        const auto &result = attempt.result();
        ASSERT_EQ(result.trace.size(), presses.size());
        EXPECT_DOUBLE_EQ(timeline.rules.total, 104.0);
        auto actual = std::format(
            "{} {:.1f} {}\n", timeline.rules.rank, timeline.rules.total,
            timeline.assisted(bms::Mode::Random, play::Assist::None) ? "ASSIST" : "NONE");
        for (const auto &event : result.trace) {
            EXPECT_EQ(event.active, scoring::Gauge::Normal);
            actual += std::format(
                "{} {} {} {} {} {} {}\n", mapping.at(timeline.notes.at(event.note).lane),
                event.timeUs, event.offsetUs, static_cast<int>(event.grade), event.combo, event.ex,
                std::lround(event.levels.at(static_cast<int>(event.active)) * 100));
        }
        EXPECT_EQ(actual, reference);
    }
}
} // namespace

TEST(Reference, ChargeEndpoints) {
    using scoring::Lamp;
    for (std::string name : {"charge", "cn"}) {
        for (std::string ext : {".bms", ".bmson"}) {
            SCOPED_TRACE(name + ext);
            auto chart = bms::load(directory / (name + ext), 0, true);
            play::Timeline t(chart);
            ASSERT_EQ(t.notes.size(), 3u);
            ASSERT_EQ(t.judgments, 5u);
            auto actual = std::format("{} {:.1f}\n", t.judgments, t.rules.total);
            for (size_t i : {0, 1}) {
                auto &n = t.notes[i];
                ASSERT_TRUE(n.endUs);
                EXPECT_EQ(chart.notes[i].release, 2);
                for (auto time : {n.startUs, *n.endUs}) {
                    actual += std::format("{} {} {}\n", n.lane, time, int(n.type));
                }
            }
            audio::Song song;
            auto mapping = bms::layout(bms::Mode::Normal, 0);
            for (int release : {1500000, 750001, 1670000}) {
                for (int reverse : {3400000, 3680000, 3800000}) {
                    play::Attempt a(t, song, mapping, {.gauge = 2});
                    std::array<float, 2> out{};
                    a.engine.mix(out, 0);
                    a.input(0, true, 500000);
                    a.input(0, false, release);
                    if (release == 750001) {
                        a.input(0, true, 1200002);
                    }
                    a.button(settings::Scratch, true, 2500000);
                    a.button(settings::SecondScratch, true, reverse);
                    a.input(6, true, 4000000);
                    a.tick(t.finishUs + 30000);
                    auto &r = a.result();
                    ASSERT_EQ(r.trace.size(), 5u);
                    actual += std::format("{} {}", release, reverse);
                    int bp = 0;
                    for (auto &e : r.trace) {
                        bp += e.grade >= scoring::Grade::Bad;
                        actual += std::format(" {}/{}/{}/{}/{}", int(e.grade), e.combo, e.ex, bp,
                                              std::lround(e.levels[2] * 100));
                    }
                    actual += "\n";
                    auto record =
                        history::finish("charge", 0, bms::Mode::Normal, mapping, false, r, t.rules);
                    EXPECT_EQ(record.bp, bp);
                    EXPECT_EQ(r.lamp, r.trace.back().levels[2] < 80 ? Lamp::Failed
                                      : bp                          ? Lamp::Normal
                                      : r.trace.back().ex == 10     ? Lamp::Max
                                                                    : Lamp::FullCombo);
                }
            }
            std::ifstream expected(directory / (name + ".txt"));
            ASSERT_TRUE(expected);
            EXPECT_EQ(actual, std::string(std::istreambuf_iterator<char>(expected), {}));
        }
    }
}

TEST(Reference, ChargeSoundAndRetry) {
    for (std::string name : {"charge", "cn"}) {
        for (std::string ext : {".bms", ".bmson"}) {
            auto chart = bms::load(directory / (name + ext), 0, true);
            play::Timeline t(chart);
            audio::Song song;
            std::vector<float> head(120000, .125f), tail(2, .5f);
            song.keys[0][500000] = {head, head};
            song.keys[8][1500000] = {tail};
            for (int retry = 0; retry < 2; retry++) {
                play::Attempt a(t, song, bms::layout(bms::Mode::Normal, 0), {.gauge = 2});
                std::vector<float> out(96000);
                a.engine.mix(std::span(out).first(48000), 0);
                ASSERT_TRUE(std::ranges::all_of(out, [](float v) { return v == 0; }));
                EXPECT_TRUE(a.result().trace.empty());
                a.input(0, true, 500000);
                a.input(0, false, 750000);
                a.tick(1000000);
                EXPECT_FALSE(a.view.gaining[0]);
                EXPECT_EQ(a.view.passing[0].has_value(), name == "charge");
                if (name == "charge") {
                    a.input(0, true, 1200000);
                }
                a.engine.mix(out, 500000);
                EXPECT_EQ(out[0], .25f);
                EXPECT_EQ(out[24000], .5f);
                EXPECT_EQ(out[24002], 0);
                EXPECT_EQ(out[67200], name == "charge" ? .25f : 0);
            }
        }
    }
}

TEST(Reference, LocalChargeFrames) {
    auto root = std::getenv("SEPTONE_PLAY_ROOT");
    if (!root) {
        GTEST_SKIP();
    }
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
            stage.draw(stop.get_token(), 0, root, directory, t, mapping,
                       [&](auto pixels, const Selection &skin) {
                           EXPECT_TRUE(std::ranges::any_of(
                               skin.items(), [](auto &e) { return e.id == "@lane:hcnbody1"; }));
                           if (ext == ".bms") {
                               baseline.emplace_back(pixels.begin(), pixels.end());
                           } else {
                               EXPECT_TRUE(std::ranges::equal(pixels, baseline.at(frame)));
                           }
                           s.heldNotes[0].reset();
                           s.gaining[0] = frame == 1;
                           if (++frame == 3) {
                               stop.request_stop();
                           }
                       },
                       {2560, 1440});
            ASSERT_FALSE(stage.failed);
            ASSERT_EQ(frame, 3);
            EXPECT_NE(baseline[0], baseline[1]);
            if (name == "charge") {
                EXPECT_NE(baseline[1], baseline[2]);
            }
        }
    }
}

TEST(Reference, ScratchPressureAndFocus) {
    auto chart = bms::load(directory / "charge.bms", 0, true);
    play::Timeline t(chart);
    audio::Song song;
    for (auto owner : {int(settings::Scratch), settings::SecondScratch}) {
        auto other = owner == settings::Scratch ? settings::SecondScratch : settings::Scratch;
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
    for (int mode : {2, 3}) {
        for (int release : {1200000, 1950000, 2400000}) {
            for (int owner : {int(settings::Scratch), settings::SecondScratch}) {
                int other =
                    owner == settings::Scratch ? settings::SecondScratch : settings::Scratch;
                auto chart =
                    bms::parse(std::format("#BPM 120\n#RANK 3\n#LNMODE "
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
        auto chart =
            bms::parse(std::format("#BPM 120\n#RANK 3\n#LNMODE {}\n{}#00116:0001\n#00219:01\n",
                                   mode, mode ? "#00056:0001\n#00156:01\n" : "#00016:0001\n"),
                       0, true);
        play::Timeline t(chart);
        audio::Song song;
        play::Attempt a(t, song, bms::layout(bms::Mode::Normal, 0));
        std::array<float, 2> out{};
        a.engine.mix(out, 0);
        if (!mode) {
            a.button(settings::SecondScratch, true, 300000);
        }
        a.button(settings::Scratch, true, 1000000);
        if (mode) {
            a.button(settings::SecondScratch, true, 2000000);
        }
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
    for (int mode : {1, 2, 3}) {
        for (int release : {1200000, 1950000, 2400000}) {
            auto chart =
                bms::parse(std::format("#BPM 120\n#RANK 3\n#LNMODE "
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
            EXPECT_EQ(a.result().trace.back().timeUs, 3000000);
            EXPECT_EQ(a.result().trace.back().grade, scoring::Grade::PG);
        }
    }
}

TEST(Reference, ScratchReleasesAfterSurvivalStop) {
    auto chart = bms::parse("#BPM 120\n#RANK 3\n#00056:0101\n#00019:00010000\n", 0, true);
    play::Timeline t(chart);
    audio::Song song;
    play::Attempt a(t, song, bms::layout(bms::Mode::Normal, 0), {.gauge = 5});
    a.engine.mix({}, 0);
    a.button(settings::Scratch, true, 0);
    a.button(settings::SecondScratch, true, 100000);
    a.input(6, true, 300000);
    a.tick(320000);
    ASSERT_TRUE(a.result().stopped);
    a.button(settings::Scratch, false, 400000);
    EXPECT_NO_THROW(a.button(settings::SecondScratch, false, 450000));
    EXPECT_EQ(a.result().trace.size(), 1u);
}

TEST(Reference, LaneEvents) {
    for (auto file : {"events.bms", "events.bmson"}) {
        SCOPED_TRACE(file);
        auto chart = bms::load(directory / file, 0, true);
        play::Timeline t(chart);
        ASSERT_EQ(t.judgments, 1u);
        EXPECT_EQ(t.notes[0].startUs, 1750000);
        EXPECT_DOUBLE_EQ(t.distance(1750000), 1.5);
        EXPECT_DOUBLE_EQ(t.distance(1250000), .5);
        play::Timeline constant(chart, play::Assist::Constant | play::Assist::RemoveMines);
        EXPECT_DOUBLE_EQ(constant.distance(1750000), .875);
        EXPECT_EQ(constant.notes[0].startUs, 1750000);
        EXPECT_TRUE(constant.assisted(bms::Mode::Normal, play::Assist::RemoveMines));
        audio::Song song;
        for (int start : {1000000, 800000, -1, 900000}) {
            for (auto timeline : {&t, &constant}) {
                play::Attempt a(*timeline, song, bms::layout(bms::Mode::Normal, 0));
                std::array<float, 2> out{};
                a.engine.mix(out, 0);
                if (start >= 0) {
                    a.input(1, true, start);
                }
                if (start == 900000) {
                    a.input(1, false, 1000000);
                }
                a.tick(1030000);
                a.tick(1050000);
                bool hit = timeline == &t && (start == 1000000 || start == 800000);
                ASSERT_EQ(a.result().ticks.size(), size_t(hit));
                if (hit) {
                    EXPECT_EQ(a.result().ticks[0].levels[2], 10);
                }
                EXPECT_TRUE(a.result().trace.empty());
            }
        }
    }
}

TEST(Reference, InvalidEvents) {
    for (auto line : {"#000D7:01", "#000SC:01", "#000D9:01", "#00031:0", "#00031:01\n#00031:01",
                      "#SCROLL01 -1"}) {
        EXPECT_THROW(bms::parse(std::string("#BPM 120\n#00019:01\n") + line, 0, true),
                     std::runtime_error);
    }
    for (auto field : {R"("scroll_events":[{"y":1,"rate":101}])",
                       R"("key_channels":[{"name":"x","notes":[{"x":9,"y":1}]}])",
                       R"("mine_channels":[{"name":"x","notes":[{"x":1,"y":1,"damage":0}]}])"}) {
        EXPECT_THROW(
            bms::parseBmson(
                std::string(R"({"version":"1.0.0","info":{"init_bpm":120},)"
                            R"("sound_channels":[{"name":"x","notes":[{"x":7,"y":0}]}],)") +
                field + "}"),
            std::runtime_error);
    }
}

TEST(Reference, EventSounds) {
    for (auto file : {"events.bms", "events.bmson"}) {
        auto chart = bms::load(directory / file, 0, true);
        ASSERT_EQ(chart.events.size(), 2u);
        EXPECT_EQ(chart.wav.at(chart.events[0].sound), "hidden.wav");
        EXPECT_EQ(chart.wav.at(chart.events[1].sound), "mine.wav");
        audio::Song bank;
        std::array<float, 4> hidden{.25, .25, .25, .25}, mine{.5, .5, .5, .5};
        bank.hidden[0][1000000].push_back(hidden);
        bank.mines[1][1000000].push_back(mine);
        play::Timeline t(chart);
        for (auto [lane, time, expected] : {std::tuple{0, 1000000, 0.f},
                                            {0, 1000001, .25f},
                                            {1, 1000000, .5f},
                                            {1, 1000001, 0.f}}) {
            play::Attempt a(t, bank, bms::layout(bms::Mode::Mirror, 0));
            std::array<float, 2> out{};
            a.engine.mix(out, 1000000);
            a.input(6 - lane, true, time + 1000000);
            a.tick(2030000);
            std::vector<float> buffer(96000);
            a.engine.mix(buffer, 1000021);
            EXPECT_EQ(buffer[95998], expected);
            a.engine.retry();
            a.engine.mix(out, 3000000);
            EXPECT_EQ(out[0], 0);
        }
    }
}

TEST(Reference, TrailingMine) {
    auto chart = bms::parse("#BPM 120\n#00019:01\n#004D1:ZZ", 0, true);
    play::Timeline t(chart);
    EXPECT_EQ(t.finishUs, 13000000);
    audio::Song song;
    for (int step : {10000, 300000}) {
        play::Attempt a(t, song, bms::layout(bms::Mode::Normal, 0), {.gauge = 3});
        std::array<float, 2> out{};
        a.engine.mix(out, 0);
        a.input(6, true, 0);
        a.input(0, true, 500000);
        for (int us = 510000; us < 8000000; us += step) {
            a.tick(us);
        }
        a.tick(8019999);
        ASSERT_FALSE(a.result().stopped);
        a.tick(8020000);
        EXPECT_TRUE(a.result().stopped);
        EXPECT_EQ(a.result().lamp, scoring::Lamp::Failed);
        ASSERT_EQ(a.result().trace.size(), 1u);
        EXPECT_EQ(a.result().trace[0].ex, 2);
        EXPECT_EQ(a.result().ticks.back().levels[2], 2);
    }
}

TEST(Reference, LocalMineFrames) {
    auto root = std::getenv("SEPTONE_PLAY_ROOT");
    if (!root) {
        GTEST_SKIP();
    }
    std::vector<uint32_t> baseline, removed;
    for (auto file : {"events.bms", "events.bmson"}) {
        auto chart = bms::load(directory / file, 0, true);
        for (int assist : {0, 64}) {
            play::Timeline t(chart, play::Assist(assist));
            play::Stage stage;
            auto &s = stage.state;
            s.screen = play::Screen::Game;
            s.skin.ready = 3501000;
            s.skin.play = 4702000;
            s.skin.us = 5502000;
            s.now = 800000;
            std::stop_source stop;
            stage.draw(stop.get_token(), 0, root, directory, t, bms::layout(bms::Mode::Normal, 0),
                       [&](auto pixels, const Selection &skin) {
                           EXPECT_TRUE(std::ranges::any_of(
                               skin.items(), [](auto &e) { return e.id == "@lane:mine2"; }));
                           auto &target = assist ? removed : baseline;
                           if (target.empty()) {
                               target.assign(pixels.begin(), pixels.end());
                           } else {
                               EXPECT_TRUE(std::ranges::equal(target, pixels));
                           }
                           stop.request_stop();
                       },
                       {2560, 1440});
            ASSERT_FALSE(stage.failed);
        }
        EXPECT_NE(baseline, removed);
    }
}

TEST(Reference, EventOrdering) {
    auto chart = bms::parse("#BASE 62\n#BPM 120\n#SCROLLAA 2\n#SCROLLaa "
                            "0\n#000SC:AAaa\n#000SC:aaAA\n#00031:aa\n#000D2:0a\n#00019:01",
                            0, true);
    ASSERT_EQ(chart.events.size(), 2u);
    EXPECT_EQ(chart.events[0].sound, 36 * 62 + 36);
    EXPECT_EQ(chart.events[1].damage, 10);
    play::Timeline t(chart), constant(chart, play::Assist::Constant);
    EXPECT_TRUE(t.variableSpeed);
    EXPECT_DOUBLE_EQ(t.distance(1000000), 0);
    EXPECT_DOUBLE_EQ(t.distance(2000000), 1);
    EXPECT_DOUBLE_EQ(constant.distance(2000000), 0);
    EXPECT_DOUBLE_EQ(t.musicalDistance(2000000), 1);
    EXPECT_NO_THROW(play::arrange(chart, bms::Mode::Spiral, 0));
    EXPECT_NO_THROW(play::arrange(chart, bms::Mode::RandomEx, 0));
    auto flat = bms::parse("#BPM 120\n#00019:01", 0, true);
    EXPECT_FALSE(
        play::Timeline(flat, play::Assist::Constant | play::Assist::RemoveMines)
            .assisted(bms::Mode::Normal, play::Assist::Constant | play::Assist::RemoveMines));
    for (auto data : {"01000000", "00010000", "00000100"}) {
        EXPECT_THROW(bms::parse(std::string("#BPM 120\n#00059:0101\n#000D9:") + data, 0, true),
                     std::runtime_error);
    }
}

TEST(Reference, EmptyKeyPrecedence) {
    auto chart = bms::parse("#BPM 120\n#00019:01\n#00039:01020304\n#000D9:00000A00", 0, true);
    audio::Song song;
    std::array<float, 2> visible{.25, .25}, hidden{.5, .5};
    song.keys[6][0].push_back(visible);
    for (int i = 0; i < 4; i++) {
        song.hidden[6][i * 500000].push_back(hidden);
    }
    for (auto [us, assist, expected] : {std::tuple{490000, 0, .25f},
                                        {900000, 0, .5f},
                                        {1400000, 0, 0.f},
                                        {1400000, 64, .5f},
                                        {1900000, 0, .5f}}) {
        play::Timeline t(chart, play::Assist(assist));
        play::Attempt a(t, song, bms::layout(bms::Mode::Normal, 0));
        std::array<float, 2> out{};
        a.engine.mix(out, 0);
        a.input(6, true, us);
        std::vector<float> pcm(us * 96LL / 1000);
        a.engine.mix(pcm, 21);
        EXPECT_EQ(pcm.back(), expected);
    }
}

TEST(Reference, ScratchAdvanceRespectsMines) {
    for (int type : {1, 2, 3}) {
        auto chart = bms::parse("#BPM 120\n#RANK 3\n#LNMODE " + std::to_string(type) +
                                    "\n#00056:0101\n#00019:00010000\n#000D1:000000ZZ00000000",
                                0, true);
        play::Timeline t(chart);
        audio::Song song;
        for (bool tick : {false, true}) {
            play::Attempt a(t, song, bms::layout(bms::Mode::Normal, 0), {.gauge = 3});
            a.engine.mix({}, 0);
            a.button(settings::Scratch, true, 0);
            a.input(0, true, 700000);
            if (tick) {
                a.tick(770000);
            }
            a.button(settings::Scratch, false, 800000);
            a.tick(830000);
            ASSERT_TRUE(a.result().stopped);
            EXPECT_EQ(a.result().trace.size(), size_t(type != 1));
            ASSERT_FALSE(a.result().ticks.empty());
            EXPECT_EQ(a.result().ticks.back().timeUs, 750000);
            EXPECT_EQ(a.result().ticks.back().levels[3], 0);
            EXPECT_EQ(a.result().lamp, scoring::Lamp::Failed);
        }
    }
}

TEST(Reference, ScrollLeadInAndRests) {
    for (int rate : {0, 2}) {
        auto chart = bms::parse("#BPM 120\n#00019:01\n#000SC:01\n#SCROLL01 " + std::to_string(rate),
                                0, true);
        for (int assist : {0, 2}) {
            EXPECT_DOUBLE_EQ(play::Timeline(chart, play::Assist(assist)).distance(-500000),
                             -.25 * rate);
        }
    }
    EXPECT_NO_THROW(bms::parse("#BPM 120\n#00019:01\n#00037:00\n#000D7:0000\n#000SP:00", 0, true));
    for (auto line : {"#00037:0", "#000SP:01", "#000D7:0"}) {
        EXPECT_THROW(bms::parse(std::string("#BPM 120\n#00019:01\n") + line, 0, true),
                     std::runtime_error);
    }
}

TEST(Reference, Layouts) {
    for (std::string name : {"layout", "layout-stop", "layout-tempo"}) {
        SCOPED_TRACE(name);
        std::ifstream input(directory / (name + ".txt"));
        auto source = bms::source(directory / (name + ".bms"));
        for (int row = 0; row < 320; ++row) {
            int branch, flags, mode;
            uint32_t seed;
            int assist;
            ASSERT_TRUE(input >> branch >> seed >> flags >> mode >> assist);
            SCOPED_TRACE(row);
            auto chart = source.decode(branch, true);
            ASSERT_EQ(chart.choices.at(0), branch + 1);
            auto mapping = play::arrange(chart, bms::Mode(mode), seed, play::Assist(flags));
            play::Timeline t(chart, play::Assist(flags));
            EXPECT_EQ(t.assistLevel(bms::Mode(mode), play::Assist(flags)), assist);
            std::array<int, 13> lanes;
            lanes.fill(-1);
            for (auto e : chart.events) {
                if (!e.damage) {
                    lanes[10] = mapping.at(e.lane);
                }
            }
            for (auto &mine : t.mines) {
                lanes[11] = mapping.at(mine.lane);
            }
            for (auto &sound : chart.timed) {
                if (!sound.note) {
                    continue;
                }

                auto &n = t.notes.at(*sound.note);
                if (!sound.release) {
                    lanes.at(sound.channel - 1) = mapping.at(n.lane);
                }
            }
            for (auto &n : t.notes) {
                if (n.endUs) {
                    lanes[12] = mapping.at(n.lane);
                }
            }
            for (int lane : lanes) {
                int expected;
                ASSERT_TRUE(input >> expected);
                EXPECT_EQ(lane, expected);
            }
        }
    }
}

TEST(Reference, RetryRoutes) {
    using namespace play;
    using namespace settings;
    auto src = bms::source(directory / "layout.bms");
    for (int launch : {0, 1}) {
        for (int mode = 0; mode < 10; mode++) {
            for (int flags : {0, 1, 8, 64}) {
                for (int key : {Key5, Key7, Start, Select}) {
                    std::seed_seq lanes{unsigned(launch), 0x4c414e45u};
                    std::mt19937 rng(lanes);
                    RetrySeeds seeds{uint32_t(rng() % 16777216), {}, false};
                    auto chart = src.decode(launch, true), placed = chart;
                    auto map =
                        arrange(placed, bms::Mode(mode), seeds.placement, play::Assist(flags));
                    Timeline t(placed, play::Assist(flags));
                    Flow f;
                    f.begin(0);
                    f.timing = {100, 5000, 200};
                    Snapshot s{Screen::Result, bms::Mode(mode)};
                    s.held = 1;
                    s.loss = true;
                    s.options.view = {.mode = bms::Mode(mode), .assist = play::Assist(flags)};
                    f.closing = key == Start || key == Select;
                    f.edge(s, key, true, false, 101);
                    if (!f.closing) {
                        EXPECT_EQ(f.advance(s, 301), Command::None);
                    }
                    auto command = f.closing ? f.failureRetry() : f.advance(s, 302);
                    ASSERT_EQ(command,
                              (key == Key5 || key == Start) ? Command::Reroll : Command::Retry);
                    restart(s, seeds, command, t.assisted(bms::Mode(mode), play::Assist(flags)),
                            true, rng);
                    EXPECT_EQ(s.screen, Screen::Game);
                    EXPECT_FALSE(s.loss);
                    EXPECT_EQ(s.held, 0u);
                    bool reuse = command == Command::Retry && flags == 0 && mode < 5;
                    ASSERT_EQ(seeds.reload, !reuse);
                    ASSERT_EQ(seeds.branch.has_value(), !reuse);
                    auto fresh = seeds.branch ? src.decode(*seeds.branch, true) : chart;
                    auto nextMap =
                        arrange(fresh, bms::Mode(mode), seeds.placement, play::Assist(flags));
                    if (reuse) {
                        EXPECT_EQ(placed, fresh);
                        EXPECT_EQ(map, nextMap);
                    }
                    Timeline after(fresh, play::Assist(flags));
                    for (auto pair : {std::pair{&t, map}, std::pair{&after, nextMap}}) {
                        audio::Song song;
                        auto &n = pair.first->notes.front();
                        ASSERT_EQ(n.startUs, 40000);
                        // Leave an active voice behind at the generation boundary.
                        std::array<float, 4> clip{.5, .5, .25, .25};
                        song.keys[n.lane][n.startUs].push_back(clip);
                        Attempt a(*pair.first, song, pair.second, s.options.view);
                        std::array<float, 3840> before{};
                        a.engine.mix(before, 0);
                        EXPECT_TRUE(std::ranges::all_of(before, [](float x) { return x == 0; }));
                        EXPECT_TRUE(a.result().trace.empty());
                        a.input(pair.second[n.lane], true, n.startUs);
                        std::array<float, 2> out{};
                        a.engine.mix(out, n.startUs);
                        EXPECT_EQ(out[0], .5);
                    }
                }
            }
        }
    }
}

TEST(Autoplay, ChargeAndScratch) {
    for (auto file : {"charge.bms", "charge.bmson", "cn.bms", "cn.bmson"}) {
        SCOPED_TRACE(file);
        auto chart = bms::load(directory / file, 0, true);
        play::Timeline t(chart, play::Assist::None, true);
        auto mapping = bms::layout(bms::Mode::Mirror, 0);
        audio::Song song;
        std::array<float, 2> clip{.5f, .5f};
        for (auto [time, i, tail] : t.actions) {
            song.keys[t.notes[i].lane + 8 * tail][time].push_back(clip);
        }
        play::scheduleAutoplay(song, t);
        play::Attempt a(t, song, mapping, {.gauge = 2});
        std::vector<float> pcm(2 * 48001 * 4);
        a.engine.mix(pcm, 0);
        for (auto [time, i, tail] : t.actions) {
            EXPECT_EQ(pcm[2 * audio::frame(time)], .5f);
        }
        a.button(settings::Scratch, true, 1);
        a.input(6, true, 2);
        a.tick(499999);
        EXPECT_EQ(a.view.held, 0u);
        a.tick(500000);
        EXPECT_TRUE(a.view.activeHold(6, 0));
        a.view.skin.us = 2500000;
        a.tick(2500000);
        EXPECT_TRUE(a.view.activeHold(7, 1));
        a.view.skin.us = 3500000;
        a.tick(3500000);
        EXPECT_FALSE(a.view.activeHold(7, 1));
        EXPECT_EQ(a.view.held, 128u);
        a.view.skin.us += 80999;
        a.tick(3580999);
        EXPECT_EQ(a.view.held, 128u);
        ++a.view.skin.us;
        a.tick(3581000);
        EXPECT_EQ(a.view.held, 0u);
        a.tick(4000000);
        ASSERT_EQ(a.result().trace.size(), 5u);
        int combo = 0;
        for (auto &hit : a.result().trace) {
            EXPECT_EQ(hit.grade, scoring::Grade::PG);
            EXPECT_EQ(hit.offsetUs, 0);
            EXPECT_EQ(hit.ex, 2 * ++combo);
            int level = t.notes.front().type == bms::Hold::HCN && combo > 1
                            ? 10000
                            : std::min(10000, 2000 + 2080 * combo);
            EXPECT_EQ(std::lround(hit.levels[2] * 100), level);
        }
    }
}

TEST(Autoplay, TrailingMusicAndReset) {
    auto chart = bms::parse("#BPM 120\n#LNMODE 1\n#WAV01 head.wav\n#WAV02 "
                            "end.wav\n#00051:00010002\n#00156:00010002\n#00219:01\n#00401:01\n",
                            0, true);
    play::Timeline t(chart, play::Assist::None, true), manual(chart);
    EXPECT_EQ(t.finishUs, 13000000);
    EXPECT_EQ(manual.finishUs, 9000000);
    auto map = bms::layout(bms::Mode::Normal, 0);
    audio::Song song;
    play::Attempt a(t, song, map);
    std::array<float, 2> out{};
    a.engine.mix(out, 0);
    a.tick(13000999);
    ASSERT_EQ(a.result().trace.size(), 3u);
    EXPECT_EQ(a.result().trace.back().ex, 6);
    EXPECT_FALSE(a.flow.closing);
    a.flow.edge(a.view, settings::Start, true, false, 13000999);
    EXPECT_EQ(a.flow.advance(a.view, 13000999), play::Command::Leave);
    a.tick(13001000);
    EXPECT_TRUE(a.flow.closing);
    EXPECT_EQ(a.view.screen, play::Screen::Game);
    play::Attempt ordinary(manual, song, map);
    ordinary.engine.mix(out, 0);
    EXPECT_EQ(ordinary.view.held, 0u);
    EXPECT_FALSE(ordinary.view.skin.autoplay);
    ordinary.input(0, true, 500000);
    ordinary.tick(600000);
    EXPECT_TRUE(ordinary.view.activeHold(0, 0));
    ordinary.tick(9030000);
    EXPECT_EQ(ordinary.view.screen, play::Screen::Result);
}

TEST(Autoplay, SpeedAndCancel) {
    auto chart = bms::load(directory / "taps.bms", 0, true);
    play::Timeline t(chart, play::Assist::None, true);
    audio::Song song;
    play::Attempt a(t, song, bms::layout(bms::Mode::Normal, 0));
    std::array<float, 96> out{};
    auto key = [&](SDL_Scancode code, bool down = true) {
        SDL_Event e{};
        e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        e.key.scancode = code;
        e.key.down = down;
        return play::dispatch(a, e, 0, 0);
    };
    key(SDL_SCANCODE_4);
    key(SDL_SCANCODE_1);
    a.engine.mix(out, 0);
    key(SDL_SCANCODE_1, false);
    a.engine.mix(out, 1000);
    key(SDL_SCANCODE_2);
    a.engine.mix(out, 2000);
    key(SDL_SCANCODE_2, false);
    key(SDL_SCANCODE_3);
    a.engine.mix(out, 3000);
    a.blur(4000);
    a.engine.mix(out, 4000);
    EXPECT_EQ(a.engine.songTime(800), 200);
    EXPECT_EQ(a.engine.songTime(1000), 250);
    EXPECT_EQ(a.engine.songTime(1500), 1750);
    EXPECT_EQ(a.engine.songTime(2000), 3250);
    EXPECT_EQ(a.engine.songTime(3000), 3750);
    EXPECT_EQ(a.engine.songTime(4000), 5750);
    EXPECT_EQ(a.engine.songTime(5000), 6750);
    EXPECT_EQ(key(a.view.options.keys[settings::Leave]), play::Command::Leave);
    a.flow.edge(a.view, settings::Start, true, false, 0);
    a.flow.edge(a.view, settings::Select, true, false, 0);
    a.flow.advance(a.view, 0);
    EXPECT_EQ(a.flow.advance(a.view, 1000001), play::Command::Leave);
}

TEST(Autoplay, BackgroundAndMine) {
    auto chart =
        bms::parse("#BPM 120\n#00019:01\n#001D1:01\n#00204:01\n#00307:02\n#00406:03\n", 0, true);
    play::Timeline t(chart, play::Assist::None, true);
    EXPECT_EQ(t.finishUs, 11000000);
    audio::Song song;
    play::Attempt a(t, song, bms::layout(bms::Mode::Normal, 0));
    std::array<float, 96> block{};
    a.key(SDL_SCANCODE_4, true, 0);
    a.engine.mix(block, 0);
    a.input(0, true, 666666);
    a.tick(1999999);
    EXPECT_FALSE(t.at(a.view.now, {})[1]);
    a.tick(2000000);
    auto cues = t.at(a.view.now, {});
    ASSERT_TRUE(cues[0]);
    ASSERT_TRUE(cues[1]);
    EXPECT_EQ(cues[0]->id, 1u);
    EXPECT_EQ(cues[1]->id, 2u);
    EXPECT_TRUE(a.result().ticks.empty());
    EXPECT_EQ(a.result().trace.size(), 1u);
    a.view.options.visible = false;
    a.view.options.view.autoBga = true;
    std::mt19937 rng;
    play::RetrySeeds seeds{};
    play::restart(a.view, seeds, play::Command::Play, false, false, rng);
    EXPECT_FALSE(a.view.hidden);
    EXPECT_TRUE(a.view.skin.autoplay);
}

TEST(Autoplay, PlayTimerTracksSongAcrossNegativeOrigins) {
    auto chart = bms::parse("#BPM 120\n#00019:01\n#004D1:ZZ", 0, true);
    play::Timeline t(chart, play::Assist::None, true);
    EXPECT_EQ(t.finishUs, 13000000);
    play::Snapshot s{play::Screen::Game};
    s.skin.autoplay = true;
    s.skin.play = 1000000;
    for (auto [scene, song] :
         {std::pair{11000000, 2500000}, {21000000, 32500000}, {22000000, 33500000}}) {
        s.skin.us = scene;
        s.now = song;
        s.advanceTimers(t);
        EXPECT_EQ(scene - s.skin.play, song);
        EXPECT_TRUE(s.skin.playing());
    }
}

TEST(Reference, LocalTempoFrames) {
    auto root = std::getenv("SEPTONE_PLAY_ROOT");
    if (!root) {
        GTEST_SKIP();
    }
    // Independent constant-tempo clock for a 250 ms STOP and a BPM doubling.
    auto musical = [](int64_t us) {
        return std::min<int64_t>(us, 500000) + std::clamp<int64_t>(us - 750000, 0, 250000) +
               2 * std::max<int64_t>(us - 1000000, 0);
    };
    std::vector<int64_t> times{200000, 300000};
    for (int boundary : {500000, 750000, 1000000}) {
        for (int delta : {-1000, 0, 1000}) {
            times.push_back(boundary + delta);
        }
    }
    for (double bpm : {90., 120.}) {
        std::vector<std::vector<uint32_t>> expected;
        for (int pass : {0, 1, 2}) {
            bool variable = pass == 1;
            auto chart = bms::parse("#BPM 120\n#00059:0101\n#00111:01", 0, true);
            chart.tempo = {{0, bpm}};
            if (variable) {
                chart.tempo.insert(chart.tempo.end(),
                                   {{500000, 0}, {750000, bpm}, {1000000, 2 * bpm}});
            }
            auto time = [&](int64_t us) { return variable ? us : musical(us); };
            chart.times = {{time(480000), time(1200000)}, {time(1150000), std::nullopt}};
            play::Timeline t(chart);
            // Negative control keeps all skin animation but shifts both notes.
            if (pass == 2) {
                for (auto &n : t.notes) {
                    n.startUs += 300000;
                    if (n.endUs) {
                        *n.endUs += 300000;
                    }
                }
            }
            play::Stage stage;
            auto &s = stage.state;
            s.screen = play::Screen::Game;
            s.options.view.fix = 0;
            s.options.view.sudden = false;
            s.skin.ready = 3501000;
            s.skin.play = 4702000;
            size_t frame = 0;
            std::stop_source stop;
            auto step = [&] {
                s.now = time(times.at(frame));
                s.skin.us = 5202000 + times.at(frame);
            };
            step();
            stage.draw(
                stop.get_token(), 0, root, directory, t, bms::layout(bms::Mode::Normal, 0),
                [&](auto pixels, const Selection &skin) {
                    std::vector<uint32_t> lanes;
                    int columns = 0;
                    for (auto &e : skin.items()) {
                        if (e.id != "@lane:lane1" && e.id != "@lane:lane7") {
                            continue;
                        }
                        ++columns;
                        if (!(e.x >= 0 && e.x + e.w <= 1919 && e.y >= 0 && e.y + e.h <= 1080)) {
                            stop.request_stop();
                            FAIL() << "Invalid lane geometry";
                        }
                        int x = std::lround(e.x + e.w / 2);
                        for (int y = int(e.y); y < e.y + e.h; ++y) {
                            lanes.push_back(pixels[(1079 - y) * 1920 + x]);
                        }
                    }
                    EXPECT_EQ(columns, 2);
                    EXPECT_FALSE(lanes.empty());
                    if (pass == 2) {
                        EXPECT_NE(lanes, expected.at(frame));
                    } else if (variable) {
                        EXPECT_TRUE(lanes == expected.at(frame)) << bpm << " at " << times[frame];
                    } else {
                        expected.push_back(lanes);
                    }
                    if (++frame == times.size()) {
                        stop.request_stop();
                    } else {
                        step();
                    }
                },
                {1920, 1080});
            ASSERT_FALSE(stage.failed);
            ASSERT_EQ(frame, times.size());
        }
        EXPECT_NE(expected[0], expected[1]);
    }
}

TEST(Reference, LocalCoverFrames) {
    auto root = std::getenv("SEPTONE_PLAY_ROOT");
    if (!root) {
        GTEST_SKIP();
    }
    for (int height : {720, 1440}) {
        int width = height * 16 / 9;
        double scale = height / 1080.;
        for (int lift : {250, 900}) {
            std::vector<uint32_t> blank;
            for (bool notes : {false, true}) {
                auto chart = bms::parse("#BPM 120\n#00016:01\n#00011:01\n#00059:0101", 0, true);
                play::Timeline t(chart);
                ASSERT_EQ(t.notes.size(), 3u);
                for (auto &n : t.notes) {
                    n.startUs = notes ? 0 : 3000000;
                    if (n.endUs) {
                        n.endUs = n.startUs + 500000;
                    }
                }
                play::Stage stage;
                auto &s = stage.state;
                s.screen = play::Screen::Game;
                s.options.view = {
                    .cover = 300, .lift = lift, .lifted = true, .fix = 0, .speed = 200};
                s.skin.ready = 3501000;
                s.skin.play = 4702000;
                s.now = 0;
                s.skin.us = 5202000;
                std::stop_source stop;
                stage.draw(
                    stop.get_token(), 0, root, directory, t, bms::layout(bms::Mode::Normal, 0),
                    [&](auto pixels, const Selection &skin) {
                        if (s.skin.us++ == 5202000) {
                            return;
                        }

                        stop.request_stop();
                        if (!notes) {
                            blank.assign(pixels.begin(), pixels.end());
                            return;
                        }

                        ASSERT_EQ(blank.size(), pixels.size());
                        int lanes = 0;
                        for (auto &e : skin.items()) {
                            if (e.id != "@lane:lane1" && e.id != "@lane:lane7" &&
                                e.id != "@lane:lane8") {
                                continue;
                            }
                            ++lanes;
                            double line = e.y + e.h * lift / 1000.;
                            auto judge = std::ranges::find(skin.items(), "judgeline", &Element::id);
                            ASSERT_NE(judge, skin.items().end());
                            EXPECT_NEAR(judge->y, line, 1);
                            auto cover = std::ranges::find(skin.items(), "lanecover", &Element::id);
                            ASSERT_NE(cover, skin.items().end());
                            double top = e.y + e.h;
                            EXPECT_NEAR(cover->y, top - (top - line) * (lift == 900 ? 0 : .3), 1);
                            EXPECT_GE(cover->y - line, e.h * .1 - 1);
                            int x = std::lround((e.x + e.w / 2) * scale);
                            ASSERT_GE(x, 0);
                            ASSERT_LT(x, width);
                            int low = height, high = -1;
                            for (int y = 0; y < height; ++y) {
                                auto pos = (height - 1 - y) * width + x;
                                if (blank[pos] != pixels[pos]) {
                                    low = std::min(low, y);
                                    high = y;
                                }
                            }
                            EXPECT_GE(low, line * scale - 1) << e.id;
                            EXPECT_LE(low, (line + judge->h + 3) * scale) << e.id;
                            if (e.id == "@lane:lane7") {
                                auto tail = (line + (e.y + e.h - line) / 2) * scale;
                                EXPECT_GE(high, tail - 1);
                                EXPECT_LT(high, tail + e.h * .1 * scale);
                            } else {
                                EXPECT_GT(high, low);
                                EXPECT_LT(high, (line + e.h * .1) * scale);
                            }
                        }
                        EXPECT_EQ(lanes, 3);
                    },
                    {width, height});
                ASSERT_FALSE(stage.failed);
            }
        }
    }
}

TEST(Reference, LocalCoverFeedback) {
    auto root = std::getenv("SEPTONE_PLAY_ROOT");
    if (!root) {
        GTEST_SKIP();
    }
    play::Timeline t(bms::parse("#BPM 120\n#00019:01", 0, true));
    for (int height : {720, 1440}) {
        int width = height * 16 / 9;
        double scale = height / 1080.;
        play::Stage stage;
        auto &s = stage.state;
        s.screen = play::Screen::Game;
        s.skin.us = 3500000;
        play::Flow flow;
        flow.edge(s, settings::Start, true, false, 0);
        flow.edge(s, settings::Scratch, true, false, 1);
        flow.advance(s, 2);
        std::stop_source stop;
        int frame = 0;
        stage.draw(stop.get_token(), 0, root, directory, t, bms::layout(bms::Mode::Normal, 0),
                   [&](auto pixels, const Selection &) {
                       int green = 0, white = 0;
                       for (int y = int(120 * scale); y < 240 * scale; ++y) {
                           for (int x = int(550 * scale); x < 820 * scale; ++x) {
                               auto color = pixels[y * width + x] & 0xffffff;
                               if (color == 0x65ecda) {
                                   ++green;
                               }
                               if (color == 0xf5f4ff) {
                                   ++white;
                               }
                           }
                       }
                       if (frame < 2) {
                           EXPECT_GT(green, 10);
                           EXPECT_GT(white, 10);
                       } else {
                           EXPECT_EQ(green, 0);
                       }
                       if (++frame == 1) {
                           s.skin.ready = 3501000;
                           s.skin.play = 4702000;
                           s.skin.us = 5202000;
                           s.now = 0;
                       } else if (frame == 2) {
                           flow.release(false);
                           flow.advance(s, 5202001);
                       } else {
                           stop.request_stop();
                       }
                   },
                   {width, height});
        ASSERT_FALSE(stage.failed);
        ASSERT_EQ(frame, 3);
    }
}

TEST(Reference, LocalDisplayTiming) {
    auto root = std::getenv("SEPTONE_PLAY_ROOT");
    if (!root) {
        GTEST_SKIP();
    }
    play::Timeline t(bms::parse("#BPM 120\n#00019:0001", 0, true));
    auto layout = bms::layout(bms::Mode::Normal, 0);
    // Identical scene and song clocks. Only the lane clock moves.
    std::vector<uint32_t> blank;
    for (int display : {0, -100, 0, 100}) {
        bool control = blank.empty();
        t.notes.front().startUs = control ? 4000000 : 1000000;
        play::Stage stage;
        auto &s = stage.state;
        s.screen = play::Screen::Game;
        s.skin.ready = 3501000;
        s.skin.play = 4702000;
        s.skin.us = 5702000;
        s.now = 500000;
        s.options.view = {.sudden = false, .offset = display, .fix = 0, .speed = 100};
        std::stop_source stop;
        stage.draw(stop.get_token(), 0, root, directory, t, layout,
                   [&](auto pixels, const Selection &skin) {
                       stop.request_stop();
                       if (control) {
                           blank.assign(pixels.begin(), pixels.end());
                           return;
                       }

                       auto lane = std::ranges::find(skin.items(), "@lane:lane7", &Element::id);
                       ASSERT_NE(lane, skin.items().end());
                       int x = std::lround(lane->x + lane->w / 2);
                       ASSERT_GE(x, 0);
                       ASSERT_LT(x, 1920);
                       int first = 1080;
                       for (int y = 0; y < 1080; y++) {
                           int pos = (1079 - y) * 1920 + x;
                           if (blank.at(pos) != pixels[pos]) {
                               first = y;
                               break;
                           }
                       }
                       EXPECT_NEAR(first, lane->y + lane->h * (500 - display) / 2000., 2);
                   },
                   {1920, 1080});
        ASSERT_FALSE(stage.failed);
    }
}
