#include "history.hpp"
#include "menu_records.hpp"
#include "stage.hpp"
#include <cmath>
#include <fstream>
#include <gtest/gtest.h>
#include <limits>
#include <sqlite3.h>
using namespace history;

struct History : testing::Test {
    char dir[64] = "/tmp/septone-XXXXXX";
    std::filesystem::path path;

    void SetUp() override {
        ASSERT_TRUE(mkdtemp(dir));
        path = std::filesystem::path(dir) / "db";
    }

    void TearDown() override { std::filesystem::remove_all(dir); }

    Record make(int ex, int bp, scoring::Lamp lamp) {
        scoring::Result result;
        result.lamp = lamp;
        for (int i = 1; i <= ex; i++)
            result.trace.push_back({.grade = scoring::Grade::Great, .ex = i});
        for (int i = 0; i < bp; i++)
            result.trace.push_back(
                {.grade = scoring::Grade(3 + i % 3), .ex = ex});
        return finish("chart", 42, 0, bms::layout(bms::Mode::Normal, 0), false,
                      result, bms::ChartRules{.rank = 100, .total = 300});
    }
};

TEST_F(History, Reopen) {
    EXPECT_EQ(read(path, "chart").lines()[0], "Unplayed");
    auto a = make(0, 5, scoring::Lamp::Failed);
    EXPECT_FALSE(save(path, a).previous);
    EXPECT_FALSE(save(path, a).previous);
    EXPECT_TRUE(read(path, "chart").lines()[0].contains("EX 0"));
    EXPECT_FALSE(read(path, "other").previous);
    auto b = make(20, 4, scoring::Lamp::Failed),
         c = make(17, 0, scoring::Lamp::Failed),
         d = make(17, 2, scoring::Lamp::Normal);
    b.loss = true;
    c.utc = b.utc;
    d.utc = 1;
    save(path, b);
    save(path, c);
    save(path, d);
    EXPECT_EQ(save(path, b).previous->id, a.id);
    auto h = read(path, "chart");
    ASSERT_TRUE(h.previous);
    EXPECT_EQ(h.previous->id, d.id);
    EXPECT_EQ(h.ex->id, b.id);
    EXPECT_EQ(h.bp->id, c.id);
    EXPECT_EQ(h.lamp->id, d.id);
    EXPECT_TRUE(h.lines()[1].contains("LOSS"));
    EXPECT_EQ(h.ex->counts[3], 2);
    b.seed++;
    EXPECT_THROW(save(path, b), std::runtime_error);
    EXPECT_EQ(read(path, "chart").ex->id, h.ex->id);
}

TEST_F(History, Recovery) {
    auto a = make(1, 1, scoring::Lamp::Failed),
         b = make(1, 0, scoring::Lamp::Max);
    save(path, a);
    sqlite3 *db;
    ASSERT_EQ(sqlite3_open(path.c_str(), &db), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(db, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr),
              SQLITE_OK);
    EXPECT_THROW(save(path, b), std::runtime_error);
    sqlite3_close(db);
    EXPECT_EQ(save(path, b).previous->id, a.id);
    EXPECT_EQ(read(path, "chart").ex->id, a.id);
    ASSERT_EQ(sqlite3_open(path.c_str(), &db), SQLITE_OK);
    sqlite3_exec(db, "PRAGMA user_version=2", nullptr, nullptr, nullptr);
    sqlite3_close(db);
    EXPECT_THROW(save(path, b), std::runtime_error);
    std::ofstream(path) << "garbage";
    EXPECT_THROW(save(path, b), std::runtime_error);
    EXPECT_EQ(std::filesystem::file_size(path), 7);
}

TEST_F(History, Identity) {
    EXPECT_EQ(
        identity("abc", "900150983cd24fb0d6963f7d28e17f72"),
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    EXPECT_THROW(identity("abd", "900150983cd24fb0d6963f7d28e17f72"),
                 std::runtime_error);
}

TEST_F(History, InvalidRowCannotBecomeBest) {
    auto a = make(1, 1, scoring::Lamp::Failed);
    save(path, a);
    sqlite3 *db;
    ASSERT_EQ(sqlite3_open(path.c_str(), &db), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(db, "UPDATE attempts SET bp=-1", nullptr, nullptr,
                           nullptr),
              SQLITE_OK);
    sqlite3_close(db);
    EXPECT_THROW(read(path, "chart"), std::runtime_error);
    EXPECT_THROW(save(path, make(0, 2, scoring::Lamp::Failed)),
                 std::runtime_error);
}

TEST_F(History, PendingResult) {
    play::Snapshot view{play::Screen::Result};
    auto a = make(2, 1, scoring::Lamp::Failed);
    std::optional<Record> pending = a;
    std::filesystem::create_directory(path);
    play::persist(view, pending, path);
    EXPECT_TRUE(view.unsaved);
    EXPECT_EQ(view.scores.ex, 2);
    EXPECT_EQ(view.scores.bp, 1);
    EXPECT_EQ(view.scores.bestBp, -1);
    EXPECT_EQ(pending, a);
    std::filesystem::remove(path);
    play::persist(view, pending, path);
    EXPECT_FALSE(view.unsaved);
    EXPECT_FALSE(pending);
    EXPECT_EQ(view.records.front(), "Unplayed");
    EXPECT_EQ(read(path, "chart").previous, a);
}

TEST_F(History, EmptyDatabase) {
    std::ofstream{path};
    EXPECT_EQ(read(path, "chart").lines()[0], "Unplayed");
    EXPECT_EQ(std::filesystem::file_size(path), 0);
    sqlite3 *db;
    ASSERT_EQ(sqlite3_open(path.c_str(), &db), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(db, "CREATE TABLE unrelated(x)", nullptr, nullptr,
                           nullptr),
              SQLITE_OK);
    sqlite3_close(db);
    EXPECT_THROW(read(path, "chart"), std::runtime_error);
    EXPECT_THROW(save(path, make(0, 1, scoring::Lamp::Failed)),
                 std::runtime_error);
}

TEST_F(History, RulesGroups) {
    auto a = make(10, 1, scoring::Lamp::Normal);
    EXPECT_EQ(a.rules, "normal-ln-r100-t300");
    auto b = make(1, 1, scoring::Lamp::Failed);
    EXPECT_FALSE(save(path, b).previous);
    EXPECT_EQ(read(path, "chart").ex->id, b.id);
    auto c = make(2, 1, scoring::Lamp::Failed);
    c.rules = "normal-ln-r75-t300.125";
    EXPECT_FALSE(save(path, c).previous);
    EXPECT_TRUE(
        read(path, "chart").heading().contains("Rank 75%   TOTAL 300.125"));
    auto conflict = c;
    conflict.rules = b.rules;
    EXPECT_THROW(save(path, conflict), std::runtime_error);
    EXPECT_FALSE(save(path, c).previous);
    EXPECT_EQ(save(path, make(2, 0, scoring::Lamp::Max)).previous, b);
    EXPECT_EQ(read(path, "chart").ex->ex, 2);
    for (auto bad :
         {"normal-ln-r75-t3e2", "normal-ln-r75-t+300", "normal-ln-r75-t300.0",
          "normal-ln-r75-tNaN", "normal-ln-r075-t300", "unknown"}) {
        auto invalid = make(3, 0, scoring::Lamp::Normal);
        invalid.rules = bad;
        EXPECT_THROW(save(path, invalid), std::runtime_error);
    }
}

TEST_F(History, ExactConditions) {
    for (double total : {std::numeric_limits<double>::denorm_min(), 1000000.,
                         0.1, 300., std::nextafter(300., 301.)}) {
        bms::ChartRules rules{.rank = 75, .total = total};
        if (total == 1000000.) {
            EXPECT_EQ(rules.label(), "Rank 75%   TOTAL 1e+06");
        }
        auto row = finish("x", 1, 0, bms::layout(bms::Mode::Normal, 0), false,
                          {}, rules);
        EXPECT_FALSE(save(path, row).previous);
        auto latest = read(path, "x");
        EXPECT_EQ(latest.previous, row);
        EXPECT_TRUE(latest.heading().contains(rules.label()));
        row.chart = "y";
        EXPECT_THROW(save(path, row), std::runtime_error);
    }
    auto valid = make(1, 1, scoring::Lamp::Failed);
    save(path, valid);
    sqlite3 *db;
    ASSERT_EQ(sqlite3_open(path.c_str(), &db), SQLITE_OK);
    ASSERT_EQ(
        sqlite3_exec(db, "UPDATE attempts SET rules='invalid' WHERE chart='x'",
                     nullptr, nullptr, nullptr),
        SQLITE_OK);
    sqlite3_close(db);
    EXPECT_THROW(read(path, "x"), std::runtime_error);
    EXPECT_EQ(read(path, "chart").previous, valid);
}

TEST_F(History, LatestCompletedConditions) {
    auto first = make(20, 0, scoring::Lamp::Max);
    first.rules = "normal-ln-r100-t301";
    save(path, first);
    auto a = make(5, 1, scoring::Lamp::Normal);
    auto b = make(2, 2, scoring::Lamp::Failed);
    b.rules = "normal-ln-r75-t300";
    auto c = make(1, 4, scoring::Lamp::Failed);
    c.utc = 1;
    save(path, a);
    save(path, b);
    EXPECT_EQ(save(path, c).previous, a);
    EXPECT_EQ(save(path, c).ex, a);
    auto latest = read(path, "chart");
    EXPECT_EQ(latest.previous, c);
    EXPECT_EQ(latest.ex, a);
    EXPECT_EQ(latest.bp, a);
    EXPECT_EQ(latest.lamp, a);
    EXPECT_TRUE(latest.heading().contains("Normal LN"));
    EXPECT_EQ(latest.heading(),
              "SCORE HISTORY   /   Normal LN   Rank 100%   TOTAL 300");
    sqlite3 *db;
    ASSERT_EQ(sqlite3_open(path.c_str(), &db), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(db, "UPDATE attempts SET completed=0 WHERE seq=4",
                           nullptr, nullptr, nullptr),
              SQLITE_OK);
    sqlite3_close(db);
    EXPECT_EQ(read(path, "chart").previous, b);
    ASSERT_EQ(sqlite3_open(path.c_str(), &db), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(db,
                           "UPDATE attempts SET rules='invalid' WHERE seq=3",
                           nullptr, nullptr, nullptr),
              SQLITE_OK);
    sqlite3_close(db);
    EXPECT_THROW(read(path, "chart"), std::runtime_error);
}

TEST_F(History, GaugeAndAssistPartitions) {
    auto record = [](int gauge, int shift, bool assist, int bottom = 0) {
        return finish("chart", 42, 2, bms::layout(bms::Mode::Random, 42), false,
                      {}, bms::ChartRules{.rank = 100, .total = 300}, gauge,
                      shift, assist, 0, bottom);
    };
    for (int shift : {3, 4})
        for (int floor : {0, 1, 2})
            EXPECT_FALSE(save(path, record(3, shift, false, floor)).previous);
    EXPECT_EQ(record(3, 2, false, 2).rules, record(3, 2, false).rules);
    auto standard = record(2, 0, false);
    EXPECT_FALSE(save(path, standard).previous);
    EXPECT_FALSE(save(path, record(3, 0, false)).previous);
    EXPECT_FALSE(save(path, record(3, 1, false)).previous);
    EXPECT_FALSE(save(path, record(2, 0, true)).previous);
    EXPECT_EQ(save(path, record(2, 0, false)).previous, standard);
}

TEST_F(History, ResultSkinComparesAgainstPriorAttempts) {
    play::Snapshot view{play::Screen::Result};
    auto submit = [&](int ex, int bp) {
        std::optional<Record> pending = make(ex, bp, scoring::Lamp::Failed);
        play::persist(view, pending, path);
        EXPECT_EQ(view.scores.ex, ex);
        EXPECT_EQ(view.scores.bp, bp);
    };
    submit(0, 0);
    EXPECT_EQ(view.scores.bestEx, -1);
    EXPECT_EQ(view.scores.bestBp, -1);
    submit(2, 3);
    EXPECT_EQ(view.scores.bestEx, 0);
    EXPECT_EQ(view.scores.bestBp, 0);
    submit(5, 1);
    EXPECT_EQ(view.scores.bestEx, 2);
    EXPECT_EQ(view.scores.bestBp, 0);
}

TEST_F(History, SelectionRecords) {
    const auto chart = path.parent_path() / "song.bms";
    std::ofstream(chart) << "abc";
    ConfirmedChart row{chart, "900150983cd24fb0d6963f7d28e17f72"};
    for (int mode = 0; mode < 10; ++mode) {
        auto r = make(20 + mode, mode, scoring::Lamp::Normal);
        r.chart = identity("abc", row.digest);
        r.mode = mode;
        save(path, r);
        ASSERT_EQ(read(path, r.chart).ex->mode, mode);
    }

    MenuRecords records;
    records.poll(row, path);
    records.poll(std::nullopt, path);
    EXPECT_EQ(records.current.ex, -1);
    for (auto until =
             std::chrono::steady_clock::now() + std::chrono::seconds(3);
         records.current.ex < 0 && std::chrono::steady_clock::now() < until;) {
        records.poll(row, path);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    EXPECT_EQ(totals(path).plays, 10);
    EXPECT_EQ(totals(path).clears, 10);
    EXPECT_EQ(totals(path).notes, 263);
    EXPECT_EQ(records.current.plays, 10);
    EXPECT_EQ(records.current.clears, 10);
    EXPECT_EQ(records.current.lamp, 5);
    EXPECT_EQ(records.current.ex, 29);
    EXPECT_EQ(records.current.bp, 0);
    records.reset();
    EXPECT_EQ(records.current.lamp, 0);
    auto better = make(35, 0, scoring::Lamp::Hard);
    better.chart = identity("abc", row.digest);
    save(path, better);
    for (auto until =
             std::chrono::steady_clock::now() + std::chrono::seconds(3);
         (!records.totals || records.current.ex < 0) &&
         std::chrono::steady_clock::now() < until;) {
        records.poll(row, path);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ASSERT_TRUE(records.totals);
    EXPECT_EQ(records.totals->plays, 11);
    EXPECT_EQ(records.current.lamp, 6);
    EXPECT_EQ(records.current.ex, 35);
}

TEST_F(History, SelectionTimingAndIndependentCombo) {
    scoring::Result result;
    result.trace = {
        {.offset = 0, .grade = scoring::Grade::PG, .combo = 1, .ex = 2},
        {.offset = 12, .grade = scoring::Grade::Great, .combo = 2, .ex = 3},
        {.time = 4000008, .offset = -8, .grade = scoring::Grade::Bad, .ex = 3}};
    auto r = finish("chart", 42, 0, bms::layout(bms::Mode::Normal, 0), false,
                    result, bms::ChartRules{.rank = 100, .total = 300});
    save(path, r);
    save(path, r);
    auto best = read(path, "chart");
    ASSERT_TRUE(best.ex && best.ex->timing);
    EXPECT_EQ(best.ex->timing->early, 1);
    EXPECT_EQ(best.ex->timing->late, 1);
    EXPECT_EQ(totals(path).seconds, 4);
    EXPECT_EQ(best.combo, 2);
    ++r.timing->combo;
    EXPECT_THROW(save(path, r), std::runtime_error);
    auto better = make(4, 0, scoring::Lamp::Normal);
    save(path, better);
    best = read(path, "chart");
    EXPECT_EQ(best.combo, 2);
    EXPECT_EQ(best.ex, better);
    EXPECT_EQ(best.plays, 2);
    sqlite3 *db = nullptr;
    ASSERT_EQ(sqlite3_open(path.c_str(), &db), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(db, "DROP TABLE attempt_timing", nullptr, nullptr,
                           nullptr),
              SQLITE_OK);
    sqlite3_close(db);

    EXPECT_FALSE(totals(path).seconds);
    best = read(path, "chart");
    ASSERT_TRUE(best.ex);
    EXPECT_FALSE(best.ex->timing);
    EXPECT_FALSE(best.combo);
    EXPECT_EQ(best.plays, 2);
    // Even a privileged CI process must leave legacy databases untouched.
    {
        ASSERT_EQ(
            sqlite3_open_v2(path.c_str(), &db, SQLITE_OPEN_READONLY, nullptr),
            SQLITE_OK);
        std::unique_ptr<sqlite3, decltype(&sqlite3_close)> reader(
            db, sqlite3_close);
        sqlite3_stmt *stmt = nullptr;
        ASSERT_EQ(sqlite3_prepare_v2(
                      db,
                      "SELECT 1 FROM sqlite_master WHERE name='attempt_timing'",
                      -1, &stmt, nullptr),
                  SQLITE_OK);
        std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> query(
            stmt, sqlite3_finalize);
        EXPECT_EQ(sqlite3_step(stmt), SQLITE_DONE);
    }
    auto tied = make(4, 1, scoring::Lamp::Normal);
    tied.timing->combo = 3;
    save(path, tied);
    auto lower = make(3, 0, scoring::Lamp::Normal);
    lower.timing->combo = 2;
    save(path, lower);
    best = read(path, "chart");
    ASSERT_TRUE(best.ex);
    EXPECT_EQ(best.ex->id, better.id);
    EXPECT_FALSE(best.ex->timing);
    EXPECT_EQ(best.combo, 3);
    auto other = make(5, 0, scoring::Lamp::Normal);
    other.rules = "assist-" + other.rules;
    other.timing->combo = 5;
    save(path, other);
    // read() selects the latest completed attempt's rules.
    EXPECT_EQ(read(path, "chart").combo, 5);
    save(path, make(1, 0, scoring::Lamp::Normal));
    EXPECT_EQ(read(path, "chart").combo, 3);
}

TEST_F(History, OrphanTimingConflictRollsBack) {
    auto record = make(3, 0, scoring::Lamp::Normal);
    record.timing->combo = 3;
    save(path, record);
    sqlite3 *raw = nullptr;
    ASSERT_EQ(sqlite3_open(path.c_str(), &raw), SQLITE_OK);
    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db(raw, sqlite3_close);
    ASSERT_EQ(
        sqlite3_exec(raw, "DELETE FROM attempts", nullptr, nullptr, nullptr),
        SQLITE_OK);
    for (bool timed : {true, false}) {
        if (!timed)
            record.timing.reset();
        try {
            save(path, record);
            FAIL() << "Expected a conflict";
        } catch (const std::runtime_error &e) {
            EXPECT_STREQ(e.what(), "Conflicting attempt ID");
        }
        EXPECT_EQ(totals(path).plays, 0);
        sqlite3_stmt *stmt = nullptr;
        ASSERT_EQ(sqlite3_prepare_v2(raw, "SELECT combo FROM attempt_timing",
                                     -1, &stmt, nullptr),
                  SQLITE_OK);
        std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> query(
            stmt, sqlite3_finalize);
        ASSERT_EQ(sqlite3_step(stmt), SQLITE_ROW);
        EXPECT_EQ(sqlite3_column_int(stmt, 0), 3);
        EXPECT_EQ(sqlite3_step(stmt), SQLITE_DONE);
    }
    save(path, make(1, 0, scoring::Lamp::Normal));
    EXPECT_EQ(totals(path).plays, 1);
}

TEST_F(History, StoppedRunCannotImproveBPWithUnjudgedHeads) {
    auto completed = make(6, 2, scoring::Lamp::Normal);
    save(path, completed);
    scoring::Result stopped{.trace = {{.grade = scoring::Grade::Empty},
                                      {.grade = scoring::Grade::Miss}},
                            .stopped = true};
    auto record = finish(
        "chart", 42, 0, bms::layout(bms::Mode::Normal, 0), false, stopped,
        bms::ChartRules{.rank = 100, .total = 300}, 2, 0, false, 8);
    EXPECT_EQ(record.bp, 9);
    EXPECT_EQ(record.counts[4], 8);
    EXPECT_EQ(stopped.trace.size(), 2u);
    save(path, record);
    EXPECT_EQ(read(path, "chart").bp, completed);
    auto legacy = make(0, 1, scoring::Lamp::Failed);
    save(path, legacy);
    save(path, make(6, 2, scoring::Lamp::Normal));
    EXPECT_EQ(read(path, "chart").bp, legacy);
}

TEST_F(History, StoppedSummaryHasSeparateEventCountsAndRecordBP) {
    scoring::Result stopped{.trace = {{.grade = scoring::Grade::Empty},
                                      {.grade = scoring::Grade::Miss}},
                            .stopped = true};
    auto makeStopped = [&]() {
        return finish("chart", 42, 0, bms::layout(bms::Mode::Normal, 0), false,
                      stopped, bms::ChartRules{.rank = 100, .total = 300}, 3, 0,
                      false, 8);
    };
    play::Snapshot s{play::Screen::Result};
    std::optional<Record> pending = makeStopped();
    play::persist(s, pending, path);
    EXPECT_EQ(s.scores.bp, 9);
    EXPECT_EQ(read(path, "chart").bp->bp, 9);
    pending = makeStopped();
    play::persist(s, pending, path);
    EXPECT_EQ(s.scores.bestBp, 9);
    auto file = path.parent_path() / "result.luaskin";
    std::ofstream(file) << R"(
local s=require("main_state")
return {w=1920,h=1080,destination={{id="summary",dst={{x=0,y=0,w=1,h=1}},
draw=function() return s.number(177)==9 and s.number(176)==9 and s.number(84)==1 and
 s.number(114)==1 and s.number(425)==1 and s.number(426)==2 end}}}
)";
    Selection skin(file, {}, s.scores);
    skin.sample({.notes = 8, .counts = {0, 0, 0, 0, 1, 1}});
    EXPECT_TRUE(skin.visible("summary"));
}

TEST_F(History, ChargeConditions) {
    for (bool cn : {true, false})
        for (bool hcn : {true, false}) {
            bms::ChartRules rules{
                .rank = 100, .total = 300, .cn = cn, .hcn = hcn};
            auto record =
                finish("same", 0, 0, bms::layout(bms::Mode::Normal, 0), false,
                       {}, rules);
            EXPECT_FALSE(save(path, record).previous);
            EXPECT_TRUE(
                read(path, "same").heading().contains(conditions(rules)));
        }
}

TEST_F(History, OutcomeRestart) {
    auto chart =
        bms::load(std::filesystem::path(REFERENCE_DIR) / "taps.bms", 0, true);
    play::Timeline timeline(chart);
    auto mapping = bms::layout(bms::Mode::Normal, 0);
    auto playTaps = [&](int assist, int early) {
        audio::Song song;
        play::Attempt attempt(timeline, song, mapping,
                              {.assist = assist, .gauge = 4, .shift = 1});
        std::array<float, 2> samples{};
        attempt.engine.mix(samples, 0);
        for (auto &note : timeline.notes)
            if (early >= 0 || note.start == 500000)
                attempt.input(note.lane, true, note.start - std::max(early, 0));
        attempt.tick(timeline.finish + 30000);
        return finish("chart", 0, 0, mapping, false, attempt.result(),
                      timeline.rules, 4, 1, timeline.assisted(0, assist),
                      timeline.judgments);
    };
    auto perfect = playTaps(0, 0);
    auto worse = playTaps(0, 50000);
    auto widened = playTaps(1, 50000);
    auto failed = playTaps(0, -1);
    auto old = playTaps(0, 0);
    old.rules = "assist-" + perfect.rules;
    EXPECT_FALSE(save(path, old).previous);
    EXPECT_EQ(read(path, "chart").lamp, old);
    EXPECT_FALSE(read(path, "chart", true).previous);
    EXPECT_EQ(perfect.rules, "g41-normal-ln-r125-t104");
    EXPECT_EQ(widened.rules, "assist-v2-" + perfect.rules);
    EXPECT_EQ(perfect.ex, 16);
    EXPECT_EQ(worse.ex, 8);
    EXPECT_EQ(widened.ex, 16);
    EXPECT_EQ(widened.counts[0], 8);
    EXPECT_EQ(worse.counts[1], 8);
    EXPECT_EQ(failed.counts[4], 7);
    EXPECT_EQ(skinLamp(widened.lamp), 2);
    EXPECT_EQ(worse.lamp, scoring::Lamp::Perfect);
    EXPECT_EQ(failed.lamp, scoring::Lamp::Failed);
    auto chords = bms::load(
        std::filesystem::path(REFERENCE_DIR) / "outcomes.bms", 0, true);
    play::Timeline holds(chords);
    audio::Song song;
    play::Attempt hazard(holds, song, mapping, {.gauge = 5});
    std::array<float, 2> samples{};
    hazard.engine.mix(samples, 0);
    hazard.input(1, true, 1160000);
    hazard.input(6, true, 1160000);
    hazard.tick(1180000);
    ASSERT_TRUE(hazard.result().stopped);
    auto stopped = finish("chord", 0, 0, mapping, false, hazard.result(),
                          holds.rules, 5, 0, false, holds.judgments);
    EXPECT_EQ(stopped.counts[3], 2);
    EXPECT_EQ(stopped.counts[4], 4);
    EXPECT_EQ(stopped.bp, 6);
    EXPECT_EQ(stopped.lamp, scoring::Lamp::Failed);

    // #70: two effective assists on this LN chart share one rules key.
    auto assistedHold = [&](int mask) {
        play::Timeline modified(chords, mask);
        play::Attempt attempt(modified, song, mapping, {.assist = mask});
        attempt.engine.mix(samples, 0);
        attempt.input(1, true, 1000000);
        attempt.tick(modified.finish + 30000);
        return finish("hold", 0, 0, mapping, false, attempt.result(),
                      modified.rules, 2, 0, modified.assisted(0, mask),
                      modified.judgments);
    };
    auto legacy = assistedHold(8);
    auto wide = assistedHold(1);
    EXPECT_TRUE(legacy.rules.starts_with("assist-"));
    EXPECT_EQ(legacy.rules, wide.rules);

    // Only the child opens the writer before the first reload.
    GTEST_FLAG_SET(death_test_style, "fast");
    ASSERT_EXIT(
        {
            save(path, worse);
            save(path, perfect);
            save(path, widened);
            save(path, stopped);
            save(path, legacy);
            save(path, wide);
            std::_Exit(0);
        },
        testing::ExitedWithCode(0), "");
    EXPECT_EQ(read(path, "chord").previous, stopped);
    EXPECT_EQ(read(path, "hold").previous, wide);
    EXPECT_EQ(save(path, wide).previous, legacy);
    auto assisted = read(path, "chart");
    EXPECT_EQ(assisted.previous, widened);
    EXPECT_EQ(assisted.plays, 1);
    EXPECT_EQ(assisted.lamp, widened);
    EXPECT_EQ(assisted.ex, widened);
    EXPECT_EQ(read(path, "chart", true).lamp, perfect);
    EXPECT_EQ(read(path, "chart", true).previous, perfect);
    EXPECT_FALSE(save(path, old).previous);
    EXPECT_EQ(playTaps(1, -1).lamp, scoring::Lamp::Failed);
    auto prior = save(path, failed);
    EXPECT_EQ(prior.previous, perfect);
    EXPECT_EQ(prior.plays, 2);
    auto latest = read(path, "chart");
    EXPECT_EQ(latest.previous, failed);
    EXPECT_EQ(latest.ex, perfect);
    EXPECT_EQ(latest.combo, 8);
    EXPECT_EQ(latest.plays, 3);
}

TEST_F(History, AutoplayCannotReplaceBest) {
    auto first = make(1, 1, scoring::Lamp::Failed);
    save(path, first);
    play::Snapshot view;
    view.skin.autoplay = true;
    std::optional<Record> pending = make(6, 0, scoring::Lamp::Max);
    play::persist(view, pending, path);
    auto h = read(path, "chart");
    ASSERT_TRUE(h.previous);
    EXPECT_EQ(h.previous->id, first.id);
    EXPECT_EQ(h.ex->id, first.id);
    EXPECT_EQ(h.lamp->id, first.id);
    EXPECT_EQ(h.bp->id, first.id);
}
