#include "audio.hpp"
#include "chart.hpp"
#include "course.hpp"
#include "failure.hpp"
#include "replay.hpp"
#include <format>
#include <fstream>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <sqlite3.h>
#include <thread>

namespace {
namespace fs = std::filesystem;

struct CourseTest : testing::Test {
    fs::path root;

    void SetUp() override {
        auto dir = (fs::temp_directory_path() / "courses-XXXXXX").string();
        ASSERT_NE(mkdtemp(dir.data()), nullptr);
        root = dir;
    }

    void TearDown() override {
        if (!root.empty()) {
            fs::remove_all(root);
        }
    }

    void readAttempt(const fs::path &db, nlohmann::json &data) {
        sqlite3 *raw = nullptr;
        ASSERT_EQ(sqlite3_open_v2(db.c_str(), &raw, SQLITE_OPEN_READONLY, nullptr), SQLITE_OK);
        std::unique_ptr<sqlite3, decltype(&sqlite3_close)> handle(raw, sqlite3_close);
        sqlite3_stmt *stmt = nullptr;
        ASSERT_EQ(sqlite3_prepare_v2(raw, "SELECT payload FROM attempts", -1, &stmt, nullptr),
                  SQLITE_OK);
        std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> query(stmt, sqlite3_finalize);
        ASSERT_EQ(sqlite3_step(stmt), SQLITE_ROW);
        data = nlohmann::json::parse(reinterpret_cast<const char *>(sqlite3_column_text(stmt, 0)));
        EXPECT_EQ(sqlite3_step(stmt), SQLITE_DONE);
    }

    std::string slot(std::string name, std::string bytes = "#BPM 120\n#00118:01\n") {
        auto path = root / name;
        std::ofstream(path) << bytes;
        std::string hex;
        for (unsigned char ch : path.string()) {
            hex += std::format("{:02x}", ch);
        }
        return "[\"" + history::sha256(bytes) + "\",\"" + hex + "\"]";
    }

    std::string payload(std::string list,
                        std::string rules = "\"grade_mirror\",\"gauge_lr2\",\"ln\"") {
        return "{\"constraint\":[" + rules + "],\"songs\":[" + list + "]}";
    }
};

TEST_F(CourseTest, OrderedAndIsolated) {
    auto a = slot("a.bms"), b = slot("b.bme");
    auto data = payload(a + "," + b + "," + a);
    auto skin = root / "preview.luaskin";
    std::ofstream(skin) << R"(
local row={dst={{x=0,y=0,w=10,h=20}}}
return {type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
    text={{id="title",ref=12}},destination={{id="title",dst=row.dst}}}
)";
    auto table = root / "tables.tsv";
    std::ofstream(table) << "Table\tCourses\tGrade\t" << history::sha256(data)
                         << "\tcourse:" << data << "\n";
    Selection menu(skin, table);
    menu.open();
    menu.open();
    EXPECT_EQ(menu.title(), "Grade");
    EXPECT_FALSE(menu.highlighted());
    EXPECT_TRUE(menu.neighbors.empty());
    menu.open();
    ASSERT_EQ(menu.confirmedCourse(), data);
    EXPECT_FALSE(menu.confirmed());
    EXPECT_FALSE(course::check("{\"version\":1," + data.substr(1), bms::Mode::Mirror, 3));
    auto plan = course::check(menu.confirmedCourse(), bms::Mode::Mirror, 3);
    ASSERT_TRUE(plan) << plan.error();
    ASSERT_EQ(plan->songs.size(), 3);
    EXPECT_EQ(plan->songs[0].path, root / "a.bms");
    EXPECT_EQ(plan->songs[1].path, root / "b.bme");
    EXPECT_EQ(plan->songs[2], plan->songs[0]);
    EXPECT_EQ(plan->mode, bms::Mode::Mirror);
    EXPECT_EQ(plan->gauge, 7);
    EXPECT_EQ(plan->rules[3], "gauge_lr2");
    EXPECT_EQ(plan->rules[4], "ln");
    menu.back();
    EXPECT_TRUE(menu.confirmedCourse().empty());
    EXPECT_EQ(menu.folderDepth(), 1);
}

TEST_F(CourseTest, RejectsWholeCourse) {
    auto a = slot("a.bms"), b = slot("b.bms", "#BPM 120\n#00111:01\n");
    auto missing = "[\"" + std::string(32, 'a') + "\",\"-\"]";
    EXPECT_EQ(course::check(payload(a + "," + a + "," + missing), bms::Mode::Normal, 2).error(),
              "Song 3: missing. Rescan tables.");
    EXPECT_EQ(course::check(payload(a + "," + b), bms::Mode::Normal, 2).error(),
              "Song 2: requires seven-key SP.");
    std::ofstream(root / "a.bms") << "changed";
    EXPECT_EQ(course::check(payload(a + "," + missing), bms::Mode::Normal, 2).error(),
              "Song 1: changed. Rescan tables.");
    fs::remove(root / "a.bms");
    EXPECT_EQ(course::check(payload(a), bms::Mode::Normal, 2).error(),
              "Song 1: missing. Rescan tables.");
    EXPECT_FALSE(course::check(payload(""), bms::Mode::Normal, 0));
    EXPECT_FALSE(course::check(payload(a, "\"other\""), bms::Mode::Normal, 0));
}

TEST_F(CourseTest, RejectsReplacedLinkAndUnsupportedModes) {
    auto original = slot("original.bms");
    auto link = slot("link.bms");
    fs::remove(root / "link.bms");
    fs::create_symlink(root / "original.bms", root / "link.bms");
    EXPECT_FALSE(course::check(payload(link), bms::Mode::Normal, 0));
    auto dp = slot("dp.bms", "#BPM 120\n#00118:01\n#00121:01\n");
    auto pms = slot("chart.pms");
    auto bmson = slot("chart.bmson", R"({"version":"1.0.0","info":{"mode_hint":"beat-14k"}})");
    for (const auto &bad : {dp, pms, bmson}) {
        auto check = course::check(payload(original + "," + bad), bms::Mode::Normal, 0);
        ASSERT_FALSE(check);
        EXPECT_EQ(check.error(), "Song 2: requires seven-key SP.");
    }
    std::stop_source stop;
    stop.request_stop();
    EXPECT_FALSE(course::check(payload(original), bms::Mode::Normal, 0, stop.get_token()));
}

TEST_F(CourseTest, ReferenceConstraints) {
    auto a = slot("a.bms");
    for (int mode = 0; mode <= 9; mode++) {
        EXPECT_EQ(course::check(payload(a, "\"grade\",\"grade_random\""), bms::Mode(mode), 0)->mode,
                  bms::Mode::Normal);
        EXPECT_EQ(course::check(payload(a), bms::Mode(mode), 0)->mode,
                  mode == 1 ? bms::Mode::Mirror : bms::Mode::Normal);
        EXPECT_EQ(course::check(payload(a, "\"grade_random\""), bms::Mode(mode), 0)->mode,
                  mode <= 5 ? bms::Mode(mode) : bms::Mode::Normal);
    }
    for (auto profile : {"gauge_lr2", "gauge_5k", "gauge_7k", "gauge_9k", "gauge_24k"}) {
        for (int g = 0; g < 6; g++) {
            auto plan = course::check(
                payload(a, std::format("\"{}\",\"no_speed\",\"no_good\",\"cn\"", profile)),
                bms::Mode::Random, g);
            ASSERT_TRUE(plan);
            EXPECT_EQ(plan->gauge, g < 3 ? 6 : g == 3 ? 7 : 8);
            EXPECT_EQ(plan->rules[3], profile);
            EXPECT_EQ(plan->rules[2], "no_good");
        }
    }
}
} // namespace

TEST_F(CourseTest, LatestConfirmationReplacesPendingResult) {
    auto good = payload(slot("good.bms"));
    auto bad = payload(slot("bad.bms", "#BPM 120\n#00111:01\n"));
    course::Entry entry;
    entry.start(good, {});
    entry.start(bad, {});
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (entry.checking() && std::chrono::steady_clock::now() < deadline) {
        entry.poll();
        std::this_thread::yield();
    }
    EXPECT_EQ(entry.lines.front(), "Song 1: requires seven-key SP.");
    entry.start(good, {});
    entry.clear();
    entry.poll();
    EXPECT_TRUE(entry.lines.front().empty());
}

TEST_F(CourseTest, RunAndRetry) {
    auto song = slot("first.bms");
    auto plan = course::check(payload(song + "," + song), bms::Mode::Normal, 0);
    ASSERT_TRUE(plan);
    course::Run run(*plan, "version");
    history::Record rec{};
    rec.chart = "chart";
    rec.ex = 2;
    run.record(rec, 97, true);
    EXPECT_EQ(run.outcome, "running");
    EXPECT_EQ(run.gauge.initial, 97);
    run.record(rec, 94, true);
    EXPECT_EQ(run.outcome, "passed");
    EXPECT_EQ(run.total.ex, 4);
    auto path = root / "new" / "courses.sqlite3";
    EXPECT_FALSE(run.save(root));
    ASSERT_TRUE(run.save(path));
    EXPECT_TRUE(run.save(path));
    course::Run failed(*plan, "version");
    failed.record(rec, 0, true);
    EXPECT_EQ(failed.outcome, "failed");
    course::Run withdrawn(*plan, "version");
    withdrawn.record(rec, 90, false);
    EXPECT_EQ(withdrawn.outcome, "withdrawn");
}

TEST_F(CourseTest, LocalCourse) {
    auto skins = std::getenv("SEPTONE_PLAY_ROOT"), chart = std::getenv("SEPTONE_PLAY_CHART");
    if (!skins || !chart) {
        GTEST_SKIP();
    }
    std::string hex;
    for (unsigned char c : std::string(chart)) {
        hex += std::format("{:02x}", c);
    }
    auto digest = history::sha256(bms::source(chart).bytes);
    auto song = "[\"" + digest + "\",\"" + hex + "\"]";
    auto data = payload(song + "," + song, R"("grade_random","gauge_7k")");
    auto table = root / "tables.tsv";
    std::ofstream(table) << "Table\tCourses\tGrade\t" << history::sha256(data)
                         << "\tcourse:" << data << "\nTable\tCourses\tOther\t" << digest << "\t"
                         << hex << "\n";
    Selection menu(fs::path(skins) / "Luxe_Flat/music_select.luaskin", table, {},
                   {.folderDepth = 2});
    const auto title = SongDetails(bms::source(chart).decode(0, true), false).title;
    ASSERT_FALSE(title.empty());
    auto matches = [&](const std::string &id) {
        return std::ranges::count_if(menu.items(), [&](const auto &it) {
                   return it.id == id && it.text == title;
               }) == 1;
    };
    for (int i = 0; i < 200 && !matches("default_info_course1"); ++i) {
        menu.sample({.us = 500000 + i * 5000});
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    EXPECT_TRUE(menu.confirmedCourse().empty());
    EXPECT_TRUE(menu.visible("course_info_option_panel"));
    EXPECT_FALSE(menu.visible("default_info_title"));
    EXPECT_TRUE(menu.visible("random_ok"));
    EXPECT_TRUE(menu.visible("gauge_7keys"));
    EXPECT_TRUE(matches("default_info_course1"));
    EXPECT_TRUE(matches("default_info_course2"));
    menu.sample({.us = 1600000}, 0, {}, true, 1);
    menu.sample({.us = 2000000});
    EXPECT_FALSE(menu.visible("default_info_course1"));
    EXPECT_FALSE(menu.visible("course_info_option_panel"));
    EXPECT_FALSE(menu.visible("random_ok"));
    menu.sample({.us = 2100000}, 0, {}, true, -1, Selection::Navigation::None);
    menu.open();
    ASSERT_EQ(menu.courseVersion(), history::sha256(data));
    auto plan = course::check(menu.confirmedCourse(), bms::Mode::Normal, 0);
    ASSERT_TRUE(plan) << plan.error();
    Selection result(fs::path(skins) / "WMII_FHD/result/courseResult.luaskin", {}, {100, 5});
    result.sample({.us = 2000000, .counts = {50, 0, 0, 0, 5, 0}});
    EXPECT_FALSE(result.items().empty());
}

TEST_F(CourseTest, RestartAndIsolation) {
    auto song = slot("stage.bms");
    auto plan = course::check(payload(song + "," + song), bms::Mode::Normal, 0);
    ASSERT_TRUE(plan);
    auto db = root / "courses.sqlite3", regular = root / "history.sqlite3";
    history::Record rec{};
    rec.chart = history::sha256("chart");
    rec.ex = 2;
    course::Run attempt(*plan, "v1");
    attempt.record(rec, 90.125f, true);
    attempt.record(rec, 85, true);
    ASSERT_TRUE(attempt.save(db));
    ASSERT_TRUE(attempt.save(db));
    EXPECT_THROW(history::saveCourse(db, attempt.id, "{}"), std::runtime_error);
    EXPECT_EQ(history::totals(regular).plays, 0);
    EXPECT_FALSE(history::read(regular, rec.chart, true).previous);
    EXPECT_FALSE(fs::exists(regular));
    nlohmann::json data;
    ASSERT_NO_FATAL_FAILURE(readAttempt(db, data));
    EXPECT_FALSE(data.contains("schema"));
    EXPECT_EQ(data.at("version"), "v1");
    EXPECT_EQ(data.at("outcome"), "passed");
    EXPECT_EQ(data.at("rules")[0], "grade_mirror");
    EXPECT_EQ(data.at("slots").size(), 2u);
    EXPECT_EQ(data.at("results")[1]["start"], 90.125);
}

TEST_F(CourseTest, UndefinedHoldOnly) {
    std::string notes = "#BPM 120\n#00159:0101\n";
    EXPECT_EQ(bms::parse(notes, 0, true, bms::Hold::CN).notes.at(0).type, bms::Hold::CN);
    EXPECT_EQ(bms::parse("#LNMODE 1\n" + notes, 0, true, bms::Hold::CN).notes.at(0).type,
              bms::Hold::LN);
}

TEST_F(CourseTest, LocalOptions) {
    auto plan =
        course::check(payload(slot("chart.bms"), "\"grade\",\"no_speed\""), bms::Mode::Mirror, 4);
    ASSERT_TRUE(plan);
    settings::LaneView original;
    original.mode = bms::Mode::Mirror;
    original.assist = play::Assist::WidenJudgment | play::Assist::JudgmentGuide;
    original.shift = 2;
    auto effective = plan->apply(original);
    EXPECT_EQ(effective.mode, bms::Mode::Normal);
    EXPECT_EQ(effective.fix, 0);
    EXPECT_EQ(effective.speed, 100);
    EXPECT_FALSE(effective.sudden);
    EXPECT_EQ(effective.assist, play::Assist::None);
    EXPECT_EQ(effective.shift, 0);
    EXPECT_EQ(original.mode, bms::Mode::Mirror);
}

TEST_F(CourseTest, ClosingErrorPreservesSettledStage) {
    auto slot1 = slot("chart.bms");
    auto plan = course::check(payload(slot1 + "," + slot1), bms::Mode::Normal, 0);
    ASSERT_TRUE(plan);
    history::Record record{};
    course::Run run(*plan, "v1");
    EXPECT_EQ(run.confirmation(1), 1);
    run.record(record, 90, true);
    EXPECT_EQ(run.confirmation(1), -1);
    auto error = run;
    error.interrupt(failure::Error(failure::Kind::Rendering, "backend diagnostic"));
    EXPECT_EQ(error.outcome, "error");
    EXPECT_EQ(error.stages.size(), 1u);
    EXPECT_EQ(error.reason, "Rendering failed");
    EXPECT_EQ(error.activeStage, 1u);
    auto cancelled = run;
    cancelled.withdraw();
    EXPECT_EQ(cancelled.outcome, "withdrawn");
    EXPECT_EQ(cancelled.stages.size(), 1u);
    run.beginStage();
    EXPECT_EQ(run.activeStage, 2u);
    auto failed = run;
    failed.record(record, 0, true);
    failed.interrupt(failure::Error(failure::Kind::Rendering, "backend diagnostic"));
    EXPECT_EQ(failed.outcome, "failed");
    run.record(record, 80, true);
    run.interrupt(failure::Error(failure::Kind::Rendering, "backend diagnostic"));
    EXPECT_EQ(run.outcome, "passed");
}

TEST_F(CourseTest, SoundNamesCannotSelectFailureReasons) {
    for (auto name : {"changed.wav", "render.wav", "replay.wav", "PipeWire.wav"}) {
        SCOPED_TRACE(name);
        std::ofstream(root / name) << "undecodable";
        auto song = slot("song.bms", std::format("#BPM 120\n#WAV01 {}\n#00118:01\n", name));
        auto plan = course::check(payload(song), bms::Mode::Normal, 0);
        ASSERT_TRUE(plan);
        course::Run run(*plan, "version");
        try {
            audio::prepare(bms::source(root / "song.bms").decode(0, true), root);
            FAIL() << "Expected a decode failure";
        } catch (const std::runtime_error &ex) {
            ASSERT_TRUE(std::string_view(ex.what()).contains(name));
            run.interrupt(ex);
            EXPECT_STREQ(failure::guidance(ex),
                         "Check chart, skin and audio. See log for details.");
        }

        const auto db = root / (std::string(name) + ".sqlite3");
        ASSERT_TRUE(run.save(db));
        nlohmann::json data;
        ASSERT_NO_FATAL_FAILURE(readAttempt(db, data));
        EXPECT_EQ(data.at("outcome"), "error");
        EXPECT_EQ(data.at("error").at("reason"), "Chart or stage preparation failed");
        EXPECT_FALSE(data.dump().contains(name));
        EXPECT_FALSE(data.dump().contains("unsupported audio"));
    }
}

TEST_F(CourseTest, TypedCausesIgnoreDiagnosticText) {
    using failure::Kind;
    auto plan = course::check(payload(slot("song.bms")), bms::Mode::Normal, 0);
    ASSERT_TRUE(plan);
    constexpr auto generic = "Check chart, skin and audio. See log for details.";
    constexpr auto preparation = "Chart or stage preparation failed";
    auto check = [&](const std::exception &error, const char *reason, const char *guidance) {
        course::Run run(*plan, "version");
        run.interrupt(error);
        EXPECT_EQ(run.reason, reason);
        EXPECT_STREQ(failure::guidance(error), guidance);
    };

    check(std::runtime_error("Cannot render play stage"), preparation, generic);
    check(failure::Error(Kind::Rendering, "changed"), "Rendering failed",
          "Check the play skin and its image files.");
    check(failure::Error(Kind::AudioOutput, "replay"), "Audio unavailable",
          "Audio unavailable. F2   Audio   Reconnect.");
    check(failure::Error(Kind::X11, "PipeWire"), preparation,
          "Start with X11 or XWayland enabled.");
    check(failure::Error(Kind::UnsupportedMode, "changed"), preparation, generic);
    try {
        history::identity("changed", plan->songs.front().digest);
        FAIL();
    } catch (const failure::Error &error) {
        check(error, "Chart changed", generic);
    }

    try {
        bms::source(root / "replay.bms");
        FAIL();
    } catch (const failure::Error &error) {
        check(error, "Chart missing", generic);
    }

    try {
        replay::load(root, plan->songs.front().digest, 0);
        FAIL();
    } catch (const failure::Error &error) {
        check(error, preparation, "Replay unavailable, incompatible or out of sync.");
    }
}

TEST_F(CourseTest, UnreadableChartIsNotMissing) {
    auto song = slot("locked.bms");
    const auto path = root / "locked.bms";
    fs::permissions(path, fs::perms::none);
    if (std::ifstream(path)) {
        GTEST_SKIP() << "Process can read files without permission bits";
    }

    auto result = course::check(payload(song), bms::Mode::Normal, 0);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(), "Song 1: unreadable or unsupported chart.");
}

TEST_F(CourseTest, HighlightBeforeConfirmationAndClearOnMovement) {
    const auto skin = root / "preview.luaskin";
    std::ofstream(skin) << R"(
local row={dst={{x=0,y=0,w=10,h=20}}}
local s={type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
    text={{id="title",ref=12}},destination={{id="title",dst=row.dst}}}
for _,op in ipairs{1,2,3,1002,1003,1004,1005,1006,1007,1010,1011,1012,1013,1014,1015,1016,1017} do
    local id="op"..op
    table.insert(s.text,{id=id,ref=1000})
    table.insert(s.destination,{id=id,op={op},dst=row.dst})
end
for ref=150,159 do
    local id="song"..ref
    table.insert(s.text,{id=id,ref=ref})
    table.insert(s.destination,{id=id,timer=11,loop=300,
        dst={{time=0,x=0,y=0,w=10,h=20,a=0},{time=300,a=255}}})
end
return s
)";
    const auto a = slot("a.bms"), b = slot("b.bme", "#TITLE B\n#BPM 120\n#00118:01\n");
    const auto first = payload(
        b + "," + a + "," + b,
        R"("grade_random","grade_mirror","gauge_7k","gauge_lr2","no_speed","no_good","cn")");
    const auto next = payload("[\"" + std::string(32, 'f') + "\",\"-\"]", "\"grade\"");
    const auto table = root / "tables.tsv";
    std::ofstream(table) << "T\tL\tFirst\t" << history::sha256(first) << "\tcourse:" << first
                         << "\nT\tL\tNext\t" << history::sha256(next) << "\tcourse:" << next
                         << "\nT\tL\tAlpha\t" << a.substr(2, 64) << "\t-\nT\tL\tBeta\t"
                         << b.substr(2, 64) << "\t-\n";
    Selection menu(skin, table, {}, {.folderDepth = 2});
    auto text = [&](const std::string &id) {
        auto it = std::ranges::find(menu.items(), id, &Element::id);
        return it == menu.items().end() ? std::string{} : it->text;
    };
    menu.sample({.us = 300000});
    EXPECT_TRUE(menu.confirmedCourse().empty());
    EXPECT_FALSE(menu.visible("op2"));
    EXPECT_FALSE(menu.visible("title"));
    for (int id : {3, 1004, 1012, 1005, 1006, 1016}) {
        EXPECT_TRUE(menu.visible("op" + std::to_string(id)));
    }
    EXPECT_FALSE(menu.visible("op1003"));
    EXPECT_FALSE(menu.visible("op1010"));
    EXPECT_EQ(text("song150"), "Beta");
    EXPECT_EQ(text("song151"), "Alpha");
    EXPECT_EQ(text("song152"), "Beta");
    menu.sample({.us = 400000}, 0, {}, true, 1);
    EXPECT_FALSE(menu.visible("op1004"));
    EXPECT_FALSE(menu.visible("op1012"));
    EXPECT_FALSE(menu.visible("song151"));
    menu.sample({.us = 700000});
    EXPECT_TRUE(menu.visible("op1002"));
    EXPECT_EQ(text("song150"), "(no song) ----");
    menu.sample({.us = 800000}, 0, {}, true, 1);
    EXPECT_TRUE(menu.visible("op2"));
    EXPECT_FALSE(menu.visible("op3"));
    EXPECT_FALSE(menu.visible("op1002"));
    menu.sample({.us = 1100000});
    EXPECT_FALSE(menu.visible("song150"));
}

TEST_F(CourseTest, CancelAndReconfirmSameCourse) {
    course::Entry entry;
    auto data = payload(slot("song.bms"));
    entry.start(data, {});
    entry.clear();
    EXPECT_FALSE(entry.checking());
    entry.start(data, {});
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    std::optional<course::Plan> plan;
    while (!plan && std::chrono::steady_clock::now() < deadline) {
        entry.poll();
        plan = entry.take();
        std::this_thread::yield();
    }
    ASSERT_TRUE(plan);
    EXPECT_TRUE(entry.lines.front().empty());
    EXPECT_FALSE(entry.take());
    EXPECT_FALSE(entry.checking());
}
