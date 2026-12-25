#include "score_saves.hpp"
#include "stage.hpp"
#include "prism.hpp"
#include <fstream>
#include <gtest/gtest.h>
#include <sqlite3.h>

namespace play {
namespace {
struct ScoreRetry : testing::Test {
    char dir[64] = "/tmp/septone-XXXXXX";
    std::filesystem::path db;
    Snapshot view{Screen::Result};

    void SetUp() override {
        ASSERT_TRUE(mkdtemp(dir));
        db = std::filesystem::path(dir) / "scores";
    }

    void TearDown() override {
        std::filesystem::remove_all(dir);
    }

    void render(const std::filesystem::path &root, bool breakSkin = false) {
        Timeline t(bms::parse("#BPM 120\n#00019:01\n", 0, true));
        Stage stage;
        auto &s = stage.state;
        s.screen = Screen::Result;
        s.skin.us = 2000000;
        std::filesystem::create_directory(db);
        ScoreSaves saves(db);
        auto current = song();
        saves.submit(s, current, 0);
        ASSERT_TRUE(s.unsaved);
        std::stop_source stop;
        int frame = 0;
        stage.draw(stop.get_token(), 0, root, dir, t, bms::layout(bms::Mode::Normal, 0),
                   [&](auto pixels, const Selection &skin) {
                       if (root == dir) {
                           bool notice = false;
                           for (int y = 76; y < 98; ++y) {
                               for (int x = 400; x < 640; ++x) {
                                   notice |= (pixels[y * 960 + x] & 0xffffff) == prism::text;
                               }
                           }
                           EXPECT_EQ(notice, frame == 0);
                       }
                       EXPECT_EQ(skin.visible("whiteBar"), frame == 0 || breakSkin);
                       EXPECT_EQ(skin.visible("best_miss"), frame != 0 && !breakSkin);
                       if (++frame == 1) {
                           if (breakSkin) {
                               std::filesystem::remove(root / "WMII_FHD/result/result.luaskin");
                           }
                           std::filesystem::remove(db);
                           history::save(db, song());
                           saves.poll(s, 2000);
                           EXPECT_FALSE(s.unsaved);
                           s.skin.us += 2000000;
                       } else {
                           stop.request_stop();
                       }
                   },
                   {960, 540});
        EXPECT_FALSE(stage.failed);
        EXPECT_EQ(frame, 2);
    }

    history::Record song() {
        return history::finish("song", 42, bms::Mode::Normal, bms::layout(bms::Mode::Normal, 0),
                               false, {}, bms::ChartRules{.rank = 100, .total = 300});
    }
};

TEST_F(ScoreRetry, RenderRecovery) {
    auto root = std::filesystem::path(dir);
    auto result = root / "WMII_FHD/result";
    std::filesystem::create_directories(result);
    std::ofstream(result / "result.luaskin") << R"(
local state=require("main_state")
local id=state.number(176)<0 and "whiteBar" or "best_miss"
return {w=1920,h=1080,destination={{id=id,dst={{x=0,y=0,w=1,h=1}}}}}
)";
    render(root);
    std::filesystem::remove(db);
    render(root, true);
}

TEST_F(ScoreRetry, LocalResult) {
    auto root = std::getenv("SEPTONE_PLAY_ROOT");
    if (!root) {
        GTEST_SKIP();
    }
    render(root);
}

TEST_F(ScoreRetry, RecoveryOnResult) {
    auto first = song(), current = song();
    history::save(db, first);
    sqlite3 *lock;
    ASSERT_EQ(sqlite3_open(db.c_str(), &lock), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(lock, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr), SQLITE_OK);
    ScoreSaves saves(db);
    view.matchPending = view.replayError = true;
    saves.submit(view, current, 100);
    ScoreStage result(saves, Screen::Result, false, false, false);
    EXPECT_TRUE(view.unsaved);
    result.poll(view, 2100);
    EXPECT_TRUE(view.unsaved);
    sqlite3_close(lock);
    result.poll(view, 4099);
    EXPECT_TRUE(view.unsaved);
    result.poll(view, 4100);
    EXPECT_FALSE(view.unsaved);
    EXPECT_TRUE(view.matchPending);
    EXPECT_TRUE(view.replayError);
    EXPECT_EQ(view.scores.bestEx, 0);
    EXPECT_EQ(history::read(db, "song").previous, current);
}

TEST_F(ScoreRetry, SongRetryAndShutdown) {
    auto a = song(), b = song();
    ASSERT_NE(a.id, b.id);
    std::filesystem::create_directory(db);
    {
        ScoreSaves saves(db);
        saves.submit(view, a, 0);
        saves.leave();
        view = Snapshot{Screen::Result};
        saves.submit(view, b, 5000);
        EXPECT_TRUE(view.unsaved);
        saves.leave();
        std::filesystem::remove(db);
    }
    EXPECT_EQ(history::save(db, b).previous, a);
    EXPECT_EQ(history::read(db, "song").plays, 2);
}

TEST_F(ScoreRetry, CapacityAndDuplicate) {
    std::filesystem::create_directory(db);
    ScoreSaves saves(db);
    auto a = song();
    for (int i = 0; i < 8; ++i) {
        ASSERT_TRUE(saves.available());
        saves.submit(view, i ? song() : a, 0);
        saves.leave();
    }
    EXPECT_FALSE(ScoreStage(saves, Screen::Game, false, false, false).allowed());
    EXPECT_TRUE(ScoreStage(saves, Screen::Game, true, false, false).allowed());
    EXPECT_TRUE(ScoreStage(saves, Screen::Game, false, true, false).allowed());
    EXPECT_TRUE(ScoreStage(saves, Screen::Game, false, false, true).allowed());
    std::filesystem::remove(db);
    history::save(db, a);
    EXPECT_TRUE(saves.available());
    EXPECT_EQ(history::read(db, "song").plays, 8);
}

TEST_F(ScoreRetry, LeaveBeforeNextTick) {
    std::filesystem::create_directory(db);
    ScoreSaves saves(db);
    auto current = song();
    saves.submit(view, current, 0);
    std::filesystem::remove(db);
    for (auto screen : {Screen::Decide, Screen::Game}) {
        ScoreStage stage(saves, screen, false, false, false);
        EXPECT_TRUE(stage.allowed());
        stage.poll(view, 2000);
    }
    EXPECT_FALSE(std::filesystem::exists(db));
    {
        ScoreStage result(saves, Screen::Result, false, false, false);
        result.poll(view, 1999);
        EXPECT_FALSE(std::filesystem::exists(db));
    }
    EXPECT_EQ(history::read(db, "song").previous, current);
    saves.leave();
    EXPECT_EQ(history::read(db, "song").plays, 1);
}

TEST_F(ScoreRetry, FailureDefersOnlyTheSameChart) {
    ScoreSaves saves(db);
    auto invalid = song();
    invalid.rules.clear();
    saves.submit(view, invalid, 0);
    ASSERT_TRUE(view.unsaved);
    saves.leave();
    saves.submit(view, song(), 1000);
    EXPECT_TRUE(view.unsaved);
    auto other = song();
    other.chart = "other";
    saves.submit(view, other, 2000);
    EXPECT_FALSE(view.unsaved);
    saves.poll(view, 4000);
    EXPECT_FALSE(view.unsaved);
    EXPECT_EQ(history::read(db, "other").previous, other);
    EXPECT_EQ(history::read(db, "song").plays, 0);
}

TEST_F(ScoreRetry, RestartPreservesFailedScore) {
    for (auto key : {settings::Key5, settings::Key7}) {
        auto current = song();
        std::filesystem::create_directory(db);
        ScoreSaves saves(db);
        view = Snapshot{Screen::Result};
        saves.submit(view, current, 0);
        {
            ScoreStage stage(saves, view.screen, false, false, false);
            Flow flow;
            flow.begin(0);
            flow.timing = {100, 5000, 200};
            flow.edge(view, key, true, false, 101);
            EXPECT_EQ(flow.advance(view, 301), Command::None);
            auto command = flow.advance(view, 302);
            ASSERT_EQ(command, key == settings::Key5 ? Command::Reroll : Command::Retry);
            RetrySeeds seeds{42, {}, false};
            std::mt19937 rng(42);
            restart(view, seeds, command, false, false, rng);
            ASSERT_EQ(view.screen, Screen::Game);
            std::filesystem::remove(db);
        }
        EXPECT_EQ(history::read(db, "song").previous, current);
        std::filesystem::remove(db);
    }
}

TEST_F(ScoreRetry, ConflictDoesNotBlockLaterScore) {
    auto a = song(), b = song();
    history::save(db, a);
    ++a.seed;
    ScoreSaves saves(db);
    saves.submit(view, a, 0);
    EXPECT_TRUE(view.unsaved);
    saves.leave();
    saves.submit(view, b, 0);
    EXPECT_FALSE(view.unsaved);
    saves.poll(view, 2000);
    EXPECT_FALSE(view.unsaved);
    EXPECT_EQ(history::read(db, "song").previous, b);
}
}
}
