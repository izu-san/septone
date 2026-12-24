#include "score_saves.hpp"
#include "stage.hpp"
#include <fstream>
#include <gtest/gtest.h>

namespace {
namespace fs = std::filesystem;

struct Replay : testing::Test {
    fs::path root = fs::temp_directory_path() / std::to_string(std::random_device{}());
    std::string id = std::string(64, 'a');

    void TearDown() override {
        fs::remove_all(root);
    }
};

TEST_F(Replay, Slots) {
    replay::Data data;
    data.utcSeconds = 1700000000;
    data.view.mode = bms::Mode::RandomEx;
    data.view.assist = play::Assist::Legacy | play::Assist::RemoveMines;
    data.events.push_back({300, 2, true, 1, false, false});
    EXPECT_THROW(replay::load(root, id, 0), std::exception);
    replay::save(root, id, 1, data);
    replay::save(root, id, 3, data);
    auto mask = replay::slots(root, id);
    EXPECT_EQ(replay::next(mask, -1), 1);
    EXPECT_EQ(replay::next(mask, 1), 3);
    EXPECT_EQ(replay::next(mask, 3), 1);
    auto bad = data;
    bad.events.push_back({299, 2, false, 1, false, false});
    EXPECT_THROW(replay::save(root, id, 1, bad), std::exception);
    bad = data;
    bad.view.mode = bms::Mode(10);
    EXPECT_THROW(replay::save(root, id, 1, bad), std::exception);
    bad = data;
    bad.view.assist = play::Assist(128);
    EXPECT_THROW(replay::save(root, id, 1, bad), std::exception);
    EXPECT_EQ(replay::load(root, id, 1).view, data.view);
    std::ifstream stored(replay::path(root, id, 1));
    std::string line;
    for (int i = 0; i < 3; ++i) {
        ASSERT_TRUE(std::getline(stored, line));
    }
    EXPECT_TRUE(line.starts_with("8 500 200 100 1 0 72 "));
    EXPECT_EQ(replay::load(root, id, 1).events, data.events);
    std::ofstream(replay::path(root, id, 1)) << "broken";
    EXPECT_THROW(replay::load(root, id, 1), std::exception);
    EXPECT_EQ(replay::load(root, id, 3).events, data.events);
}

TEST_F(Replay, Restart) {
    auto source = bms::source(fs::path(REFERENCE_DIR) / "charge.bms");
    replay::Data data;
    data.utcSeconds = 1700000000;
    data.placement = 123;
    data.branch = 44;
    data.view.mode = bms::Mode::Random;
    data.view.bottom = 2;
    data.view.shift = 3;
    auto chart = source.decode(data.branch, true);
    auto mapping = play::arrange(chart, bms::Mode::Random, data.placement);
    play::Timeline timeline(chart);
    audio::Song song;
    play::Attempt manual(timeline, song, mapping, data.view);
    std::array<float, 2> pcm{};
    manual.engine.mix(pcm, 0);
    manual.input(mapping[0], true, 500000);
    manual.input(mapping[0], false, 1500000);
    manual.button(settings::Scratch, true, 2500000);
    manual.button(settings::SecondScratch, true, 3500000);
    manual.tick(timeline.finishUs + 30000);
    data.events = manual.recording.events;
    data.counts = manual.view.skin.counts;
    replay::save(root, id, 0, data);
    auto saved = replay::load(root, id, 0);
    EXPECT_EQ(saved.view, data.view);
    auto fresh = source.decode(saved.branch, true);
    auto layout = play::arrange(fresh, saved.view.mode, saved.placement);
    EXPECT_EQ(mapping, layout);
    play::Timeline restored(fresh);
    play::Attempt player(restored, song, layout, saved.view, &saved);
    player.engine.mix(pcm, 0);
    player.input(3, true, 200000);
    for (int i = 0; i < restored.finishUs + 100000; i += 37000) {
        player.tick(i);
    }
    EXPECT_EQ(player.result().trace, manual.result().trace);
    EXPECT_EQ(player.view.skin.counts, saved.counts);
    EXPECT_EQ(player.result().lamp, manual.result().lamp);
    ASSERT_EQ(player.result().ticks.size(), manual.result().ticks.size());
    for (size_t i = 0; i < manual.result().ticks.size(); ++i) {
        auto &a = manual.result().ticks[i];
        auto &b = player.result().ticks[i];
        EXPECT_EQ(a.timeUs, b.timeUs);
        EXPECT_EQ(a.levels, b.levels);
        EXPECT_EQ(a.active, b.active);
        EXPECT_EQ(a.judgments, b.judgments);
    }
    EXPECT_TRUE(player.recording.events.empty());
}

TEST_F(Replay, IntegrityAndFormat) {
    replay::Data data;
    data.utcSeconds = 1;
    data.placement = 16777215;
    data.branch = UINT32_MAX;
    data.choices = {1, 3};
    replay::save(root, id, 0, data);
    auto file = replay::path(root, id, 0);
    auto wrong = std::string(64, 'b');
    fs::copy_file(file, replay::path(root, wrong, 0));
    EXPECT_THROW(replay::load(root, wrong, 0), std::exception);
    std::ifstream in(file);
    std::string bytes(std::istreambuf_iterator<char>(in), {});
    auto body = bytes.substr(65);
    ASSERT_TRUE(body.starts_with("septone-replay "));
    body.replace(0, 14, "septone-3 seven-1");
    std::ofstream(file) << history::sha256(body) << '\n' << body;
    EXPECT_THROW(replay::load(root, id, 0), std::exception);
    std::ofstream(file) << bytes << "x";
    EXPECT_THROW(replay::load(root, id, 0), std::exception);
    replay::save(root, id, 0, data);
    data.placement++;
    EXPECT_THROW(replay::save(root, id, 0, data), std::exception);
    EXPECT_EQ(replay::load(root, id, 0).choices, data.choices);
    fs::create_directory(replay::path(root, id, 1));
    data.placement = 0;
    EXPECT_THROW(replay::save(root, id, 1, data), std::exception);
    fs::remove(replay::path(root, id, 1));
    replay::save(root, id, 1, data);
    EXPECT_EQ(replay::load(root, id, 1).branch, UINT32_MAX);
}

TEST_F(Replay, DecideAndResult) {
    using namespace settings;
    using namespace play;
    LaneView saved{.mode = bms::Mode::Random, .duration = 345, .gauge = 3};
    Snapshot s;
    Flow f;
    for (int key : {Key4, Key6}) {
        f.edge(s, key, true, false, 0);
    }
    EXPECT_EQ(f.replayOptions(s.options.view, saved), ReplayMode::Playback);
    EXPECT_EQ(s.options.view.gauge, 5);
    s.options.view = {};
    f.edge(s, Key3, true, false, 1);
    EXPECT_EQ(f.replayOptions(s.options.view, saved), ReplayMode::Fresh);
    EXPECT_EQ(s.options.view.mode, bms::Mode::Random);
    EXPECT_NE(s.options.view.duration, 345);
    for (int key : {Key2, Key5}) {
        f.edge(s, key, true, false, 2);
    }
    EXPECT_EQ(f.replayOptions(s.options.view, saved), ReplayMode::Pattern);
    EXPECT_EQ(s.options.view.duration, 345);
    EXPECT_EQ(s.options.view.gauge, 2);
    f.begin(10);
    EXPECT_FALSE(f.pressed(Key2) || f.pressed(Key5));
    s.screen = Screen::Result;
    s.skin.playback = true;
    f.timing.input = f.timing.fade = 0;
    f.edge(s, Key7, true, false, 12);
    EXPECT_EQ(f.advance(s, 13), Command::Leave);
    ScoreSaves(root / "history").submit(s, {}, 0);
    EXPECT_FALSE(s.unsaved);
    EXPECT_FALSE(fs::exists(root / "history"));
}

TEST_F(Replay, LateChordAndSpeed) {
    bms::Source source{"#BPM 120\n#RANDOM 2\n#IF "
                       "1\n#00011:00010000\n#ELSE\n#00012:00010000\n#ENDIF\n#"
                       "ENDRANDOM\n#00019:00010000\n",
                       false};
    auto chart = source.decode(91, true);
    ASSERT_FALSE(chart.choices.empty());
    play::Timeline t(chart);
    auto layout = bms::layout(bms::Mode::Normal, 0);
    audio::Song song;
    play::Attempt a(t, song, layout);
    std::array<float, 960> pcm{};
    a.engine.mix(pcm, 0);
    a.tick(520000);
    for (auto &n : t.notes) {
        a.input(n.lane, true, 490000);
    }
    a.blur(505000);
    a.tick(t.finishUs + 30000);
    auto &d = a.recording;
    d.branch = 91;
    d.choices = chart.choices;
    d.utcSeconds = 1;
    ASSERT_EQ(d.events.size(), 4u);
    EXPECT_EQ(d.events[0].timeUs, 500001);
    EXPECT_EQ(d.events[1].timeUs, 500001);
    EXPECT_TRUE(d.events[2].silent);
    replay::save(root, id, 0, d);
    auto saved = replay::load(root, id, 0);
    auto fresh = source.decode(saved.branch, true);
    ASSERT_EQ(fresh.choices, saved.choices);
    play::Timeline rebuilt(fresh);
    play::Attempt b(rebuilt, song, layout, saved.view, &saved);
    for (int us = 0; us < 12000000 && !b.flow.closing; us += 10000) {
        if (us == 100000) {
            b.key(SDL_SCANCODE_1, true, us);
        }
        if (us == 300000) {
            b.blur(us);
        }
        if (us == 400000) {
            b.key(SDL_SCANCODE_4, true, us);
        }
        b.engine.mix(pcm, us);
        b.tick(us);
    }
    EXPECT_TRUE(b.flow.closing);
    EXPECT_LT(b.view.now, t.finishUs + 60000);
    EXPECT_EQ(a.result().trace, b.result().trace);
    EXPECT_EQ(a.view.skin.counts, b.view.skin.counts);
}
} // namespace

TEST(ReplayInput, TimersAndDigitRelease) {
    auto chart = bms::load(fs::path(REFERENCE_DIR) / "charge.bms", 0, true);
    play::Timeline t(chart);
    replay::Data data;
    data.events = {{500000, 0, true, 1, false, false}};
    audio::Song song;
    play::Attempt player(t, song, bms::layout(bms::Mode::Normal, 0), {}, &data);
    std::array<float, 2> pcm{};
    player.engine.mix(pcm, 1000000);
    player.view.skin.us = 2500000;
    player.tick(1500000);
    EXPECT_EQ(player.view.skin.presses[0], 2500001);
    player.view.options.keys[settings::Start] = SDL_SCANCODE_1;
    player.flow.edge(player.view, settings::Start, true, false, 1500000);
    player.view.screen = play::Screen::Result;
    SDL_Event e{};
    e.type = SDL_EVENT_KEY_UP;
    e.key.scancode = SDL_SCANCODE_1;
    play::dispatch(player, e, 0, 1600000);
    EXPECT_FALSE(player.flow.pressed(settings::Start));
}

TEST(ReplayInput, PresentedButtons) {
    play::Stage stage;
    stage.buttons = {{{0, 0, .5f, .5f}, 19}, {{.25f, .25f, .5f, .5f}, 318}};
    EXPECT_EQ(stage.replayButton(0, 0), 0);
    EXPECT_EQ(stage.replayButton(.25f, .25f), 3);
    EXPECT_EQ(stage.replayButton(.8f, .9f), -1);
    stage.buttons.push_back({{0, 0, 1, 1}, 42});
    EXPECT_EQ(stage.replayButton(.25f, .25f), -1);
}

TEST_F(Replay, DisplayTiming) {
    auto chart = bms::source(fs::path(REFERENCE_DIR) / "charge.bms").decode(0, true);
    play::Timeline t(chart);
    audio::Song song;
    auto layout = bms::layout(bms::Mode::Normal, 0);
    for (int ms : {-500, -30, 0, 30, 500}) {
        play::Attempt a(t, song, layout, {.offset = -ms});
        a.engine.mix({}, 0);
        a.tick(500000);
        a.input(0, true, 500000);
        a.input(0, false, 1500000);
        a.button(settings::Scratch, true, 2500000);
        a.button(settings::SecondScratch, true, 3500000);
        a.tick(t.finishUs + 30000);
        ASSERT_GE(a.result().trace.size(), 4u);
        for (int i = 0; i < 4; i++) {
            EXPECT_EQ(a.result().trace[i].offsetUs, 0);
            EXPECT_EQ(a.result().trace[i].grade, scoring::Grade::PG);
        }
        a.recording.utcSeconds = 1;
        replay::save(root, id, 0, a.recording);
        auto saved = replay::load(root, id, 0);
        EXPECT_EQ(saved.events.front().timeUs, 500000);
        play::Attempt b(t, song, layout, saved.view, &saved);
        b.engine.mix({}, 0);
        for (int us = 0; us < t.finishUs + 100000; us += 37000) {
            b.tick(us);
        }
        EXPECT_EQ(a.result().trace, b.result().trace);
    }
}

TEST_F(Replay, TimingWatermark) {
    play::Timeline t(bms::parse("#BPM 120\n#00019:0001", 0, true));
    audio::Song song;
    auto layout = bms::layout(bms::Mode::Normal, 0);
    for (int delta : {-1, 0, 1}) {
        int w = 1000000;
        play::Attempt a(t, song, layout);
        a.engine.mix({}, 0);
        a.tick(w + 20000);
        a.input(6, true, w + delta);
        a.tick(t.finishUs + 30000);
        EXPECT_EQ(a.view.loss, delta <= 0);
        ASSERT_EQ(a.result().trace.size(), 1u);
        EXPECT_EQ(a.result().trace.front().offsetUs, -1);
        play::Attempt b(t, song, layout, {}, &a.recording);
        b.engine.mix({}, 0);
        b.tick(t.finishUs + 30000);
        EXPECT_EQ(a.result().trace, b.result().trace);
    }
}

TEST(ReplayInput, EventClocks) {
    play::Timeline timeline(
        bms::parse("#BPM 120\n#00011:00010000\n#000D1:0001\n#00119:01", 0, true));
    audio::Song song;
    std::array<float, 2> key{.5f, 0}, mine{0, .25f};
    song.keys[0][500000].push_back(key);
    song.mines[0][1000000].push_back(mine);
    replay::Data data;
    data.events.push_back({500001, 0, true, 1});
    play::Attempt a(timeline, song, bms::layout(bms::Mode::Normal, 0), {}, &data);
    a.engine.mix({}, 0);
    a.tick(500000);
    EXPECT_EQ(a.view.held, 0u);
    a.view.skin.us = 3000000;
    a.tick(500001);
    EXPECT_EQ(a.view.skin.presses[0], 3000001);
    a.tick(1020000);
    ASSERT_EQ(a.result().trace.size(), 1u);
    EXPECT_EQ(a.result().trace.front().offsetUs, -1);
    a.tick(timeline.finishUs + 30000);
    ASSERT_EQ(a.result().trace.size(), 2u);
    EXPECT_EQ(a.view.miss, a.result().trace.back().timeUs);
    std::vector<float> pcm(2 * 48000 * 2);
    a.engine.mix(pcm, 0);
    EXPECT_EQ(pcm[2 * audio::frame(500001)], .5f);
    EXPECT_EQ(pcm[2 * audio::frame(1000000) + 1], .25f);
}

TEST_F(Replay, CurrentLayout) {
    replay::Data data;
    data.utcSeconds = 1234;
    data.placement = 51;
    data.branch = 123;
    data.view.bottom = 2;
    replay::save(root, id, 0, data);
    std::ifstream file(replay::path(root, id, 0));
    std::string line;
    std::getline(file, line);
    std::getline(file, line);
    EXPECT_EQ(line, "septone-replay " + id + " 1234 51 123");
    auto loaded = replay::load(root, id, 0);
    EXPECT_EQ(loaded.utcSeconds, data.utcSeconds);
    EXPECT_EQ(loaded.placement, data.placement);
    EXPECT_EQ(loaded.branch, data.branch);
    EXPECT_EQ(loaded.view, data.view);
}
