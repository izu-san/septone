#include "audio.hpp"
#include "menu.hpp"
#include "preview_renderer.hpp"
#include "prism.hpp"
#include "result_graph.hpp"
#include "rival_menu.hpp"
#include "selection.hpp"
#include "sounds.hpp"
#include "score_saves.hpp"
#include "stage.hpp"
#include "video.hpp"
#include <algorithm>
#include <cairo.h>
#include <cmath>
#include <format>
#include <fstream>
#include <gtest/gtest.h>
#include <semaphore>
#include <sqlite3.h>
#include <unistd.h>
using namespace play;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {
Image waitFor(Video &video, Cue cue, const Timeline &t, const fs::path &dir, bool layer,
              int64_t delta = 0, Image previous = {}) {
    for (int i = 0; i < 300; i++) {
        auto im = video.sample(cue, cue.timeUs + delta, t, dir, layer);
        if (im && im != previous && im->timeUs >= delta - 60000) {
            return im;
        }

        std::this_thread::sleep_for(5ms);
    }
    return {};
}

TEST(Stage, DecodeAndReset) {
    char name[] = "/tmp/septone-XXXXXX";
    ASSERT_TRUE(mkdtemp(name));
    fs::path dir = name;
    // Two pixels, black and red, uncompressed 24-bit BMP.
    unsigned char bmp[62] = {'B', 'M', 62};
    bmp[10] = 54;
    bmp[14] = 40;
    bmp[18] = 2;
    bmp[22] = 1;
    bmp[26] = 1;
    bmp[28] = 24;
    bmp[59] = 255;
    std::ofstream(dir / "test.bmp", std::ios::binary)
        .write(reinterpret_cast<char *>(bmp), sizeof bmp);
    std::ofstream(dir / "bad.bmp") << "broken";
    Timeline t(bms::parse("#BPM 120\n#BMP01 test.bmp\n#BMP02 bad.bmp\n#00019:01\n", 0, true));
    Video video;
    fs::create_directory_symlink(dir, dir / "alias");
    auto im =
        waitFor(video, {0, 1}, t, (dir / "alias").lexically_relative(fs::current_path()), true);
    ASSERT_TRUE(im);
    EXPECT_EQ(im->data[0], 0u);
    EXPECT_EQ(im->data[1], 0xffff0000);
    EXPECT_FALSE(video.sample(Cue{200, 2}, 200, t, dir, true));
    std::this_thread::sleep_for(50ms);
    EXPECT_FALSE(video.sample(Cue{200, 2}, 200, t, dir, true));
    auto next = waitFor(video, {500, 1}, t, dir, false);
    ASSERT_TRUE(next);
    EXPECT_EQ(next->data[0], 0xff000000);
    EXPECT_FALSE(video.sample({}, 0, t, dir, false));
    fs::remove_all(dir);
}

TEST(Stage, LocalDecide) {
    auto path = std::getenv("SEPTONE_PLAY_CHART"), root = std::getenv("SEPTONE_PLAY_ROOT");
    if (!path || !root) {
        GTEST_SKIP();
    }
    auto chart = bms::source(path).decode(0, true);
    auto dir = fs::path(path).parent_path();
    Timeline timeline(chart);
    Stage stage;
    skins::Set daily{{"", "", root}};
    stage.configured = &daily;
    stage.decided.emplace(chart, false);
    stage.decided->loadStage(chart, dir);
    stage.decided->tableLabel = "7Table";
    const auto &song = *stage.decided;
    std::stop_source stop;
    stage.state.skin = {.us = 2000000, .inputStart = 701000};
    int count = 0;
    stage.draw(stop.get_token(), 0, root, dir, timeline, bms::layout(bms::Mode::Normal, 0),
               [&](auto, const Selection &skin) {
                   auto check = [&](std::string id, const std::string &expected) {
                       auto it = std::ranges::find(skin.items(), id, &Element::id);
                       EXPECT_EQ(it != skin.items().end(), !expected.empty());
                       if (it != skin.items().end()) {
                           EXPECT_TRUE(it->text == expected);
                       }
                   };
                   check("title", song.title + (song.subtitle.empty() ? "" : " " + song.subtitle));
                   check("genre", song.genre);
                   check("artist", song.artist);
                   check("tablename&tablelevel", song.tableLabel);
                   EXPECT_EQ(skin.visible("-100"), bool(song.stage));
                   ++count;
                   stop.request_stop();
               },
               {2560, 1440});
    EXPECT_FALSE(stage.failed);
    EXPECT_EQ(count, 1);
}

TEST(Stage, LocalPlayback) {
    auto path = std::getenv("SEPTONE_PLAY_CHART"), root = std::getenv("SEPTONE_PLAY_ROOT");
    if (!path || !root) {
        GTEST_SKIP();
    }
    auto dir = fs::path(path).parent_path();
    auto digest = std::getenv("SEPTONE_PLAY_DIGEST");
    std::optional<history::Match> opponent, firstRival;
    ConfirmedChart selected{path, digest ? digest : ""};
    if (digest) {
        char temp[] = "/tmp/septone-XXXXXX";
        ASSERT_TRUE(mkdtemp(temp));
        auto tables = fs::path(temp) / "tables.tsv";
        std::string encoded;
        for (unsigned char ch : std::string(path)) {
            encoded += std::format("{:02x}", ch);
        }
        std::ofstream(tables) << "Table\t1\tChart\t" << digest << "\t" << encoded << "\n";
        Selection selection(fs::path(root) / "Luxe_Flat/music_select.luaskin", tables);
        selection.open();
        selection.open();
        selection.open();
        ASSERT_TRUE(selection.confirmed());
        ASSERT_EQ(selection.confirmed()->path, path);
        ASSERT_EQ(selection.confirmed()->digest, digest);
        selected = *selection.confirmed();
        selection.record.details.emplace(bms::source(path).decode(0, true));
        // Distinct targets even for charts without scratches or holds.
        std::ofstream(fs::path(temp) / "rivals.conf")
            << "65\nPulse 1 0 0\nSpin -10 0 0\nHold 10 0 0\n";
        rivals::Menu rivals(fs::path(temp) / "scores", tables);
        for (int i = 0; i < 500; i++) {
            rivals.update(selection, {});
            if (selection.rivalsAvailable) {
                break;
            }

            std::this_thread::sleep_for(2ms);
        }
        ASSERT_TRUE(selection.rivalsAvailable);
        selection.sample({.us = 1000000});
        EXPECT_TRUE(selection.visible("network_off"));
        EXPECT_FALSE(selection.visible("network_on"));
        ASSERT_TRUE(selection.visible("rival_name_panel"));
        EXPECT_TRUE(selection.visible("default_rivaldata_rivalselect"));
        auto click = [&](int x) {
            int event = selection.click(x, 1020);
            EXPECT_EQ(event, x < 1417 ? -79 : 79);
            rivals.select(event > 0 ? 1 : -1);
            rivals.update(selection, {});
            selection.sample({.us = 1010000});
        };
        click(1500);
        for (int i = 0; i < 500 && !selection.rival; ++i) {
            rivals.update(selection, {});
            std::this_thread::sleep_for(2ms);
        }
        ASSERT_TRUE(selection.rival) << rivals.lines[2] << rivals.lines[3];
        EXPECT_EQ(selection.rival->name, "Pulse");
        selection.sample({.us = 1020000});
        EXPECT_TRUE(selection.visible("default_rivaldata_rivalname"));
        EXPECT_TRUE(selection.visible("rivaldata_score_count"));
        EXPECT_FALSE(selection.visible("rivaldata_miss_count"));
        EXPECT_FALSE(selection.visible("rival_state_clear"));
        EXPECT_FALSE(selection.visible("rivaldata_diff_score_count"));
        click(1320);
        EXPECT_FALSE(rivals.enabled());
        click(1500);
        click(1500);
        rivals.press(7, false);
        for (int i = 0; i < 500; i++) {
            rivals.update(selection, {});
            if (selection.rival) {
                break;
            }

            std::this_thread::sleep_for(2ms);
        }
        selection.sample({.us = 1100000}, 1);
        EXPECT_FALSE(selection.visible("default_optionpanel_target_10"));
        auto label = [&](int n) {
            auto it = std::ranges::find(
                selection.items(), "default_optionpanel_target_" + std::to_string(n), &Element::id);
            return it == selection.items().end() ? std::string{} : it->text;
        };
        selection.sample({.us = 1400000}, 1);
        EXPECT_EQ(label(10), "MAX");
        selection.target.turn(-1, true);
        selection.sample({.us = 1410000}, 1);
        EXPECT_EQ(label(10), "RANK MAX-");
        for (int i = 0; i < 3; i++) {
            selection.target.turn(1, true);
        }
        selection.sample({.us = 1420000}, 1);
        EXPECT_EQ(label(9), "NEXT RANK");
        EXPECT_EQ(label(10), "RIVAL Spin");
        EXPECT_EQ(label(11), "RANK A-");
        selection.sample({.us = 1500000});
        EXPECT_TRUE(label(10).empty());
        selection.sample({.us = 1600000}, 1);
        selection.sample({.us = 1910000}, 1);
        EXPECT_EQ(label(10), "RIVAL Spin");
        selection.sample({.us = 1950000});
        selection.sample({.us = 2500000});
        for (SDL_Point size : {SDL_Point{960, 540}, SDL_Point{2560, 1440}, SDL_Point{1024, 768}}) {
            settings::Frame frame(SDL_CreateSurface(size.x, size.y, SDL_PIXELFORMAT_XRGB8888),
                                  SDL_DestroySurface);
            ASSERT_TRUE(frame);
            PreviewRenderer renderer(*frame);
            std::string title;
            history::Lines lines;
            ASSERT_TRUE(rivals.overlay(title, lines));
            ASSERT_TRUE(renderer.present(selection, lines, title, {}, true));
            auto pixels = static_cast<uint32_t *>(frame->pixels);
            int top = size.y == 768 ? 96 : 0;
            if (top) {
                EXPECT_EQ(pixels[2] & 0xffffff, 0u);
                EXPECT_EQ(pixels[(size.y - 1) * size.x + 2] & 0xffffff, 0u);
            }
            EXPECT_EQ(pixels[top * size.x + 2] & 0xffffff, prism::panel);
            rivals.dismiss();
            EXPECT_FALSE(rivals.overlay(title, lines));
            ASSERT_TRUE(renderer.present(selection, lines, title));
            EXPECT_NE(pixels[top * size.x + 2] & 0xffffff, prism::panel);
            rivals.press(7, false);
        }
        auto fixed =
            rivals.confirm(selection.target, history::identity(bms::source(path).bytes, digest),
                           bms::source(path).decode(0, true), {});
        ASSERT_TRUE(selection.rival);
        ASSERT_EQ(fixed.size(), 1);
        opponent = fixed.front();
        EXPECT_EQ(opponent->target, selection.rival->target);
        EXPECT_EQ(opponent->name, "Spin");
        EXPECT_TRUE(rivals.lines[1].contains("Provisional"));
        click(1500);
        click(1500);
        EXPECT_FALSE(rivals.editorOpen());
        for (int i = 0; i < 500 && !selection.rival; ++i) {
            rivals.update(selection, {});
            std::this_thread::sleep_for(2ms);
        }
        ASSERT_TRUE(selection.rival);
        selection.sample({.us = 2600000}, 1);
        EXPECT_TRUE(label(10).empty());
        selection.sample({.us = 3000000}, 1);
        EXPECT_EQ(label(10), "RIVAL ROTATE");
        auto rotation =
            rivals.confirm(selection.target, history::identity(bms::source(path).bytes, digest),
                           bms::source(path).decode(0, true), {});
        ASSERT_EQ(rotation.size(), 3);
        firstRival = rotation.front();
        EXPECT_EQ(firstRival->target, selection.rival->target);
        opponent = rotation.back();
        rivals.update(selection, {.assist = play::Assist::WidenJudgment});
        EXPECT_FALSE(selection.rival);
        fs::remove_all(temp);
    }
    const auto source = bms::source(selected.path);
    const auto id = digest ? history::identity(source.bytes, selected.digest) : std::string{};
    auto chart = source.decode(0, true);
    Timeline t(chart);
    auto song = audio::prepare(chart, dir);
    settings::Options options;
    options.keys[settings::Scratch] = SDL_SCANCODE_SPACE;
    options.keys[settings::Open] = SDL_SCANCODE_O;
    options.volume = 50;
    applyVolume(song, options.volume);
    auto mapping = bms::layout(bms::Mode::Random, 42);
    Attempt live(t, song, mapping);
    live.view.mode = bms::Mode::Random;
    std::array<float, 960> samples;
    size_t audible = 0;
    for (int64_t us = 0; us < t.finishUs; us += 10000) {
        live.engine.mix(samples, us);
        live.tick(us);
        audible += std::ranges::any_of(samples, [](float f) { return f != 0; });
    }
    std::fprintf(stderr, "blocks=%zu warnings=%zu\n", audible, song.warnings.size());
    live.tick(t.finishUs + 30000);
    ASSERT_EQ(live.view.screen, Screen::Result);
    EXPECT_EQ(live.result().trace.size(), t.judgments);
    for (int i = 0; i < 3; i++) {
        if (t.tracks[i].empty()) {
            continue;
        }

        Video video;
        auto cue = t.tracks[i].front();
        auto im = waitFor(video, cue, t, dir, i == 1);
        std::fprintf(stderr, "track %d cues %zu decoded %d\n", i, t.tracks[i].size(), bool(im));
        if (std::getenv("SEPTONE_MISSING")) {
            EXPECT_FALSE(im);
        } else {
            EXPECT_TRUE(im);
        }
        if (i == 0 && std::getenv("SEPTONE_MOVIE")) {
            ASSERT_TRUE(im);
            auto next = waitFor(video, cue, t, dir, false, 5000000, im);
            ASSERT_TRUE(next);
            EXPECT_NE(im->data, next->data);
        }
    }
    history::Lines records{};
    ResultScores scores;
    if (digest) {
        auto attempt =
            history::finish(id, 0, bms::Mode::Random, mapping, false, live.result(), t.rules);
        char name[] = "/tmp/septone-XXXXXX";
        ASSERT_TRUE(mkdtemp(name));
        auto db = fs::path(name) / "history";
        auto prior = history::save(db, attempt);
        history::saveMatch(db, attempt, *opponent);
        rivals::Generation updated(db, {}, 80, {{"Changed", 10}});
        EXPECT_EQ(history::lastMatch(db, id), opponent->report(attempt.ex));
        EXPECT_FALSE(prior.previous);
        EXPECT_FALSE(history::save(db, attempt).previous);
        auto summary = history::read(db, id);
        ASSERT_TRUE(summary.previous);
        EXPECT_EQ(*summary.previous, attempt);
        EXPECT_EQ(summary.previous->bp, t.judgments);
        EXPECT_TRUE(summary.heading().contains(t.rules.label()));
        Selection first(fs::path(root) / "WMII_FHD/result/result.luaskin", {},
                        {attempt.ex, attempt.bp});
        first.sample({.us = 2000000});
        EXPECT_TRUE(first.visible("whiteBar"));
        EXPECT_FALSE(first.visible("best_miss"));
        play::Snapshot replay{Screen::Result};
        ScoreSaves saves(db);
        auto second =
            history::finish(id, 0, bms::Mode::Random, mapping, false, live.result(), t.rules);
        sqlite3 *lock;
        ASSERT_EQ(sqlite3_open(db.c_str(), &lock), SQLITE_OK);
        ASSERT_EQ(sqlite3_exec(lock, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr), SQLITE_OK);
        saves.submit(replay, second, 0);
        sqlite3_close(lock);
        ASSERT_TRUE(replay.unsaved);
        ScoreStage resultStage(saves, Screen::Result, false, false, false);
        resultStage.poll(replay, 2000);
        ASSERT_FALSE(replay.unsaved);
        EXPECT_EQ(history::read(db, id).previous, second);
        EXPECT_EQ(history::read(db, id).plays, 2);
        records = replay.records;
        scores = replay.scores;
        Selection result(fs::path(root) / "WMII_FHD/result/result.luaskin", {}, scores);
        result.sample({.us = 2000000});
        EXPECT_FALSE(result.visible("whiteBar"));
        for (auto field : {"now_exscore", "best_exscore", "best_miss", "now_miss"}) {
            EXPECT_TRUE(result.visible(field)) << field;
        }
        fs::remove_all(name);
    }
    for (auto screen : {Screen::Decide, Screen::Game, Screen::Result}) {
        Stage stage;
        skins::Set daily{{"", "", root}};
        stage.configured = &daily;
        if (screen == Screen::Result) {
            stage.state = live.view;
        }
        stage.state.options = options;
        stage.state.mode = bms::Mode::Random;
        if (screen != Screen::Result) {
            // Check visible content after the incoming black fade at time zero.
            stage.decided.emplace(chart, false);
            stage.decided->loadStage(chart, dir);
            stage.state.skin.us = 2000000;
            if (screen == Screen::Decide) {
                stage.state.skin.inputStart = 701000;
            }
        }
        stage.state.screen = screen;
        stage.state.rival = screen == Screen::Game ? firstRival : opponent;
        stage.state.records = records;
        stage.state.scores = scores;
        if (screen == Screen::Game && opponent) {
            stage.state.skin.counts[4] = t.judgments / 2;
        }
        if (screen == Screen::Result) {
            stage.state.skin.us = 2000000;
        }
        stage.state.bp = t.judgments;
        stage.state.now = t.tracks[0].empty() ? 0 : t.tracks[0].front().timeUs + 100000;
        stage.state.miss = stage.state.now;
        std::stop_source stop;
        int count = 0;
        stage.draw(stop.get_token(), 0, root, dir, t, mapping,
                   [&](auto pixels, const Selection &skin) {
                       EXPECT_EQ(pixels.size(), 2560 * 1440);
                       if (screen != Screen::Decide) {
                           EXPECT_NE(pixels[100 * 2560 + 2555] & 0xffffff, prism::panel);
                       }
                       if (!count && screen == Screen::Game && firstRival) {
                           EXPECT_EQ(skin.rival.value_or(history::Match{}).name, firstRival->name);
                           stage.state.rival = opponent;
                       }
                       if (count == 1 && opponent && screen != Screen::Decide) {
                           const bool play = screen == Screen::Game;
                           auto field = [&](const char *id, std::string expected) {
                               auto it =
                                   std::ranges::find(*skin.trace, id, &Selection::Dispatch::id);
                               ASSERT_NE(it, skin.trace->end()) << id;
                               EXPECT_EQ(it->value, expected) << id;
                               EXPECT_EQ(it->rgba[3], 255) << id;
                           };
                           const int target = opponent->target;
                           field(play ? "rival" : "targetName", opponent->name);
                           field(play ? "score-target" : "target_exscore", std::to_string(target));
                           if (play) {
                               ASSERT_GT(t.judgments, 0);
                               int pace = int(target * (t.judgments / 2) / t.judgments);
                               field("graphvalue-targetdiff", std::to_string(-pace));
                               auto height = [&](const char *id, int ex) {
                                   auto it = std::ranges::find(skin.items(), id, &Element::id);
                                   if (!ex) {
                                       EXPECT_EQ(it, skin.items().end());
                                       return;
                                   }

                                   ASSERT_NE(it, skin.items().end()) << id;
                                   EXPECT_NEAR(it->h, 561. * ex / (2 * t.judgments), .01);
                               };
                               height("graph-target", pace);
                               height("graph-target-final", target);
                           } else {
                               field("diff_target", std::to_string(scores.ex - target));
                           }
                       }
                       EXPECT_TRUE(
                           std::ranges::any_of(pixels, [](auto v) { return (v & 0xffffff) != 0; }));
                       if (++count == 12) {
                           stop.request_stop();
                       }
                   },
                   {2560, 1440});
        EXPECT_FALSE(stage.failed);
        EXPECT_EQ(count, 12);
        if (screen == Screen::Decide) {
            EXPECT_EQ(stage.timing.scene, 3000000);
        }
        if (screen == Screen::Game) {
            EXPECT_EQ(stage.timing.load, 3500000);
        }
        if (screen == Screen::Result) {
            EXPECT_EQ(stage.timing.scene, 3600000000LL);
        }
    }
}
} // namespace

TEST(Stage, GaugeFloor) {
    Timeline t(bms::parse("#BPM 120\n#00019:01\n", 0, true));
    audio::Song song;
    settings::LaneView v{.gauge = 2, .shift = 4};
    bool visible = true;
    for (int floor : {2, 1, 0}) {
        settings::optionEvent(v, visible, -341);
        ASSERT_EQ(v.bottom, floor);
        Attempt a(t, song, bms::layout(bms::Mode::Normal, 0), v);
        std::array<float, 2> pcm{};
        a.engine.mix(pcm, 0);
        a.tick(t.finishUs + 30000);
        ASSERT_FALSE(a.result().trace.empty());
        EXPECT_EQ(int(a.result().trace.back().active), floor);
    }
    settings::optionEvent(v, visible, 341);
    EXPECT_EQ(v.bottom, 1);
}

TEST(Stage, Retry) {
    Timeline timeline(bms::parse("#BPM 120\n#00019:01\n", 0, true));
    auto layout = bms::layout(bms::Mode::Random, 123);
    audio::Song song;
    std::array<float, 4> sound{.5, .5, .25, .25};
    song.keys[6][0].push_back(sound);
    std::array<float, 2> output{};
    for (int i = 0; i < 2; i++) {
        Attempt a(timeline, song, layout);
        a.engine.mix(output, 0);
        EXPECT_EQ(output[0], 0);
        EXPECT_EQ(a.view.held, 0u);
        EXPECT_FALSE(a.view.last);
        EXPECT_FALSE(a.view.miss);
        EXPECT_EQ(a.view.now, -1);
        a.input(layout[6], true, 0);
        a.engine.mix(output, 21);
        EXPECT_EQ(output[0], .5);
        a.tick(50000);
        ASSERT_TRUE(a.view.last);
        EXPECT_EQ(a.view.last->ex, 2);
        EXPECT_EQ(a.view.last->levels[2], 100);
        EXPECT_NE(a.view.held, 0u);
        a.tick(timeline.finishUs + 30000);
        EXPECT_EQ(a.view.screen, Screen::Result);
        EXPECT_EQ(a.view.lamp, scoring::Lamp::Max);
    }
    Attempt a(timeline, song, layout);
    a.engine.mix(output, 0);
    a.tick(230000);
    EXPECT_FALSE(a.view.last);
    a.tick(230001);
    EXPECT_EQ(a.view.miss, 210001);
    a.input(layout[6], true, 210000);
    EXPECT_TRUE(a.view.loss);
}

TEST(Stage, SceneAndResultTiming) {
    using namespace settings;
    Flow flow;
    Snapshot view;
    flow.timing = {700000, 3000000, 500000};
    flow.begin(0);
    EXPECT_EQ(flow.advance(view, 3500000), Command::None);
    EXPECT_EQ(flow.advance(view, 4000999), Command::None);
    EXPECT_EQ(flow.advance(view, 4001000), Command::Play);
    flow.begin(0);
    flow.edge(view, Key1, true, true, 100);
    EXPECT_EQ(flow.advance(view, 700000), Command::None);
    EXPECT_EQ(flow.advance(view, 700001), Command::None);
    EXPECT_EQ(flow.advance(view, 701000), Command::None);
    EXPECT_EQ(flow.advance(view, 1202000), Command::Play);
    flow.timing = {500000, 4000000, 1000000};
    flow.begin(0);
    view = Snapshot{Screen::Result};
    EXPECT_EQ(flow.advance(view, 5000001), Command::Leave);
    for (int mode : {0, 1, 2}) {
        for (int key : {Key1, Key5, Key7}) {
            view = Snapshot{Screen::Result, bms::Mode(mode)};
            flow.begin(0);
            flow.edge(view, key, true, false, 499999);
            EXPECT_EQ(flow.advance(view, 500000), Command::None);
            flow.edge(view, key, false, false, 500000);
            flow.edge(view, key, true, false, 600000);
            EXPECT_EQ(flow.advance(view, 1599999), Command::None);
            EXPECT_EQ(flow.advance(view, 1600001), key == Key5   ? Command::Reroll
                                                   : key == Key7 ? Command::Retry
                                                                 : Command::Leave);
            flow.edge(view, key, false, false, 1600001);
            EXPECT_EQ(flow.advance(view, 1600002), Command::Leave);
        }
    }
}

TEST(Stage, AudioOverflowKeepsScoreEdges) {
    Timeline t(bms::parse("#BPM 120\n#00059:0101\n", 0, true));
    audio::Song song;
    std::array<float, 2> clip{.5, .5}, output{};
    song.keys[6][0].push_back(clip);
    Attempt a(t, song, bms::layout(bms::Mode::Normal, 0));
    a.engine.mix(output, 0);
    a.input(6, true, 0);
    a.input(6, false, 50000, true);
    a.tick(100000);
    ASSERT_TRUE(a.view.last);
    EXPECT_EQ(a.view.last->grade, scoring::Grade::Bad);
    EXPECT_EQ(a.view.held, 0);
    EXPECT_EQ(a.view.miss, 50000);
    for (int i = 0; i < 300; i++) {
        a.input(6, true, 100000 + 2 * i);
        a.input(6, false, 100001 + 2 * i);
    }
    a.tick(t.finishUs + 30000);
    EXPECT_TRUE(a.view.loss);
    EXPECT_EQ(a.view.held, 0);
    EXPECT_EQ(a.view.screen, Screen::Result);
}

TEST(Stage, StalledRendererPreservesMixAndJudgment) {
    char name[] = "/tmp/septone-XXXXXX";
    ASSERT_TRUE(mkdtemp(name));
    fs::path root = name, dir = root / "WMII_FHD/play";
    fs::create_directories(dir);
    std::ofstream(dir / "play7ac.luaskin") << R"(
 local lanes={}
 for i=1,8 do lanes[i]={x=i*80,y=200,w=80,h=800} end
 return {type=0,w=1920,h=1080,note={dst=lanes},destination={}}
 )";
    Timeline t(bms::parse("#BPM 120\n#00019:01\n", 0, true));
    auto mapping = bms::layout(bms::Mode::Normal, 0);
    audio::Song song;
    std::array<float, 2> clip{.5, .5}, samples{};
    song.keys[6][0].push_back(clip);
    Attempt attempt(t, song, mapping);
    Attempt control(t, song, mapping);
    std::array<float, 2> expected{};
    control.engine.mix(expected, 0);
    control.input(mapping[6], true, 21);
    control.engine.mix(expected, 21);
    control.tick(50000);
    Stage stage;
    stage.state = attempt.view;
    std::binary_semaphore entered(0), resume(0);
    std::stop_source stop;
    std::jthread worker([&] {
        stage.draw(stop.get_token(), 0, root, dir, t, mapping,
                   [&](auto, const Selection &) {
                       entered.release();
                       EXPECT_TRUE(resume.try_acquire_for(5s));
                       stop.request_stop();
                   },
                   {2560, 1440});
    });
    bool stalled = entered.try_acquire_for(5s);
    EXPECT_TRUE(stalled);
    if (stalled) {
        std::unique_lock lock(stage.mutex, std::try_to_lock);
        EXPECT_TRUE(lock.owns_lock());
        audio::Sounds sounds;
        sounds.pcm[audio::Ready] = {1, 1};
        attempt.flow.sounds = &sounds;
        attempt.flow.begin(0);
        attempt.flow.timing.load = 3500000;
        attempt.flow.advance(attempt.view, 3501000);
        sounds.mix(samples, 3501000);
        EXPECT_EQ(samples[0], .5);
        attempt.engine.mix(samples, 0);
        attempt.input(mapping[6], true, 21);
        attempt.engine.mix(samples, 21);
        EXPECT_EQ(samples[0], .5);
        attempt.tick(50000);
        EXPECT_EQ(samples, expected);
        EXPECT_EQ(attempt.result().trace, control.result().trace);
        EXPECT_TRUE(attempt.view.last);
        if (attempt.view.last) {
            EXPECT_EQ(attempt.view.last->timeUs, 21);
            EXPECT_EQ(attempt.view.last->ex, 2);
        }
        if (lock) {
            stage.state = attempt.view;
        }
    }
    stop.request_stop();
    resume.release();
    worker.join();
    EXPECT_FALSE(stage.failed);
    fs::remove_all(root);
}

TEST(Stage, Composition) {
    char name[] = "/tmp/septone-XXXXXX";
    ASSERT_TRUE(mkdtemp(name));
    fs::path root = name, dir = root / "WMII_FHD/play";
    fs::create_directories(dir);
    std::ofstream(dir / "play7ac.luaskin") << R"(
 local lanes={}
 for i=1,8 do lanes[i]={x=i*80,y=200,w=80,h=800} end
 return {type=0,w=1920,h=1080,source={{id=1,path="base.png"},{id=2,path="tap.png"}},
 image={{id="background",src=1},{id="tap",src=2}},
 note={id="notes",dst=lanes,note={[7]="tap"},size={[7]=18}},
 destination={{id="background",dst={{x=0,y=0,w=1920,h=1080}}},
 {id="notes"},{id="bga",dst={{x=1200,y=200,w=400,h=400}}}}}
 )";
    auto png = [&](const char *file, double r, double g, double b) {
        auto surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 8, 8);
        auto c = cairo_create(surface);
        cairo_set_source_rgb(c, r, g, b);
        cairo_paint(c);
        EXPECT_EQ(cairo_surface_write_to_png(surface, (dir / file).c_str()), CAIRO_STATUS_SUCCESS);
        cairo_destroy(c);
        cairo_surface_destroy(surface);
    };
    png("base.png", 0, 0, 0);
    png("tap.png", 1, 0, 1);
    png("main.png", 1, 0, 0);
    png("poor.png", 0, 1, 0);
    Timeline t(bms::parse("#BPM 120\n#BMP01 main.png\n#BMP00 "
                          "poor.png\n#000D1:01\n#00004:01\n#00019:01\n",
                          0, true));
    Stage stage;
    stage.state.screen = Screen::Game;
    stage.state.rival = history::Match{"Nova", 1};
    stage.state.now = 0;
    std::stop_source stop;
    int frames = 0;
    bool main = false, poor = false;
    stage.draw(stop.get_token(), 0, root, dir, t, bms::layout(bms::Mode::Normal, 0),
               [&](auto pixels, const Selection &) {
                   if (pixels.size() != 2560 * 1440) {
                       stop.request_stop();
                       FAIL() << "wrong surface size";
                   }
                   EXPECT_EQ(pixels[100 * 2560 + 2555] & 0xffffff, 0);
                   auto color = pixels[907 * 2560 + 1867] & 0xffffff;
                   EXPECT_EQ(pixels[1160 * 2560 + 800] & 0xffffff, 0xff00ff);
                   if (!frames) {
                       EXPECT_EQ(pixels[1160 * 2560 + 160] & 0xffffff, 0xff3030);
                   }
                   if (color == 0xff0000) {
                       main = true;
                       stage.state.miss = 0;
                   }
                   if (color == 0x00ff00) {
                       poor = true;
                   }
                   if (++frames >= 100 || poor) {
                       stop.request_stop();
                   }
               },
               {2560, 1440});
    EXPECT_FALSE(stage.failed);
    EXPECT_TRUE(main);
    EXPECT_TRUE(poor);
    std::ofstream(dir / "tap.png") << "corrupt";
    std::stop_source again;
    testing::internal::CaptureStderr();
    frames = 0;
    stage.draw(again.get_token(), 0, root, dir, t, bms::layout(bms::Mode::Normal, 0),
               [&](auto pixels, const Selection &) {
                   EXPECT_EQ(pixels[1160 * 2560 + 800] & 0xffffff, 0);
                   if (++frames == 2) {
                       again.request_stop();
                   }
               },
               {2560, 1440});
    auto errors = testing::internal::GetCapturedStderr();
    EXPECT_NE(errors.find("Missing lane sheet"), std::string::npos);
    EXPECT_EQ(errors.find("Missing lane sheet"), errors.rfind("Missing lane sheet"));
    EXPECT_FALSE(stage.failed);
    fs::remove_all(root);
}

TEST(Stage, LiveChartRules) {
    auto run = [](const Timeline &t, bms::Mapping mapping, int64_t offset) {
        audio::Song song;
        Attempt attempt(t, song, mapping);
        std::array<float, 2> output{};
        attempt.engine.mix(output, 0);
        attempt.input(mapping[6], true, offset);
        attempt.tick(t.finishUs + 30000);
        EXPECT_EQ(attempt.view.screen, Screen::Result);
        EXPECT_EQ(attempt.view.lamp, attempt.result().lamp);
        return attempt.result();
    };
    auto chart = [](std::string headers) {
        return Timeline(bms::parse(headers + "\n#BPM 120\n#00019:0101", 0, true));
    };
    auto narrow = chart("#RANK 2\n#TOTAL 132");
    auto wide = chart("#RANK 3\n#TOTAL 132");
    auto lower = chart("#RANK 3\n#TOTAL 130");
    EXPECT_EQ(narrow.rules.label(), "Rank 75%   TOTAL 132");
    std::mt19937 rng(35);
    auto mapping = bms::layout(bms::Mode::Random, 42);
    for (int i = 0; i < 2; i++) {
        if (i) {
            mapping = bms::layout(bms::Mode::Random, rng());
        }
        auto at = run(narrow, mapping, 15000);
        auto beyond = run(narrow, mapping, 15001);
        auto clear = run(wide, mapping, 15001);
        auto fail = run(lower, mapping, 15001);
        ASSERT_EQ(at.trace.size(), 2);
        EXPECT_EQ(at.trace.at(0).grade, scoring::Grade::PG);
        EXPECT_EQ(beyond.trace.at(0).grade, scoring::Grade::Great);
        EXPECT_EQ(clear.trace.at(0).grade, scoring::Grade::PG);
        EXPECT_EQ(clear.trace.at(0).levels[2], 86);
        EXPECT_EQ(clear.trace.at(1).levels[2], 80);
        EXPECT_EQ(clear.lamp, scoring::Lamp::Normal);
        EXPECT_EQ(fail.trace.at(0).levels[2], 85);
        EXPECT_EQ(fail.trace.at(1).levels[2], 79);
        EXPECT_EQ(fail.lamp, scoring::Lamp::Failed);
        EXPECT_EQ(run(chart("#RANK 4"), mapping, 350000).trace.at(0).grade, scoring::Grade::Bad);
    }
}

TEST(Stage, BmsonRulesAndBounds) {
    auto c = bms::parseBmson(
        R"({"version":"1.0.0","info":{"init_bpm":120,"judge_rank":125,)"
        R"("total":50},"sound_channels":[{"name":"a.wav","notes":[{"x":1,"y":0,"l":240}]}]})");
    Timeline t(c);
    EXPECT_EQ(t.rules.label(), "Rank 125%   TOTAL 130");
    audio::Song song;
    Attempt a(t, song, bms::layout(bms::Mode::Normal, 0));
    std::array<float, 2> output{};
    a.engine.mix(output, 0);
    a.input(0, true, 25000);
    a.input(0, false, 750000);
    a.tick(t.finishUs + 30000);
    EXPECT_EQ(a.result().trace.at(0).timeUs, 500001);
    EXPECT_EQ(a.view.lamp, scoring::Lamp::Max);
    for (int rank : {24, 25, 125, 126}) {
        c.rules.rank = rank;
        if (rank == 24 || rank == 126) {
            EXPECT_THROW((void)Timeline(c), play::UnsupportedRules);
        } else {
            EXPECT_NO_THROW((void)Timeline(c));
        }
    }
    c.rules.rank = 100;
    for (double total :
         {0., -1., std::nextafter(1000000., 2000000.), double(INFINITY), double(NAN)}) {
        c.rules.total = total;
        EXPECT_THROW((void)Timeline(c), play::UnsupportedRules);
    }
}

TEST(Stage, NoManualTransitions) {
    Timeline t(bms::parse("#BPM 120\n#00019:01\n", 0, true));
    audio::Song song;
    auto layout = bms::layout(bms::Mode::Normal, 0);
    std::mt19937 rng;
    Attempt a(t, song, layout);
    auto press = [&](SDL_Scancode code) {
        SDL_Event e{};
        e.type = SDL_EVENT_KEY_DOWN;
        e.key.down = true;
        e.key.scancode = code;
        return dispatch(a, e, 0, 0);
    };
    a.view.screen = Screen::Decide;
    press(SDL_SCANCODE_RIGHT);
    EXPECT_EQ(a.view.mode, bms::Mode::Normal);
    EXPECT_EQ(press(SDL_SCANCODE_RETURN), Command::None);
    a.view.screen = Screen::Game;
    EXPECT_EQ(press(SDL_SCANCODE_R), Command::None);
    a.view.screen = Screen::Result;
    EXPECT_EQ(press(SDL_SCANCODE_N), Command::None);
}

TEST(Stage, PreparationAndResultHolds) {
    using namespace settings;
    Flow f;
    Snapshot s{Screen::Game};
    f.timing = {0, 0, 0, 3500000, 1200000};
    f.begin(0);
    f.edge(s, Start, true, true, 10);
    f.edge(s, Start, false, true, 10000);
    f.edge(s, Start, true, true, 100000);
    EXPECT_FALSE(s.options.view.sudden);
    s.options.view.lifted = true;
    f.adjust(s, 1);
    EXPECT_EQ(s.options.view.lift, 99);
    f.edge(s, Start, false, true, 200000);
    f.edge(s, Select, true, false, 400000);
    f.edge(s, Key2, true, false, 500000);
    EXPECT_EQ(s.options.view.duration, 501);
    EXPECT_EQ(f.advance(s, 100000000), Command::None);
    f.edge(s, Select, false, false, 100000001);
    EXPECT_EQ(f.advance(s, 101000002), Command::None);
    EXPECT_TRUE(s.ready);
    EXPECT_EQ(f.advance(s, 102200003), Command::Audio);
    s.now = 100000;
    f.edge(s, Start, true, true, 102300002);
    f.edge(s, Key4, true, true, 102300003);
    EXPECT_EQ(s.options.view.duration, 501);
    EXPECT_GT(s.manualSpeed, 0);
    EXPECT_EQ(f.advance(s, 102300004), Command::Audio);
    f.release(true);
    s.screen = Screen::Result;
    f.begin(0);
    f.timing = {500000, 4000000, 1000000};
    f.edge(s, Key6, true, true, 600000);
    EXPECT_EQ(f.advance(s, 2000000), Command::None);
    f.edge(s, Key7, true, true, 2100000);
    f.edge(s, Key5, true, false, 2200000);
    EXPECT_EQ(f.advance(s, 3100001), Command::Reroll);
    f.release(false);
    EXPECT_EQ(f.advance(s, 3100001), Command::Retry);
    f.release(true);
    EXPECT_EQ(f.advance(s, 3100001), Command::Leave);
}

TEST(Stage, GaugeAndGraph) {
    auto chart = bms::parse("#BPM 120\n#00019:01010101", 0, true);
    Timeline t(chart);
    audio::Song song;
    settings::LaneView v;
    v.gauge = 5;
    Attempt a(t, song, bms::layout(bms::Mode::Normal, 0), v);
    std::array<float, 2> out{};
    a.engine.mix(out, 0);
    a.tick(400000);
    EXPECT_TRUE(a.result().stopped);
    EXPECT_EQ(a.view.screen, Screen::Result);
    a.flow.edge(a.view, settings::Key6, true, true, 600000);
    EXPECT_EQ(a.view.graph, 5);
    a.flow.begin(700000);
    a.flow.edge(a.view, settings::Key6, true, true, 800000);
    EXPECT_EQ(a.view.graph, 0);
}

TEST(Stage, CustomJudgeAndLegacy) {
    auto chart = bms::parse("#BPM 120\n#00059:0101", 0, true);
    settings::LaneView v;
    v.assist = play::Assist::WidenJudgment | play::Assist::Legacy;
    Timeline t(chart, v.assist);
    EXPECT_FALSE(t.notes.front().endUs);
    audio::Song song;
    Attempt a(t, song, bms::layout(bms::Mode::Normal, 0), v);
    std::array<float, 2> out{};
    a.engine.mix(out, 0);
    a.input(6, true, 50000);
    ASSERT_EQ(a.result().trace.size(), 1u);
    EXPECT_EQ(a.result().trace.front().grade, scoring::Grade::PG);
}

TEST(Stage, SkinTimesAndCancel) {
    Flow f;
    Snapshot s;
    f.timing = {13000, 100000, 9000};
    f.begin(0);
    f.edge(s, settings::Leave, true, false, 3);
    EXPECT_EQ(f.advance(s, 12000), Command::None);
    EXPECT_EQ(f.advance(s, 14000), Command::None);
    EXPECT_EQ(f.advance(s, 23000), Command::None);
    EXPECT_EQ(f.advance(s, 24000), Command::Leave);
    s = Snapshot{Screen::Game};
    f.timing = {0, 0, 0, 2000000, 123};
    f.begin(0);
    EXPECT_EQ(f.advance(s, 2000000), Command::None);
    EXPECT_FALSE(s.ready);
    EXPECT_EQ(f.advance(s, 2000001), Command::None);
    EXPECT_TRUE(s.ready);
    EXPECT_EQ(f.advance(s, 2000125), Command::Audio);
}

TEST(Stage, ResultInputGateAndSimultaneousGraph) {
    using namespace settings;
    for (bool graphFirst : {false, true}) {
        Flow f;
        Snapshot s{Screen::Result};
        f.timing = {100, 5000, 200};
        f.begin(0);
        f.edge(s, Key1, true, true, 10);
        f.edge(s, Key1, false, true, 20);
        f.edge(s, Key6, true, true, 50);
        f.advance(s, 100);
        EXPECT_EQ(s.graph, 2);
        f.advance(s, 101);
        f.advance(s, 110);
        EXPECT_EQ(s.graph, 3);
        EXPECT_EQ(f.fade, -1);
        f.edge(s, Key6, false, true, 115);
        f.edge(s, graphFirst ? Key6 : Key7, true, true, 120);
        f.edge(s, graphFirst ? Key7 : Key6, true, true, 121);
        f.advance(s, 122);
        EXPECT_EQ(s.graph, 4);
        EXPECT_EQ(s.displayedGraph, 3);
        EXPECT_EQ(s.skin.fade, -1);
        f.advance(s, 123);
        EXPECT_EQ(s.displayedGraph, 4);
        EXPECT_EQ(s.skin.fade, graphFirst ? 121 : 120);
        EXPECT_EQ(f.advance(s, 322), Command::Retry);
        f.begin(330);
        f.edge(s, Key5, true, true, 340);
        EXPECT_EQ(f.advance(s, 431), Command::None);
        EXPECT_EQ(f.advance(s, 632), Command::Reroll);
    }
}

TEST(Stage, FocusBreaksAdjustmentChords) {
    using namespace settings;
    Flow f;
    Snapshot s{Screen::Game};
    f.begin(0);
    ASSERT_TRUE(s.options.view.sudden);
    f.edge(s, Start, true, true, 10);
    f.edge(s, Select, true, true, 20);
    f.advance(s, 30);
    f.release(true);
    f.edge(s, Start, true, true, 40);
    EXPECT_TRUE(s.options.view.sudden);
    f.edge(s, Select, true, true, 50);
    EXPECT_EQ(f.advance(s, 1000031), Command::None);
}

TEST(Stage, HeldSelectionConfirmationOnlySkipsDecide) {
    using namespace settings;
    Flow f;
    Snapshot s;
    f.timing = {100, 5000, 200};
    f.begin(0);
    f.edge(s, Key1, true, true, 0);
    f.advance(s, 1000);
    EXPECT_EQ(f.advance(s, 2000), Command::Play);
    f.begin(303);
    EXPECT_FALSE(f.pressed(Key1));
    f.begin(400);
    f.edge(s, Key1, true, true, 400);
    f.edge(s, Key1, false, true, 401);
    EXPECT_EQ(f.advance(s, 1000), Command::None);
    f.begin(1100);
    f.edge(s, Key1, true, true, 1100);
    f.release(true);
    EXPECT_EQ(f.advance(s, 1500), Command::None);
}

TEST(Stage, MenuActions) {
    using namespace settings;
    for (int lane : {Key1, Key3, Key5, Key7}) {
        EXPECT_EQ(navigation(lane, true), Open);
        EXPECT_EQ(navigation(lane, false),
                  lane == Key1 || lane == Key5 || lane == Key7 ? Open : -1);
    }
    for (bool folder : {true, false}) {
        EXPECT_EQ(navigation(Key2, folder), Parent);
        EXPECT_EQ(navigation(Key4, folder), Parent);
        EXPECT_EQ(navigation(Key6, folder), -1);
        EXPECT_EQ(navigation(Scratch, folder), Down);
        EXPECT_EQ(navigation(SecondScratch, folder), Up);
    }
    LaneView v{.mode = bms::Mode::SRandomEx, .gauge = 5, .shift = 4, .fix = 4};
    bool bga = true;
    auto press = [&](unsigned panel, int lane) { optionEvent(v, bga, panelEvent(panel, lane)); };
    press(1, Key1);
    EXPECT_EQ(v.mode, bms::Mode::Normal);
    press(1, Key2);
    EXPECT_EQ(v.mode, bms::Mode::SRandomEx);
    press(1, Key3);
    EXPECT_EQ(v.gauge, 0);
    press(1, Key5);
    EXPECT_EQ(v.fix, 0);
    for (int i = 0; i < 7; ++i) {
        press(2, Key1 + i);
        EXPECT_EQ(std::to_underlying(v.assist), 1 << i);
        optionEvent(v, bga, -301 - i);
        EXPECT_EQ(v.assist, play::Assist::None);
    }
    press(3, Key1);
    EXPECT_TRUE(v.autoBga);
    press(3, Key1);
    EXPECT_FALSE(v.autoBga);
    EXPECT_FALSE(bga);
    press(3, Key1);
    EXPECT_TRUE(bga);
    press(3, Key2);
    EXPECT_EQ(v.shift, 0);
    press(3, Key3);
    EXPECT_TRUE(v.autoTiming);
    v.duration = 1;
    v.offset = -500;
    press(3, Key4);
    press(3, Key5);
    EXPECT_EQ(v.duration, 1);
    EXPECT_EQ(v.offset, -500);
    press(3, Key6);
    press(3, Key7);
    EXPECT_EQ(v.duration, 2);
    EXPECT_EQ(v.offset, -499);
    v.duration = 10000;
    v.offset = 500;
    press(3, Key6);
    press(3, Key7);
    EXPECT_EQ(v.duration, 10000);
    EXPECT_EQ(v.offset, 500);
}

TEST(Stage, DigitalRepeat) {
    settings::MenuRepeat repeat;
    repeat.press(1, -1, 0);
    EXPECT_EQ(repeat.poll(300, false), 0);
    EXPECT_EQ(repeat.poll(301, false), -1);
    EXPECT_EQ(repeat.poll(351, false), 0);
    EXPECT_EQ(repeat.poll(2000, false), -1);
    EXPECT_EQ(repeat.poll(2001, false), 0);
    repeat.press(-1, 1, 2100);
    repeat.release(1);
    for (int i = 0; i < 50; ++i) {
        EXPECT_EQ(repeat.poll(2401 + i * 51, true), 1);
    }
    EXPECT_EQ(repeat.poll(4951, true), 10);
    repeat.release(-1);
    EXPECT_EQ(repeat.poll(6000, true), 0);
}

TEST(Stage, DecideSources) {
    using namespace settings;
    for (bool pad : {true, false}) {
        Flow f;
        Snapshot s;
        f.timing = {1000, 5000, 2000};
        f.begin(0);
        f.edge(s, Key1, true, pad, 0);
        f.advance(s, 1999);
        EXPECT_EQ(f.fade, -1);
        f.edge(s, Key1, false, pad, 1999);
        f.advance(s, 2000);
        EXPECT_EQ(f.fade, -1);
        f.edge(s, Key1, true, pad, 2100);
        f.edge(s, Start, true, pad, 2100);
        f.advance(s, 2100);
        EXPECT_EQ(f.fade, 2100);
        EXPECT_EQ(s.skin.inputStart, 2000);
        EXPECT_EQ(s.skin.fade, -1);
        f.edge(s, Leave, true, false, 3100);
        EXPECT_EQ(f.advance(s, 5099), Command::None);
        EXPECT_EQ(s.skin.fade, 2100);
        EXPECT_EQ(f.advance(s, 5100), Command::Play);
        f.begin(5100);
        s.screen = Screen::Game;
        f.advance(s, 2000000);
        EXPECT_TRUE(s.adjusting);
        EXPECT_FALSE(s.ready);
        f.release(pad);
        f.advance(s, 3000000);
        EXPECT_TRUE(s.ready);
        s.screen = Screen::Decide;
        f.begin(0);
        f.edge(s, Start, true, pad, 0);
        f.edge(s, Select, true, !pad, 0);
        f.edge(s, Key3, true, pad, 0);
        f.advance(s, 2000);
        EXPECT_EQ(f.advance(s, 5000), Command::Leave);
        f.begin(0);
        s.skin = {};
        f.advance(s, 6000);
        EXPECT_EQ(s.skin.fade, 6000);
        EXPECT_EQ(f.advance(s, 9000), Command::Play);
    }
}

TEST(Stage, SystemHoldsDuringDecideFade) {
    using namespace settings;
    for (bool padFirst : {false, true}) {
        Flow f;
        Snapshot s;
        f.timing = {700000, 3000000, 500000};
        f.begin(0);
        f.edge(s, Key1, true, false, 1);
        f.advance(s, 701000);
        f.edge(s, Start, true, false, 800000);
        f.edge(s, Select, true, true, 900000);
        EXPECT_EQ(f.advance(s, 1202000), Command::Play);
        f.begin(1202000);
        Snapshot loading{Screen::Game};
        EXPECT_EQ(f.advance(loading, 1202000), Command::None);
        EXPECT_TRUE(loading.adjusting);
        f.release(padFirst);
        EXPECT_EQ(f.advance(loading, 2300000), Command::None);
        EXPECT_TRUE(loading.adjusting);
        f.release(!padFirst);
        f.advance(loading, 2301000);
        EXPECT_FALSE(loading.adjusting);
    }
}

TEST(Stage, TimingSummaryExcludesMissesFromDistribution) {
    Timeline t(bms::parse("#BPM 120\n#00019:0101\n", 0, true));
    Snapshot s;
    s.observe({0, 25000, -25000, scoring::Grade::Great}, t);
    s.observe({1, 1300000, -300000, scoring::Grade::Miss}, t);
    EXPECT_EQ(s.skin.statistics.samples, 1);
    EXPECT_EQ(s.skin.statistics.sumMs, -25);
    EXPECT_EQ(s.skin.statistics.absoluteUs, 1025000);
}

TEST(Stage, SkinTimerStartsRemainStableDuringClose) {
    Timeline t(bms::parse("#BPM 120\n#00019:0101\n", 0, true));
    Snapshot s;
    s.songOrigin = 4702000;
    scoring::Outcome event{0, 1000, 0, scoring::Grade::PG, 1};
    event.levels.fill(100);
    s.skin.us = 4703000;
    s.observe(event, t);
    event.note = 1;
    event.timeUs = 1001000;
    event.combo = 2;
    s.skin.us = 5703000;
    s.observe(event, t);
    EXPECT_EQ(s.skin.maximum, 4703001);
    EXPECT_EQ(s.skin.judgment, 5703000);
    EXPECT_EQ(s.skin.bombs[t.notes[1].lane], 5703001);
    EXPECT_EQ(s.skin.fullCombo, 5703001);
    event.grade = scoring::Grade::Empty;
    event.timeUs += 2000;
    event.levels.fill(98);
    s.observe(event, t);
    EXPECT_EQ(s.skin.maximum, 0);
    EXPECT_EQ(s.skin.fullCombo, 5703001);
    s.skin.us = 6000000;
    EXPECT_EQ(s.sceneTime(event.timeUs), 5705000);
    s.skin.us += 200000;
    EXPECT_EQ(s.sceneTime(event.timeUs), 5705000);
}

TEST(Stage, ResultGraphUsesClipTintAndOpacity) {
    char name[] = "/tmp/septone-XXXXXX";
    ASSERT_TRUE(mkdtemp(name));
    fs::path root = name, dir = root / "WMII_FHD/result";
    fs::create_directories(dir);
    std::ofstream(dir / "result.luaskin") << R"(
local colors={}
for i=1,24 do colors[i]="ffffff" end
return {w=1920,h=1080,gaugegraph={{id="plot",color=colors}},
destination={{id="plot",loop=2,dst={{x=0,y=0,w=600,h=300,r=0,a=0,
clip_x=0,clip_y=0,clip_w=300,clip_h=300},{time=1,a=128},{time=2,a=255}}}}}
)";
    Timeline t(bms::parse("#BPM 120\n#00019:01\n", 0, true));
    Stage stage;
    stage.state.screen = Screen::Result;
    stage.state.levels = std::make_shared<Snapshot::Graph>();
    std::stop_source stop;
    int i = 0;
    stage.draw(stop.get_token(), 0, root, dir, t, bms::layout(bms::Mode::Normal, 0),
               [&](auto pixels, const Selection &) {
                   EXPECT_EQ(pixels[1200 * 2560 + 500] & 0xffffff, 0);
                   auto color = pixels[1200 * 2560 + 100] & 0xffffff;
                   // SpriteBatch restores seven-bit alpha (128 / 254) on unfiltered
                   // quads.
                   EXPECT_EQ(color, i == 0 ? 0 : i == 1 ? 0x8181 : 0xffff);
                   stage.state.skin.us = ++i * 1000;
                   if (i == 3) {
                       stop.request_stop();
                   }
               },
               {2560, 1440});
    EXPECT_EQ(i, 3);
    fs::remove_all(root);
}

TEST(Stage, HoldIdentityDoesNotExtendToNextNote) {
    Timeline t(bms::parse("#BPM 120\n#00059:01010101\n", 0, true));
    ASSERT_EQ(t.notes.size(), 2u);
    audio::Song song;
    Attempt a(t, song, bms::layout(bms::Mode::Normal, 0), {.gauge = 3});
    std::array<float, 2> samples{};
    a.engine.mix(samples, 0);
    a.input(6, true, 0);
    a.tick(50000);
    EXPECT_TRUE(a.view.activeHold(6, 0));
    EXPECT_FALSE(a.view.activeHold(6, 1));
    EXPECT_EQ(a.view.skin.maximum, 1);
    a.input(6, false, 500000);
    a.tick(550000);
    EXPECT_FALSE(a.view.activeHold(6, 0));
    EXPECT_EQ(a.view.skin.maximum, 1);
}

TEST(Stage, SkippedResultFrameRetainsBothGraphEdgesAndFinalHoldState) {
    using namespace settings;
    Flow flow;
    Snapshot s{Screen::Result};
    flow.timing = {100, 5000, 200};
    flow.begin(0);
    for (int i : {110, 120}) {
        flow.edge(s, Key6, true, false, i);
        flow.edge(s, Key6, false, false, i + 1);
    }
    flow.edge(s, Key7, true, false, 130);
    EXPECT_EQ(flow.advance(s, 131), Command::None);
    EXPECT_EQ(s.displayedGraph, 2);
    EXPECT_EQ(s.graph, 4);
    flow.edge(s, Key7, false, false, 331);
    EXPECT_EQ(flow.advance(s, 332), Command::Leave);
    EXPECT_EQ(s.displayedGraph, 4);
}

TEST(Stage, KeyTimersWaitForAudioAndKeepCapturedTime) {
    Timeline t(bms::parse("#BPM 120\n#00019:01\n", 0, true));
    audio::Song song;
    Attempt a(t, song, bms::layout(bms::Mode::Normal, 0));
    a.view.adjusting = true;
    a.input(0, true, 1000);
    a.input(0, false, 2000);
    a.view.adjusting = false;
    a.view.ready = true;
    a.input(0, true, 3000);
    std::array<float, 2> samples{};
    a.engine.mix(samples, 4000);
    a.view.songOrigin = 4000;
    a.tick(4001);
    EXPECT_EQ(a.view.skin.presses[0], 0);
    EXPECT_EQ(a.view.skin.releases[0], 0);
    a.input(0, false, 4010);
    a.input(0, true, 4021);
    a.tick(100000);
    EXPECT_EQ(a.view.sceneTime(a.view.skin.presses[0] - 1), 4021);
    Attempt retry(t, song, bms::layout(bms::Mode::Normal, 0));
    EXPECT_EQ(retry.view.skin.presses[0], 0);
    EXPECT_EQ(retry.view.songOrigin, 0);
}

TEST(Stage, ResultGateUsesEdgeThenPumpTime) {
    using namespace settings;
    for (int at : {99, 100, 101}) {
        Flow f;
        Snapshot s{Screen::Result};
        f.timing = {100, 5000, 200};
        f.begin(0);
        f.edge(s, Key6, true, false, at);
        f.edge(s, Key6, false, false, 102);
        f.advance(s, 150);
        EXPECT_EQ(s.graph, at > 100 ? 3 : 2);
    }
}

TEST(Stage, MeasureAndEndTimersAdvanceAcrossSkippedDraws) {
    Timeline t(bms::parse("#BPM 120\n#00019:01\n#00211:01\n", 0, true));
    Snapshot s{Screen::Game};
    s.skin.play = 1000;
    auto tick = [&](int64_t song) {
        s.skin.us = 501000 + song;
        s.now = song;
        s.advanceTimers(t);
    };
    tick(-500000);
    EXPECT_EQ(s.skin.rhythm, 1000);
    tick(0);
    EXPECT_EQ(s.skin.rhythm, 501000);
    // Skip presentation across two measure boundaries and the last note.
    tick(4000000);
    EXPECT_EQ(s.skin.rhythm, 4501000);
    EXPECT_EQ(s.skin.ended, -1);
    tick(4000001);
    EXPECT_EQ(s.skin.rhythm, 4501001);
    EXPECT_EQ(s.skin.ended, 4501001);
    tick(4001001);
    EXPECT_EQ(s.skin.rhythm, 4500001);
    EXPECT_EQ(s.skin.ended, 4501001);
    Snapshot retry{Screen::Game};
    EXPECT_EQ(retry.skin.ended, -1);
    EXPECT_EQ(retry.skin.rhythm, -1);
}

TEST(Stage, LeaveOnlyAbandonsBeforeClosing) {
    Timeline t(bms::parse("#BPM 120\n#00019:01\n", 0, true));
    audio::Song song;
    Attempt a(t, song, bms::layout(bms::Mode::Normal, 0));
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.down = true;
    event.key.scancode = SDL_SCANCODE_ESCAPE;
    EXPECT_EQ(dispatch(a, event, 0, 0), Command::Leave);
    std::array<float, 2> out{};
    a.engine.mix(out, 0);
    a.tick(t.finishUs + 30000);
    ASSERT_TRUE(a.flow.closing);
    EXPECT_EQ(dispatch(a, event, 0, t.finishUs + 31000), Command::None);
    EXPECT_EQ(a.view.screen, Screen::Result);
}

TEST(Stage, EqualSizedResultGraphsRespectEachPalette) {
    Snapshot s{Screen::Result};
    s.levels = std::make_shared<Snapshot::Graph>(2);
    std::vector<uint32_t> pixels(2560 * 1440);
    skin::Target target{pixels.data(), 2560, 1440, 2560, 2560. / 1920, 1440. / 1080, true};
    ResultGraphs graphs;
    Element e{.w = 200, .h = 120, .sw = -1, .sh = -1, .kind = ElementKind::GaugeGraph};
    for (auto color : {"ff0000", "00ff00"}) {
        e.graphColors.clear();
        for (int i = 0; i < 24; ++i) {
            e.graphColors += std::string(color) + ",";
        }
        graphs.gauge(target, e, s);
        EXPECT_EQ(pixels[1400 * 2560 + 50] & 0xffffff, std::stoul(color, nullptr, 16));
    }
}

TEST(Stage, ReferenceCueBoundaries) {
    using namespace settings;
    audio::Sounds bank;
    bank.loopResult = true;
    bank.pcm[audio::Decide] = {.5, .5};
    bank.pcm[audio::Ready] = {1, 1};
    bank.pcm[audio::Clear] = {.25, .25};
    bank.pcm[audio::Fail] = {-.25, -.25};
    bank.pcm[audio::Close] = {.75, .75};
    Flow flow;
    flow.sounds = &bank;
    auto sample = [&](float expected) {
        std::array<float, 4> block{};
        bank.mix(block, 0);
        EXPECT_EQ(block.front(), expected);
    };
    Snapshot s;
    flow.begin(0);
    flow.prepared(s);
    sample(.25);
    flow.timing = {700000, 3000000, 500000};
    flow.edge(s, Leave, true, false, 701000);
    flow.advance(s, 701000);
    EXPECT_EQ(flow.advance(s, 1202000), Command::Leave);
    sample(0);
    for (int key : {Key7, Key5, Key1}) {
        flow.begin(0);
        s = Snapshot{Screen::Game};
        flow.prepared(s);
        flow.timing.load = 3500000;
        flow.timing.play = 1200000;
        flow.advance(s, 3500000);
        sample(0);
        flow.advance(s, 3501000);
        sample(.5);
        EXPECT_EQ(flow.advance(s, 4702000), Command::Audio);
        sample(0);
        flow.begin(0);
        s = Snapshot{Screen::Result};
        if (key != Key5) {
            s.lamp = scoring::Lamp::Normal;
        }
        flow.prepared(s);
        flow.timing = {500000, 4000000, 1000000};
        sample(key == Key5 ? -.125 : .125);
        flow.edge(s, key, true, false, 1000000);
        flow.advance(s, 1000000);
        sample(.375);
        flow.advance(s, 2000000);
        sample(0);
        EXPECT_EQ(flow.advance(s, 2001000), key == Key7   ? Command::Retry
                                            : key == Key5 ? Command::Reroll
                                                          : Command::Leave);
        sample(0);
    }
}

TEST(Stage, FailureRetryButtons) {
    for (int buttons = 0; buttons < 4; buttons++) {
        Flow flow;
        Snapshot s{Screen::Game};
        flow.begin(0);
        flow.edge(s, settings::Start, buttons & 1, false, 10);
        flow.edge(s, settings::Select, buttons & 2, true, 10);
        EXPECT_EQ(flow.failureRetry(), buttons == 1   ? Command::Reroll
                                       : buttons == 2 ? Command::Retry
                                                      : Command::None);
    }
}

TEST(Stage, AssistTiming) {
    auto chart = bms::parse("#BPM 120\n#00019:0001", 0, true);
    for (int flags : {0, 1, 2, 8, 32, 64}) {
        for (int mode : {0, 5}) {
            for (int early : {-15000, 14999, 15000}) {
                Timeline t(chart, play::Assist(flags));
                audio::Song song;
                Attempt a(t, song, bms::layout(bms::Mode::Normal, 0),
                          {.mode = bms::Mode(mode),
                           .assist = play::Assist(flags),
                           .autoTiming = true,
                           .gauge = 2});
                std::array<float, 2> out{};
                a.engine.mix(out, 0);
                a.input(6, true, 1000000 - early);
                a.tick(t.finishUs + 30000);
                EXPECT_EQ(a.view.options.view.offset, -early / 15000);
                EXPECT_EQ(skinLamp(a.view.lamp), flags == 1 ? 2 : mode ? 3 : 10);
            }
        }
    }
}

TEST(Stage, SpeedLimits) {
    using namespace settings;
    Snapshot s{Screen::Game};
    Flow f;
    auto &v = s.options.view;
    v.fix = 0;
    f.edge(s, Start, true, false, 0);
    v.speed = 1975;
    f.edge(s, Key2, true, false, 1);
    EXPECT_EQ(v.speed, 1975);
    v.speed = 25;
    f.edge(s, Key1, true, false, 2);
    EXPECT_EQ(v.speed, 25);
    v.fix = 1;
    f.edge(s, Key4, true, false, 3);
    EXPECT_EQ(v.duration, 500);
}

TEST(Stage, LaneRendererTrace) {
    using namespace settings;
    auto source = bms::source(std::filesystem::path(REFERENCE_DIR) / "taps.bms");
    auto chart = bms::parse(source.bytes + "\n#STOP01 96\n#00009:0001\n#00103:F0\n", 0, true);
    Timeline t(chart);
    ASSERT_EQ(t.base[3], 240);
    Snapshot s{Screen::Game};
    auto &v = s.options.view;
    Flow flow;
    flow.configureSpeed(t, v);
    auto sample = [&](int ms, float expectedSpeed, int duration) {
        float speed = s.manualSpeed ? s.manualSpeed : t.hispeed(v);
        EXPECT_FLOAT_EQ(speed, expectedSpeed);
        EXPECT_EQ(t.durationAt((ms - 5202) * 1000, speed, .2), duration) << ms;
    };
    for (int ms : {5202, 6201, 6202}) {
        sample(ms, 1.6f, 1000);
    }
    flow.edge(s, Start, true, false, 6202000);
    flow.edge(s, Key2, true, false, 6202000);
    flow.edge(s, Key2, false, false, 6202001);
    flow.edge(s, Start, false, false, 6202001);
    for (int ms : {6203, 7201, 7202}) {
        sample(ms, 2, 800);
    }
    flow.edge(s, Select, true, false, 7202000);
    flow.adjust(s, 1);
    flow.adjust(s, -1);
    flow.edge(s, Select, false, false, 7202001);
    for (int ms : {7203, 8201}) {
        sample(ms, 1.6f, 1000);
    }
    for (int ms : {8202, 8203}) {
        sample(ms, 1.6f, 500);
    }
    flow.edge(s, Start, true, false, 8300000);
    flow.adjust(s, 100);
    flow.edge(s, Key2, true, false, 8300001);
    sample(8301, 1.8f, 444);
    RetrySeeds seeds{42};
    std::mt19937 rng;
    for (auto command : {Command::Retry, Command::Reroll}) {
        restart(s, seeds, command, false, false, rng);
        EXPECT_FLOAT_EQ(s.manualSpeed, 0);
        EXPECT_EQ(v.duration, 500);
        EXPECT_EQ(v.cover, 300);
        EXPECT_FLOAT_EQ(t.hispeed(v), 1.4f);
        s.manualSpeed = 1.8f;
    }
}

TEST(Stage, SpeedDoesNotMoveAudioOrJudgment) {
    Timeline t(bms::parse("#BPM 120\n#00019:01", 0, true));
    audio::Song song;
    std::array<float, 4> sound{.5, .5, .25, .25};
    song.keys[6][0].push_back(sound);
    auto layout = bms::layout(bms::Mode::Normal, 0);
    Attempt a(t, song, layout), b(t, song, layout);
    std::array<float, 2> first{}, second{};
    a.engine.mix(first, 0);
    b.engine.mix(second, 0);
    b.flow.edge(b.view, settings::Start, true, false, 0);
    b.flow.edge(b.view, settings::Key2, true, false, 0);
    ASSERT_GT(b.view.manualSpeed, b.flow.entrySpeed);
    for (auto p : {&a, &b}) {
        p->input(6, true, 0);
    }
    for (int time : {21, 42, 63}) {
        a.engine.mix(first, time);
        b.engine.mix(second, time);
        EXPECT_EQ(first, second);
        if (time == 21) {
            EXPECT_EQ(first[0], .5);
        }
    }
    a.tick(50000);
    b.tick(50000);
    ASSERT_EQ(a.result().trace.size(), 1u);
    EXPECT_EQ(a.result().trace, b.result().trace);
}

TEST(Stage, CoverToggleAndSpeed) {
    using namespace settings;
    Timeline t(bms::parse("#BPM 120\n#00019:01", 0, true));
    for (int fix = 0; fix <= 4; ++fix) {
        Snapshot s{Screen::Game};
        auto &v = s.options.view;
        v.cover = 300;
        v.fix = fix;
        v.speed = 200;
        Flow f;
        for (int i = 0; i < 3; ++i) {
            EXPECT_EQ(v.sudden, i != 1);
            float speed = t.hispeed(v);
            EXPECT_FLOAT_EQ(speed, fix ? (i == 1 ? 4.f : 2.8f) : 2.f);
            EXPECT_EQ(t.durationAt(0, speed, v.sudden ? .3 : 0) * 3 / 5, fix      ? 300
                                                                         : i == 1 ? 600
                                                                                  : 420);
            for (int j : {0, 499999}) {
                f.edge(s, Start, true, true, i * 600000 + j);
                f.edge(s, Start, false, true, i * 600000 + j + 1);
            }
        }
    }
}

TEST(Stage, CoverRepeatAndCancellation) {
    using namespace settings;
    Snapshot s{Screen::Game};
    Flow f;
    auto &v = s.options.view;
    f.edge(s, Start, true, true, 0);
    f.edge(s, Scratch, true, true, 1);
    for (auto [time, expected] :
         {std::pair{50001, 201}, {50002, 202}, {500001, 203}, {550002, 213}}) {
        f.advance(s, time);
        EXPECT_EQ(v.cover, expected);
    }
    f.edge(s, SecondScratch, true, true, 560000);
    f.edge(s, Scratch, false, true, 570000);
    f.advance(s, 700000);
    EXPECT_EQ(v.cover, 213);
    f.edge(s, SecondScratch, false, true, 710000);
    f.edge(s, SecondScratch, true, true, 720000);
    f.release(true);
    f.advance(s, 900000);
    EXPECT_EQ(v.cover, 212);
}

TEST(Stage, CoverVisibility) {
    using namespace settings;
    Snapshot s{Screen::Game};
    auto &v = s.options.view;
    v.lifted = true;
    v.cover = 1000;
    for (int i = 0; i <= 1000; ++i) {
        v.lift = i;
        int height = 1000 - std::min(i, 900);
        EXPECT_EQ(1000 - v.effectiveLift(), height);
        EXPECT_GE(height * (1000 - v.effectiveCover()), 100000);
        EXPECT_LT(height * (999 - v.effectiveCover()), 100000);
        for (double bpm : {90., 120., 180., 240.}) {
            auto speed = Timeline::fixedSpeed(v, bpm);
            EXPECT_EQ(std::round(240000 / bpm / speed * (1 - v.effectiveCover() / 1000.)), 500);
        }
    }
    Flow f;
    f.edge(s, Start, true, false, 0);
    f.adjust(s, 1);
    EXPECT_EQ(v.cover, 1000);
    v.lift = 500;
    s.manualSpeed = 1;
    f.adjust(s, 1);
    EXPECT_EQ(v.cover, 1000);
    EXPECT_EQ(s.manualSpeed, 1);
    f.adjust(s, -1);
    EXPECT_EQ(v.cover, 799);
    EXPECT_EQ(s.manualSpeed, 0);
    v.sudden = false;
    v.lift = 1000;
    f.adjust(s, -1);
    EXPECT_EQ(v.lift, 1000);
    f.adjust(s, 1);
    EXPECT_EQ(v.lift, 899);
    v.lifted = false;
    f.adjust(s, 100);
    EXPECT_EQ(v.cover, 899);
    EXPECT_EQ(v.effectiveCover(), 0);
    EXPECT_EQ(v.effectiveLift(), 0);
}

TEST(Stage, CoverPairBoundaries) {
    using namespace settings;
    for (int mode = 0; mode < 6; ++mode) {
        Snapshot s{Screen::Game};
        Flow f;
        f.edge(s, Start, true, false, 0);
        f.edge(s, Scratch, true, false, 1);
        f.edge(s, Start, false, false, 2);
        if (mode == 1) {
            f.release(true);
        }
        if (mode == 2) {
            f.begin(10);
        }
        if (mode == 3) {
            f.edge(s, Select, true, false, 10);
            f.edge(s, Select, false, false, 11);
        }
        f.edge(s, Start, true, mode == 4, mode == 5 ? 500000 : 499999);
        f.advance(s, 600000);
        EXPECT_EQ(s.options.view.sudden, mode != 0);
        EXPECT_EQ(s.options.view.cover, 201);
    }
}

TEST(Stage, CoverFeedbackLifetime) {
    using namespace settings;
    for (int mode = 0; mode < 5; ++mode) {
        Snapshot s{Screen::Game};
        Flow f;
        f.edge(s, Start, true, true, 0);
        f.advance(s, 1);
        EXPECT_FALSE(s.showAmounts);
        f.edge(s, Scratch, true, true, 2);
        f.advance(s, 3);
        EXPECT_TRUE(s.showAmounts);
        if (mode == 0) {
            f.release(true);
        }
        if (mode == 1) {
            f.release(false);
        }
        if (mode == 2) {
            f.edge(s, Select, true, true, 4);
        }
        if (mode == 3) {
            f.edge(s, Start, false, true, 4);
        }
        if (mode == 4) {
            f.begin(4);
        }
        f.advance(s, 600000);
        EXPECT_FALSE(s.showAmounts);
        EXPECT_EQ(s.options.view.cover, 201);
    }
}

TEST(Stage, TimingKeepsAudioClock) {
    Timeline t(bms::parse("#BPM 120\n#00019:01", 0, true));
    std::array<float, 2> impulse{.5, 0}, bgm{0, .25};
    audio::Song song;
    song.keys[6][0].push_back(impulse);
    song.bgm.emplace_back(144, bgm);
    for (int display : {-500, 0, 500}) {
        Attempt a(t, song, bms::layout(bms::Mode::Normal, 0), {.offset = display});
        a.engine.mix({}, 0);
        a.input(6, true, 1000);
        std::array<float, 480> pcm{};
        a.engine.mix(pcm, 0);
        for (int frame = 0; frame < 240; frame++) {
            EXPECT_EQ(pcm[frame * 2], frame == 48 ? .5f : 0.f);
            EXPECT_EQ(pcm[frame * 2 + 1], frame == 144 ? .25f : 0.f);
        }
        a.tick(50000);
        ASSERT_EQ(a.result().trace.size(), 1u);
        EXPECT_EQ(a.result().trace.front().offsetUs, -1000);
        EXPECT_EQ(a.view.skin.presses[6], 1001);
    }
}

TEST(Stage, LocalTiming) {
    auto path = std::getenv("SEPTONE_TIMING_CHART"), root = std::getenv("SEPTONE_PLAY_ROOT");
    if (!path || !root) {
        GTEST_SKIP();
    }
    auto dir = fs::path(path).parent_path();
    auto chart = bms::source(path).decode(0, true);
    Timeline t(chart);
    auto song = audio::prepare(chart, dir);
    auto layout = bms::layout(bms::Mode::Normal, 0);
    // Use a chart with an isolated first tap and enough lead-in.
    ASSERT_FALSE(t.notes.empty());
    auto n = t.notes.front();
    ASSERT_FALSE(n.endUs);
    ASSERT_GT(n.startUs, 100000);
    for (int ms : {-40, 0, 40}) {
        Attempt a(t, song, layout, {.offset = -ms});
        a.engine.mix({}, 0);
        a.view.skin.play = 4702000;
        a.view.skin.ready = 3501000;
        a.view.skin.us = 5202000 + n.startUs;
        a.view.songOrigin = 5202000;
        a.input(n.lane, true, n.startUs + ms * 1000);
        a.tick(n.startUs + 80000);
        auto &s = a.view;
        ASSERT_TRUE(s.last);
        EXPECT_EQ(s.last->offsetUs, -ms * 1000);
        EXPECT_EQ(s.skin.statistics.samples, 1);
        EXPECT_EQ(s.skin.statistics.sumMs, -ms);
        for (auto screen : {Screen::Game, Screen::Result}) {
            Stage stage;
            if (screen == Screen::Result) {
                a.tick(t.finishUs + 30000);
            }
            stage.state = s;
            stage.state.skin.us = screen == Screen::Game ? s.skin.us + 50000 : 2000000;
            std::stop_source stop;
            stage.draw(stop.get_token(), 0, root, dir, t, layout,
                       [&](auto, const Selection &skin) {
                           stop.request_stop();
                           if (screen == Screen::Game) {
                               EXPECT_EQ(skin.visible("judge-early"), ms < 0);
                               EXPECT_EQ(skin.visible("judge-late"), ms > 0);
                           } else {
                               EXPECT_TRUE(skin.visible("@timing"));
                           }
                       },
                       {2560, 1440});
            ASSERT_FALSE(stage.failed);
        }
    }
}

TEST(Stage, TimingAtAnchorAndRelease) {
    audio::Song song;
    auto layout = bms::layout(bms::Mode::Normal, 0);
    Timeline t(bms::parse("#BPM 120\n#00051:00010001\n#00119:01", 0, true));
    for (int release : {0, 1, 2}) {
        Attempt a(t, song, layout);
        a.input(0, true, -1);
        a.engine.mix({}, 0);
        a.input(0, false, 0);
        EXPECT_TRUE(a.recording.events.empty());
        auto head = 500000;
        auto tail = head + 1000000;
        a.button(settings::Key1, true, head);
        a.tick(head + 50000);
        ASSERT_TRUE(a.view.heldNotes[0]);
        if (release == 0) {
            a.button(settings::Key1, false, tail);
        }
        if (release == 1) {
            a.blur(tail);
        }
        if (release == 2) {
            a.disconnect(tail);
        }
        a.tick(tail + 50000);
        EXPECT_EQ(a.view.held, 0u);
        ASSERT_EQ(a.recording.events.size(), 2u);
        EXPECT_EQ(a.recording.events.back().timeUs, tail);
        ASSERT_EQ(a.result().trace.size(), 1u);
        EXPECT_EQ(a.result().trace[0].grade, scoring::Grade::PG);
        EXPECT_EQ(a.result().trace[0].offsetUs, 0);
    }
}

TEST(Stage, TimingRetries) {
    Snapshot s{Screen::Game};
    s.options.view.offset = 31;
    RetrySeeds seeds{42};
    std::mt19937 rng;
    for (auto command : {Command::Retry, Command::Reroll}) {
        restart(s, seeds, command, false, false, rng);
        EXPECT_EQ(s.options.view.offset, 31);
    }
}

TEST(Stage, TimingAtChartStart) {
    audio::Song song;
    auto layout = bms::layout(bms::Mode::Normal, 0);
    for (int start : {0, 100000, 500000}) {
        auto chart = bms::parse("#BPM 120\n#00019:01", 0, true);
        chart.times.front().startUs = start;
        Timeline t(chart);
        Attempt a(t, song, layout);
        a.engine.mix({}, 0);
        a.input(6, true, start);
        a.tick(t.finishUs + 30000);
        ASSERT_FALSE(a.result().trace.empty());
        EXPECT_EQ(a.result().trace.front().grade, scoring::Grade::PG);
        Attempt replay(t, song, layout, {}, &a.recording);
        replay.engine.mix({}, 0);
        replay.tick(t.finishUs + 30000);
        EXPECT_EQ(replay.result().trace, a.result().trace);
    }
}

TEST(Stage, JpegMetadata) {
    char temp[] = "/tmp/septone-XXXXXX";
    ASSERT_TRUE(mkdtemp(temp));
    fs::path dir = temp;
    auto red = fs::path(REFERENCE_DIR) / "red.jpg";
    auto original = artwork(red);
    ASSERT_EQ(original->width, 32);
    ASSERT_EQ(original->height, 32);
    std::ifstream input(red, std::ios::binary);
    std::string bytes(std::istreambuf_iterator<char>(input), {});
    // APP1 payloads push the scan past the demuxer's probe window.
    std::string segment("\xff\xe1\xff\xff", 4);
    segment.append(65533, '\0');
    for (int i = 0; i < 20; ++i) {
        bytes.insert(2, segment);
    }
    for (auto name : {"cover.JpEg", "img001.jpg"}) {
        std::ofstream(dir / name, std::ios::binary) << bytes;
        EXPECT_EQ(artwork(dir / name)->pixels, original->pixels);
    }
    std::ofstream(dir / "img002.jpg", std::ios::binary) << bytes.substr(0, 3);
    EXPECT_THROW(artwork(dir / "img002.jpg"), std::runtime_error);
    Timeline t(bms::parse("#BPM 120\n#BMP01 img001.jpg\n#BMP02 img002.jpg\n#00019:01", 0, true));
    Video video;
    for (int pass = 0; pass < 2; pass++) {
        auto frame = waitFor(video, {0, 1}, t, dir, false);
        ASSERT_TRUE(frame);
        ASSERT_GE(frame->data.size(), original->pixels.size());
        EXPECT_TRUE(
            std::equal(original->pixels.begin(), original->pixels.end(), frame->data.begin()));
        EXPECT_EQ(video.sample(Cue{0, 1}, 3000000, t, dir, false), frame);
        EXPECT_FALSE(video.sample(Cue{4000000, 2}, 4000000, t, dir, false));
        std::this_thread::sleep_for(50ms);
        EXPECT_FALSE(video.sample(Cue{4000000, 2}, 4100000, t, dir, false));
        video.sample({}, 0, t, dir, false);
    }
    fs::remove_all(dir);
}

TEST(Stage, LocalCourseFrames) {
    auto path = std::getenv("SEPTONE_PLAY_CHART"), root = std::getenv("SEPTONE_PLAY_ROOT");
    if (!path || !root) {
        GTEST_SKIP();
    }
    auto chart = bms::source(path).decode(0, true);
    play::Timeline timeline(chart);
    for (int scene = 0; scene < 3; ++scene) {
        auto screen = scene ? play::Screen::Result : play::Screen::Game;
        play::Stage stage;
        skins::Set daily{{"", "", root}};
        stage.configured = &daily;
        stage.decided.emplace(chart, false);
        auto &s = stage.state;
        s.screen = screen;
        s.course = scene != 1;
        s.initial = 65;
        s.courseGauge = s.course ? 6 : 0;
        s.options.view.gauge = s.graph = 3;
        s.skin.us = 2000000;
        s.skin.counts = {50, 0, 0, 0, 5, 0};
        s.scores = {100, 5};
        s.courseNotes = scene == 2 ? 55 : 0;
        s.lamp = scoring::Lamp::Hard;
        s.now = 0;
        int frames = 0;
        std::stop_source stop;
        stage.draw(stop.get_token(), 0, root, std::filesystem::path(path).parent_path(), timeline,
                   bms::layout(bms::Mode::Normal, 0),
                   [&](auto pixels, const Selection &skin) {
                       EXPECT_TRUE(
                           std::ranges::any_of(pixels, [](auto v) { return (v & 0xffffff) != 0; }));
                       if (s.courseNotes) {
                           EXPECT_TRUE(skin.visible("now_exscore"));
                           EXPECT_TRUE(skin.visible("now_miss"));
                       }
                       ++frames;
                       stop.request_stop();
                   },
                   {1280, 720});
        EXPECT_FALSE(stage.failed);
        EXPECT_EQ(frames, 1);
    }
}

TEST(Stage, RivalResultNotices) {
    char name[] = "/tmp/septone-XXXXXX";
    ASSERT_TRUE(mkdtemp(name));
    fs::path root = name, dir = root / "WMII_FHD/result";
    fs::create_directories(dir);
    std::ofstream(dir / "result.luaskin") << R"(
 return {w=1920,h=1080,destination={}}
 )";
    Timeline t(bms::parse("#BPM 120\n#00019:01\n", 0, true));
    for (bool early : {false, true}) {
        Stage stage;
        stage.state.screen = Screen::Result;
        stage.state.rival = history::Match{"Nova", 1, "", early};
        stage.state.scores.ex = 2;
        stage.state.unsaved = stage.state.replayError = true;
        std::stop_source stop;
        int frame = 0;
        stage.draw(stop.get_token(), 0, root, dir, t, bms::layout(bms::Mode::Normal, 0),
                   [&](auto pixels, const Selection &) {
                       auto pixel = [&](int x, int y) { return pixels[y * 960 + x] & 0xffffff; };
                       EXPECT_EQ(pixel(950, 40), 0);
                       EXPECT_EQ(pixel(440, 80) == prism::panel, early || stage.state.matchPending);
                       EXPECT_EQ(pixel(410, early ? 104 : 80) == prism::panel,
                                 stage.state.matchPending);
                       stage.state.matchPending = ++frame == 1;
                       if (frame == 3) {
                           stop.request_stop();
                       }
                   },
                   {960, 540});
        EXPECT_EQ(frame, 3);
    }
    fs::remove_all(root);
}

TEST(Stage, RivalPace) {
    char name[] = "/tmp/rival-XXXXXX";
    ASSERT_TRUE(mkdtemp(name));
    fs::path dir = name;
    auto entry = dir / "play7ac.luaskin";
    std::ofstream(dir / "graph.png") << "fixture";
    std::ofstream(entry) << R"(
 local lanes={}
 for i=1,8 do lanes[i]={x=i*80,y=200,w=80,h=800} end
 local box={{x=0,y=0,w=200,h=20}}
 return {type=0,w=1920,h=1080,note={dst=lanes},source={{id=1,path="graph.png"}},
 text={{id="name",ref=1}},
 value={{id="gap",ref=153,src=1,w=240,h=20,divx=24,digit=5}},
 graph={{id="pace",type=114,src=1,w=200,h=20,angle=0},
        {id="target",type=115,src=1,w=200,h=20,angle=0}},
 destination={{id="gap",dst=box},{id="pace",dst=box},{id="target",dst=box},{id="name",dst=box}}}
 )";
    Selection skin(entry);
    skin.target.rank = 24;
    skin.sample({.us = 900000, .notes = 10, .counts = {5}});
    for (const auto &item : skin.items()) {
        if (item.id == "name") {
            EXPECT_EQ(item.text, "RANK AAA");
        }
        if (item.id == "pace") {
            EXPECT_FLOAT_EQ(item.w, 90);
        }
        if (item.id == "target") {
            EXPECT_FLOAT_EQ(item.w, 180);
        }
    }
    skin.rival = history::Match{"Nova", 13};
    auto find = [&](std::string id) {
        auto it = std::ranges::find(skin.items(), id, &Element::id);
        return it != skin.items().end() ? *it : Element{};
    };
    for (int n = 0; n <= 10; n++) {
        skin.sample({.us = 1000000 + n, .notes = 10, .counts = {0, 0, 0, 0, n, 3}});
        EXPECT_EQ(find("name").text, "Nova");
        EXPECT_FLOAT_EQ(find("target").w, 130);
        EXPECT_FLOAT_EQ(find("pace").w, 10 * (13 * n / 10));
    }
    skin.trace.emplace();
    skin.rival = history::Match{"Spin", 18};
    skin.sample({.us = 1000011, .notes = 10, .counts = {0, 0, 0, 0, 10, 3}});
    ASSERT_FALSE(skin.trace->empty());
    EXPECT_EQ(skin.trace->front().value, "-18");
    EXPECT_EQ(find("name").text, "Spin");
    EXPECT_FLOAT_EQ(find("target").w, 180);
    EXPECT_FLOAT_EQ(find("pace").w, 180);
    fs::remove_all(dir);
}

TEST(Stage, StoppedRivalResultUsesFullTarget) {
    char name[] = "/tmp/rival-XXXXXX";
    ASSERT_TRUE(mkdtemp(name));
    fs::path dir = name;
    auto entry = dir / "result.luaskin";
    std::ofstream(dir / "numbers.png") << "fixture";
    std::ofstream(entry) << R"(
 return {w=1920,h=1080,source={{id=1,path="numbers.png"}},
 value={{id="gap",ref=153,src=1,w=240,h=20,divx=24,digit=5}},
 destination={{id="gap",dst={{x=0,y=0,w=20,h=20}}}}}
 )";
    for (int ex : {450, 1599, 1600, 1601}) {
        Selection result(entry, {}, {.ex = ex});
        result.trace.emplace();
        result.rival = history::Match{"Nova", 1600, "", ex == 450};
        result.sample({.us = 2000000,
                       .notes = 1000,
                       .counts = {ex / 2, ex % 2, 0, 0, ex == 450 ? 25 : 1000 - (ex + 1) / 2}});
        ASSERT_FALSE(result.trace->empty());
        EXPECT_EQ(result.trace->front().value, std::to_string(ex - 1600));
    }
    fs::remove_all(dir);
}

TEST(Stage, RivalSettlement) {
    char dir[] = "/tmp/matches-XXXXXX";
    ASSERT_TRUE(mkdtemp(dir));
    auto db = fs::path(dir) / "history";
    Timeline timeline(bms::parse("#BPM 120\n#00019:01\n", 0, true));
    audio::Song song;
    history::Matches writes;
    auto mapping = bms::layout(bms::Mode::Normal, 0);
    history::Match frozen{"Pulse", 0};
    replay::Data replay;
    Timeline autoplay(bms::parse("#BPM 120\n#00019:01\n", 0, true), play::Assist::None, true);
    auto excluded = [&](Attempt &&a) {
        a.view.rival = frozen;
        a.view.skin.play = 0;
        auto record = history::finish("excluded", 0, bms::Mode::Normal, mapping, false, a.result(),
                                      timeline.rules);
        a.settleMatch(writes, db, record, true);
        EXPECT_FALSE(writes.pending());
        EXPECT_TRUE(history::lastMatch(db, "excluded").empty());
    };
    excluded(Attempt(autoplay, song, mapping));
    excluded(Attempt(timeline, song, mapping, {}, &replay));
    excluded(Attempt(timeline, song, mapping, {.assist = play::Assist::WidenJudgment}));
    for (int gauge : {2, 5}) {
        Attempt a(timeline, song, mapping, {.gauge = gauge});
        a.view.rival = frozen;
        auto id = std::to_string(gauge);
        auto record = [&] {
            return history::finish(id, 0, bms::Mode::Normal, mapping, false, a.result(),
                                   timeline.rules, gauge);
        };
        a.settleMatch(writes, db, record(), false);
        EXPECT_TRUE(history::lastMatch(db, id).empty());
        a.view.skin.play = 0;
        a.settleMatch(writes, db, record(), false);
        a.settleMatch(writes, db, record(), true);
        EXPECT_EQ(history::lastMatch(db, id), "Pulse 0 EX   Early exit +0");
        EXPECT_EQ(history::read(db, id).plays, 0);
        Attempt retry(timeline, song, mapping, {.gauge = gauge});
        retry.view.rival = frozen;
        retry.view.skin.play = 0;
        std::array<float, 2> pcm{};
        retry.engine.mix(pcm, 0);
        retry.tick(timeline.finishUs + 30000);
        ASSERT_EQ(retry.view.screen, Screen::Result);
        EXPECT_EQ(retry.result().stopped, gauge == 5);
        auto result = history::finish(id, 0, bms::Mode::Normal, mapping, false, retry.result(),
                                      timeline.rules, gauge);
        // Interleave another match to distinguish the stopped retry from the exit.
        auto other = record();
        writes.submit(db, other, {"Other", 1});
        retry.settleMatch(writes, db, result, true);
        EXPECT_EQ(history::lastMatch(db, id),
                  gauge == 5 ? "Pulse 0 EX   Early exit +0" : "Pulse 0 EX   Tie +0");
    }
    fs::remove_all(dir);
}

TEST(Stage, RivalRotation) {
    char dir[] = "/tmp/rotation-XXXXXX";
    ASSERT_TRUE(mkdtemp(dir));
    auto db = fs::path(dir) / "history";
    Timeline t(bms::parse("#BPM 120\n#00019:0101\n", 0, true));
    audio::Song song;
    history::Matches writes;
    auto mapping = bms::layout(bms::Mode::Normal, 0);
    const std::vector<history::Match> lineup{{"A", 0}, {"B", 1}, {"C", 2}, {"D", 2}};
    Attempt fixed(t, song, mapping);
    fixed.startMatch({});
    EXPECT_FALSE(fixed.view.rival);
    fixed.startMatch(std::span(lineup).first(1));
    std::array<float, 2> output{};
    fixed.engine.mix(output, 0);
    fixed.input(6, true, 0);
    fixed.tick(50000);
    ASSERT_TRUE(fixed.view.rival);
    EXPECT_EQ(fixed.view.rival->name, "A");
    for (bool finish : {false, true}) {
        Attempt a(t, song, mapping);
        a.startMatch(lineup);
        ASSERT_TRUE(a.view.rival);
        EXPECT_EQ(a.view.rival->name, "A");
        a.view.skin.play = 0;
        a.engine.mix(output, 0);
        a.input(6, true, 0);
        a.tick(50000);
        EXPECT_EQ(a.view.rival->name, "C");
        a.input(6, false, 100000);
        a.input(6, true, 1000000);
        if (finish) {
            a.tick(t.finishUs + 30000);
            EXPECT_EQ(a.view.screen, Screen::Result);
            EXPECT_EQ(a.view.rival->name, "D");
        }
        auto record =
            history::finish("a", 0, bms::Mode::Normal, mapping, false, a.result(), t.rules);
        EXPECT_EQ(record.ex, 4);
        a.settleMatch(writes, finish ? db : fs::path(dir), record, finish);
        if (!finish) {
            ASSERT_TRUE(writes.pending());
            Attempt retry(t, song, mapping);
            retry.startMatch(lineup);
            EXPECT_EQ(retry.view.rival->name, "A");
            writes.retry(db);
            EXPECT_FALSE(writes.pending());
        }
        EXPECT_EQ(history::lastMatch(db, "a"),
                  finish ? "D 2 EX   Win +2" : "D 2 EX   Early exit +2");
    }
    fs::remove_all(dir);
}
