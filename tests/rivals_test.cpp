#include "rival_menu.hpp"
#include "rivals.hpp"
#include <cmath>
#include <cstdlib>
#include <format>
#include <fstream>
#include <gtest/gtest.h>
#include <memory>
#include <sqlite3.h>
#include <thread>

namespace {
using namespace rivals;
const bms::ChartRules normal{.rank = 100, .total = 300};
const std::vector<Bot> bots{{"Ahead", 1}, {"Scratch", 1, 3, -2}, {"LN", 1, -2, 3}};

struct Rivals : testing::Test {
    char temp[64] = "/tmp/rivals-XXXXXX";
    std::filesystem::path path;

    void SetUp() override {
        ASSERT_TRUE(mkdtemp(temp));
        path = std::filesystem::path(temp) / "scores";
    }

    void TearDown() override {
        std::filesystem::remove_all(path.parent_path());
    }

    void play(std::string id, int ex, int maximum = 1000, bms::ChartRules rules = normal,
              int gauge = 2, int shift = 0, bool assist = false,
              scoring::Lamp lamp = scoring::Lamp::Normal) {
        auto r = history::finish(id, 0, bms::Mode::Normal, bms::layout(bms::Mode::Normal, 0), false,
                                 {.lamp = lamp}, rules, gauge, shift, assist);
        r.ex = ex;
        r.counts = {ex / 2, ex % 2, maximum / 2 - ex / 2 - ex % 2, 0, 0, 7};
        r.bp = 7;
        history::save(path, r);
    }

    bms::Chart chart;

    void heads(int count, int scratches = 0, int holds = 0) {
        chart.rules = normal;
        chart.notes.clear();
        for (int i = 0; i < count; i++) {
            bms::Note n{.lane = i < scratches ? 7 : 0};
            if (i < holds) {
                n.end.emplace();
            }
            chart.notes.push_back(n);
        }
    }

    Estimate estimate(std::vector<Level> levels = {}, int gauge = 2, int shift = 0) {
        return Generation(path, levels, 70, bots).targets("a", chart, gauge, shift);
    }
};

TEST_F(Rivals, ProvisionalAndSpecialties) {
    heads(1000, 100);
    Level level{{"a", {}}, {"b", {0, 0.1}}};
    Generation gen(path, {level}, 80, bots);
    auto t = gen.targets("a", chart);
    EXPECT_EQ(t.label(), "Provisional target");
    EXPECT_FALSE(std::filesystem::exists(path));
    EXPECT_EQ(t.targets, (std::vector<Target>{{"Ahead", 1620}, {"Scratch", 1680}, {"LN", 1580}}));
    heads(1000, 0, 100);
    level["b"] = {0.1, 0};
    EXPECT_EQ(Generation(path, {level}, 80, bots).targets("a", chart).targets,
              (std::vector<Target>{{"Ahead", 1620}, {"Scratch", 1580}, {"LN", 1680}}));
    heads(1000, 50, 100);
    level["c"] = {0, 0};
    EXPECT_EQ(Generation(path, {level}, 80, bots).targets("a", chart).targets[1].ex, 1610);
    EXPECT_EQ(estimate().targets[1].ex, 1420);
}

TEST_F(Rivals, NormalizationAndPriority) {
    heads(1000);
    Level level{{"a", {}}, {"b", {}}, {"c", {}}};
    Level other{{"a", {}}, {"d", {}}};
    play("b", 800);
    play("c", 1600, 2000, {.rank = 75, .total = 500}, 3);
    EXPECT_EQ(estimate({level}).baseline, 80);
    play("d", 0);
    EXPECT_EQ(estimate({other, level}).baseline, 0);
    for (int i = 0; i < 6; ++i) {
        play("b", 600);
    }
    EXPECT_EQ(estimate({level, other}).baseline, 70);
    play("a", 1000);
    Generation frozen(path, {level}, 0, bots);
    EXPECT_EQ(frozen.targets("a", chart).baseline, 76);
    for (int ex : {100, 200, 300, 400, 500}) {
        play("a", ex);
    }
    EXPECT_EQ(frozen.targets("a", chart).baseline, 76);
    EXPECT_EQ(estimate({level}).baseline, 30);
    EXPECT_EQ(estimate().baseline, 30);
    EXPECT_EQ(history::read(path, "a").ex->ex, 1000);
}

TEST_F(Rivals, RecentDistinctPeers) {
    heads(100);
    Level level{{"a", {}}};
    for (int i = 0; i < 21; i++) {
        auto id = std::to_string(i);
        level[id] = {};
        play(id, i <= 10 ? 0 : 1000);
    }
    play("a", 1000);
    EXPECT_EQ(estimate({level}).baseline, 60);
}

TEST_F(Rivals, Eligibility) {
    heads(100);
    Level level{{"a", {}}, {"b", {}}};
    play("a", 0, 0);
    play("a", 800, 1000, normal, 2, 0, true, scoring::Lamp::Failed);
    play("a", 900, 1000, {.rank = 75, .total = 300});
    play("b", 900, 1000, {.rank = 100, .total = 300, .cn = true});
    for (int g : {3, 4, 5}) {
        play("b", 300, 1000, normal, g, 0, false, scoring::Lamp::Failed);
    }
    EXPECT_TRUE(estimate({level}).provisional);
    play("b", 200, 1000, normal, 3, 1, false, scoring::Lamp::Failed);
    EXPECT_EQ(estimate({level}).baseline, 20);
    play("a", 0, 1000, normal, 2, 0, false, scoring::Lamp::Failed);
    EXPECT_FALSE(estimate().provisional);
    EXPECT_EQ(estimate().baseline, 0);
    play("a", 800, 1000, normal, 3);
    EXPECT_EQ(estimate({}, 3).baseline, 80);
    EXPECT_EQ(estimate().baseline, 0);
}

TEST_F(Rivals, Bounds) {
    heads(50);
    auto scores =
        Generation(path, {}, 57.5,
                   {{"Half", 0}, {"Below", -0.001}, {"Above", 0.001}, {"Low", -100}, {"High", 100}})
            .targets("a", chart);
    EXPECT_EQ(scores.targets,
              (std::vector<Target>{
                  {"Half", 58}, {"Below", 57}, {"Above", 58}, {"Low", 0}, {"High", 100}}));
    EXPECT_THROW(Generation(path, {}, NAN, bots), std::invalid_argument);
    EXPECT_THROW(Generation(path, {}, 0, {{"Bad", INFINITY}}), std::invalid_argument);
    heads(0);
    EXPECT_THROW(estimate(), std::invalid_argument);
    heads(1, 1, 1);
    chart.notes.front().type = bms::Hold::CN;
    chart.rules.cn = true;
    EXPECT_EQ(Generation(path, {}, 100, bots).targets("a", chart).targets.front().ex, 4);
}

TEST_F(Rivals, RefreshFailureAndIncompleteRows) {
    heads(100);
    play("a", 800);
    Generation frozen(path, {}, 70, bots);
    sqlite3 *db = nullptr;
    ASSERT_EQ(sqlite3_open(path.c_str(), &db), SQLITE_OK);
    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> connection(db, sqlite3_close);
    ASSERT_EQ(sqlite3_exec(db, "BEGIN EXCLUSIVE", nullptr, nullptr, nullptr), SQLITE_OK);
    EXPECT_THROW(frozen = Generation(path, {}, 70, bots), std::runtime_error);
    ASSERT_EQ(
        sqlite3_exec(db, "ROLLBACK; UPDATE attempts SET completed=0", nullptr, nullptr, nullptr),
        SQLITE_OK);
    EXPECT_TRUE(estimate().provisional);
    ASSERT_EQ(sqlite3_exec(db, "UPDATE attempts SET completed=1,ex=-1", nullptr, nullptr, nullptr),
              SQLITE_OK);
    EXPECT_THROW(frozen = Generation(path, {}, 70, bots), std::runtime_error);
    EXPECT_EQ(frozen.targets("a", chart).baseline, 80);
    heads(500);
    EXPECT_EQ(frozen.targets("a", chart).targets.front().ex, 810);
}

TEST_F(Rivals, PeerMedianAndHoldFamily) {
    heads(50);
    Level level{{"a", {}}, {"b", {}}};
    play("b", 1000);
    play("b", 200, 1000, normal, 0, 0, false, scoring::Lamp::LightAssistEasy);
    play("b", 500, 1000, {.rank = 80, .total = 200, .hcn = true});
    EXPECT_EQ(estimate({level}).baseline, 60);
    chart.notes.front().end.emplace();
    chart.notes.front().type = bms::Hold::HCN;
    EXPECT_EQ(estimate({level}).baseline, 50);
}

TEST_F(Rivals, LocalChart) {
    auto file = std::getenv("SEPTONE_PLAY_CHART");
    auto digest = std::getenv("SEPTONE_PLAY_DIGEST");
    if (!file || !digest) {
        GTEST_SKIP();
    }
    auto source = bms::source(file);
    auto id = history::identity(source.bytes, digest);
    auto local = source.decode(0, true);
    auto rules = local.rules;
    int count = rules.count(local.notes);
    Level level{{id, Features::from(local)}, {"a", {}}};
    Generation before(path, {level}, 70, bots);
    play(id, count, 2 * count, rules);
    EXPECT_TRUE(before.targets(id, local).provisional);
    Generation after(path, {level}, 70, bots);
    EXPECT_EQ(after.targets(id, local).baseline, 50);
    EXPECT_EQ(after.targets("a", local).baseline, 50);
}
} // namespace

TEST_F(Rivals, FrozenMatch) {
    heads(500);
    play("a", 700);
    Generation generation(path, {}, 60, bots);
    auto match = generation.match("a", chart, 0);
    EXPECT_EQ(match.target, 710);
    EXPECT_EQ(match.report(711), "Ahead 710 EX   Win +1");
    EXPECT_EQ(match.report(710), "Ahead 710 EX   Tie +0");
    EXPECT_EQ(match.report(709), "Ahead 710 EX   Loss -1");
    match.early = true;
    EXPECT_EQ(match.report(711), "Ahead 710 EX   Early exit +1");
    match.early = false;
    auto r = history::finish("a", 0, bms::Mode::Normal, bms::layout(bms::Mode::Normal, 0), false,
                             {}, normal);
    r.counts[2] = 500;
    history::save(path, r);
    history::saveMatch(path, r, match);
    history::save(path, r);
    history::saveMatch(path, r, match);
    EXPECT_EQ(history::read(path, "a").plays, 2);
    EXPECT_EQ(generation.match("a", chart, 0).target, 710);
    Generation reload(path, {}, 70, {{"New", 5}});
    EXPECT_EQ(reload.match("a", chart, 0).target, 400);
    EXPECT_EQ(history::lastMatch(path, "a"), match.report(0));
    match.target++;
    EXPECT_THROW(history::saveMatch(path, r, match), std::runtime_error);
}

TEST_F(Rivals, LockedExits) {
    play("a", 600);
    EXPECT_TRUE(history::lastMatch(path, "a").empty());
    sqlite3 *db{};
    ASSERT_EQ(sqlite3_open(path.c_str(), &db), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(db, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr), SQLITE_OK);
    Menu menu(path, {});
    auto &queue = menu.writes;
    for (int i = 0; i < 4; i++) {
        auto r = history::finish("a", 0, bms::Mode::Normal, bms::layout(bms::Mode::Normal, 0),
                                 false, {}, normal);
        r.ex = i;
        queue.submit(path, r, {"Bot", 2, "params", i < 3});
    }
    EXPECT_TRUE(queue.pending());
    std::string heading;
    history::Lines lines;
    menu.press(9, false);
    EXPECT_FALSE(menu.overlay(heading, lines));
    ASSERT_EQ(menu.notices().items().size(), 1u);
    EXPECT_TRUE(menu.notices().items().front().message.contains("F9"));
    sqlite3_close(db);
    menu.press(9, false);
    EXPECT_FALSE(menu.overlay(heading, lines));
    EXPECT_FALSE(queue.pending());
    EXPECT_EQ(history::lastMatch(path, "a"), "Bot 2 EX   Win +1");
    EXPECT_EQ(history::read(path, "a").plays, 1);
    ASSERT_EQ(sqlite3_open(path.c_str(), &db), SQLITE_OK);
    sqlite3_stmt *s{};
    ASSERT_EQ(sqlite3_prepare_v2(db, "SELECT count(*) FROM matches", -1, &s, nullptr), SQLITE_OK);
    ASSERT_EQ(sqlite3_step(s), SQLITE_ROW);
    EXPECT_EQ(sqlite3_column_int(s, 0), 4);
    sqlite3_finalize(s);
    sqlite3_close(db);
}

TEST_F(Rivals, FirstExitAndConflict) {
    history::Matches queue;
    history::Match match{"Bot", 2, "params", true};
    auto r = history::finish("a", 0, bms::Mode::Normal, bms::layout(bms::Mode::Normal, 0), false,
                             {}, normal);
    queue.submit(path, r, match);
    EXPECT_EQ(history::lastMatch(path, "a"), "Bot 2 EX   Early exit -2");
    EXPECT_EQ(history::read(path, "a").plays, 0);
    play("a", 500);
    match.target++;
    queue.submit(path, r, match);
    EXPECT_TRUE(queue.pending());
    EXPECT_TRUE(queue.conflicted());
    EXPECT_FALSE(queue.retryable());
    EXPECT_EQ(history::lastMatch(path, "a"), "Bot 2 EX   Early exit -2");
    r.id += "b";
    queue.submit(path, r, match);
    EXPECT_EQ(history::lastMatch(path, "a"), "Bot 3 EX   Early exit -3");
    EXPECT_TRUE(queue.pending());
}

TEST_F(Rivals, SelectionRefreshAndRestart) {
    auto root = path.parent_path();
    auto entry = root / "music_select.luaskin";
    std::ofstream(entry) << R"(
local row={dst={{x=0,y=0,w=40,h=10}}}
return {type=5,w=100,h=100,songlist={center=0,clickable={0},liston={row},listoff={row}},
text={{id="title",ref=10}},destination={{id="title",dst=row.dst,op={2}}}}
)";
    auto table = root / "tables.tsv";
    auto add = [&](std::string title, bool member = false) {
        auto p = root / (title + ".bms");
        std::string data = "#TITLE " + title + "\n#BPM 120\n#00119:";
        for (int i = 0; i < 100; i++) {
            data += "01";
        }
        data += "\n";
        std::ofstream(p) << data;
        std::string encoded;
        for (unsigned char c : p.string()) {
            encoded += std::format("{:02x}", c);
        }
        auto id = history::sha256(data);
        std::ofstream(table, std::ios::app) << "Local songs\t1\t" << title << "\t" << id << "\t"
                                            << (member ? "table:" : "") << encoded << "\n";
        return id;
    };
    auto id = add("Main");
    auto peer = add("Peer");
    play(peer, 700);
    Selection skin(entry, table);
    skin.open();
    skin.open();
    auto wait = [&](Menu &menu) {
        for (int i = 0; i < 500; i++) {
            menu.update(skin, {});
            if (skin.rival && !menu.lines[3].starts_with("Loading")) {
                break;
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        EXPECT_TRUE(skin.rival) << menu.lines[2] << menu.lines[3];
        return skin.rival.value_or(history::Match{});
    };
    auto choose = [&](Menu &m) {
        for (int i = 0; i < 500; i++) {
            m.update(skin, {});
            if (skin.rivalsAvailable) {
                break;
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        EXPECT_TRUE(skin.rivalsAvailable);
        m.select(1);
        m.press(7, false);
    };
    {
        Menu local(path, table);
        choose(local);
        EXPECT_EQ(wait(local).target, 132);
        EXPECT_EQ(local.lines[1], "Provisional target");
    }

    add("Main", true);
    add("Peer", true);
    Menu menu(path, table);
    play(peer, 900);
    choose(menu);
    menu.update(skin, {});
    skin.move(1);
    menu.update(skin, {});
    skin.move(-1);
    auto frozen = wait(menu);
    EXPECT_EQ(frozen.target, 142);
    auto chartData = bms::source(root / "Main.bms").decode(0, true);
    EXPECT_TRUE(menu.confirm({}, id, chartData, {}).empty());
    ScoreTarget selected{ScoreTarget::rival};
    EXPECT_TRUE(
        menu.confirm(selected, id, chartData, {.assist = play::Assist::WidenJudgment}).empty());
    auto confirmed = menu.confirm(selected, id, chartData, {});
    ASSERT_EQ(confirmed.size(), 1);
    EXPECT_EQ(confirmed.front().target, frozen.target);
    menu.select(-1);
    menu.select(-1);
    EXPECT_EQ(wait(menu).target, frozen.target);
    EXPECT_EQ(skin.rivalName, "ROTATE");
    auto rotation = menu.confirm(selected, id, chartData, {});
    ASSERT_EQ(rotation.size(), 3);
    EXPECT_TRUE(menu.confirm({}, id, chartData, {}).empty());
    EXPECT_TRUE(
        menu.confirm(selected, id, chartData, {.assist = play::Assist::WidenJudgment}).empty());
    menu.select(1);
    EXPECT_FALSE(menu.enabled());
    menu.select(1);
    menu.press(7, false);
    menu.press(8, false);
    menu.dismiss();
    menu.select(1);
    menu.press(7, false);
    menu.press(8, false);
    menu.press(7, true);
    menu.press(8, false);
    EXPECT_EQ(wait(menu).name, "Spin");
    menu.select(-1);
    menu.press(7, false);
    EXPECT_EQ(wait(menu).name, "Pulse");
    menu.press(9, false);
    // A subsequent edit must not leak into the captured save.
    menu.press(8, false);
    auto changed = wait(menu);
    EXPECT_TRUE(menu.lines[0].contains("(pending)"));
    EXPECT_EQ(changed.name, "Nova");
    EXPECT_EQ(changed.target, 162);
    EXPECT_EQ(confirmed.front().target, 142);
    EXPECT_EQ(confirmed.front().name, "Pulse");
    EXPECT_EQ(rotation.front().target, 142);
    auto r = history::finish(id, 0, bms::Mode::Normal, bms::layout(bms::Mode::Normal, 0), false, {},
                             normal);
    history::saveMatch(path, r, frozen);
    Menu restart(path, table);
    choose(restart);
    EXPECT_EQ(wait(restart).name, "Nova");
    EXPECT_TRUE(restart.lines[3].contains("Pulse 142 EX"));
    restart.select(1);
    EXPECT_EQ(wait(restart).name, "Beat");
    EXPECT_TRUE(restart.lines[0].contains("Fallback 66%"));
    restart.select(-1);
    EXPECT_EQ(wait(restart).name, "Nova");
    std::ofstream(root / "rivals.conf") << "65\nNova 1 0 0\n";
    Menu single(path, table);
    choose(single);
    EXPECT_EQ(wait(single).name, "Nova");
    single.select(1);
    EXPECT_EQ(wait(single).name, "Nova");
    EXPECT_EQ(skin.rivalName, "ROTATE");
    const auto preview = single.lines;
    for (int key : {7, 8}) {
        single.press(key, false);
        single.update(skin, {});
        EXPECT_FALSE(single.editorOpen());
        EXPECT_TRUE(skin.rival);
        EXPECT_EQ(single.lines, preview);
    }
    single.select(1);
    EXPECT_FALSE(single.enabled());
    single.select(-1);
    EXPECT_EQ(wait(single).name, "Nova");
    std::filesystem::remove(table);
    restart.press(9, false);
    EXPECT_EQ(wait(restart).target, 162);
    ASSERT_FALSE(restart.notices().items().empty());
    EXPECT_TRUE(restart.notices().items().front().message.contains("failed"));
    EXPECT_FALSE(restart.lines[3].contains("failed"));
    std::ofstream(root / "rivals.conf") << "invalid";
    testing::internal::CaptureStderr();
    Menu broken(path, table);
    broken.select(1);
    for (int i = 0; i < 500; i++) {
        broken.update(skin, {});
        if (!broken.notices().items().empty() &&
            broken.notices().items().front().message.contains("failed")) {
            break;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    EXPECT_FALSE(skin.rival);
    EXPECT_FALSE(skin.rivalsAvailable);
    ASSERT_FALSE(broken.notices().items().empty());
    EXPECT_TRUE(broken.notices().items().front().message.contains("failed"));
    const auto log = testing::internal::GetCapturedStderr();
    EXPECT_TRUE(log.contains("Rival profile: Missing opponent"));
    EXPECT_TRUE(log.contains("Rival refresh: Cannot read rival tables"));
    EXPECT_FALSE(broken.enabled());
    std::ofstream(table) << "";
    broken.press(9, false);
    choose(broken);
    EXPECT_EQ(wait(broken).name, "Pulse");
    ASSERT_FALSE(broken.notices().items().empty());
    EXPECT_TRUE(broken.notices().items().front().message.contains("Invalid"));
    EXPECT_FALSE(broken.lines[3].contains("Invalid"));
    broken.press(9, false);
    EXPECT_EQ(wait(broken).name, "Pulse");
    std::string content;
    std::ifstream(root / "rivals.conf") >> content;
    EXPECT_EQ(content, "invalid");
    restart.select(-1);
    restart.press(9, false);
    for (int i = 0; i < 500; i++) {
        restart.update(skin, {});
        if (restart.notices().items().empty()) {
            break;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    EXPECT_TRUE(restart.notices().items().empty());
    restart.select(1);
    EXPECT_EQ(wait(restart).name, "Nova");
    EXPECT_TRUE(restart.lines[3].contains("Pulse 142 EX"));
}

TEST_F(Rivals, StableRotation) {
    heads(5);
    EXPECT_TRUE(Generation(path, {}, 50, {}).rotation("a", chart).empty());
    auto one = Generation(path, {}, 50, {{"Only"}}).rotation("a", chart);
    ASSERT_EQ(one.size(), 1);
    EXPECT_EQ(one.front().target, 5);
    Generation generation(path, {}, 50, {{"High", 20}, {"First", 1}, {"Second", -1}});
    auto frozen = generation.rotation("a", chart);
    ASSERT_EQ(frozen.size(), 3);
    EXPECT_EQ(frozen[0].name, "First");
    EXPECT_EQ(frozen[1].name, "Second");
    EXPECT_EQ(frozen[2].name, "High");
    EXPECT_EQ(frozen[0].target, 5);
    EXPECT_EQ(frozen[1].target, 5);
    EXPECT_EQ(frozen[2].target, 7);
    EXPECT_EQ(frozen[0].parameters, generation.match("a", chart, 1).parameters);
}
