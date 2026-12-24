#include "rivals.hpp"
#include <cmath>
#include <cstdlib>
#include <gtest/gtest.h>
#include <memory>
#include <sqlite3.h>

namespace {
using namespace rivals;
const bms::ChartRules normal{.rank = 100, .total = 300};
const std::vector<Bot> bots{
    {"Ahead", 1}, {"Scratch", 1, 3, -2}, {"LN", 1, -2, 3}};
struct Rivals : testing::Test {
  char temp[64] = "/tmp/rivals-XXXXXX";
  std::filesystem::path path;
  void SetUp() override {
    ASSERT_TRUE(mkdtemp(temp));
    path = std::filesystem::path(temp) / "scores";
  }
  void TearDown() override { std::filesystem::remove_all(path.parent_path()); }
  void play(std::string id, int ex, int maximum = 1000,
            bms::ChartRules rules = normal, int gauge = 2, int shift = 0,
            bool assist = false, scoring::Lamp lamp = scoring::Lamp::Normal) {
    auto r = history::finish(id, 0, 0, bms::layout(bms::Mode::Normal, 0), false,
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
      if (i < holds)
        n.end.emplace();
      chart.notes.push_back(n);
    }
  }
  Estimate estimate(std::vector<Level> levels = {}, int gauge = 2,
                    int shift = 0) {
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
  EXPECT_EQ(t.targets, (std::vector<Target>{
                           {"Ahead", 1620}, {"Scratch", 1680}, {"LN", 1580}}));
  heads(1000, 0, 100);
  level["b"] = {0.1, 0};
  EXPECT_EQ(
      Generation(path, {level}, 80, bots).targets("a", chart).targets,
      (std::vector<Target>{{"Ahead", 1620}, {"Scratch", 1580}, {"LN", 1680}}));
  heads(1000, 50, 100);
  level["c"] = {0, 0};
  EXPECT_EQ(
      Generation(path, {level}, 80, bots).targets("a", chart).targets[1].ex,
      1610);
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
  for (int i = 0; i < 6; ++i)
    play("b", 600);
  EXPECT_EQ(estimate({level, other}).baseline, 70);
  play("a", 1000);
  Generation frozen(path, {level}, 0, bots);
  EXPECT_EQ(frozen.targets("a", chart).baseline, 76);
  for (int ex : {100, 200, 300, 400, 500})
    play("a", ex);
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
  for (int g : {3, 4, 5})
    play("b", 300, 1000, normal, g, 0, false, scoring::Lamp::Failed);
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
  auto scores = Generation(path, {}, 57.5,
                           {{"Half", 0},
                            {"Below", -0.001},
                            {"Above", 0.001},
                            {"Low", -100},
                            {"High", 100}})
                    .targets("a", chart);
  EXPECT_EQ(scores.targets, (std::vector<Target>{{"Half", 58},
                                                 {"Below", 57},
                                                 {"Above", 58},
                                                 {"Low", 0},
                                                 {"High", 100}}));
  EXPECT_THROW(Generation(path, {}, NAN, bots), std::invalid_argument);
  EXPECT_THROW(Generation(path, {}, 0, {{"Bad", INFINITY}}),
               std::invalid_argument);
  heads(0);
  EXPECT_THROW(estimate(), std::invalid_argument);
  heads(1, 1, 1);
  chart.notes.front().type = bms::Hold::CN;
  chart.rules.cn = true;
  EXPECT_EQ(
      Generation(path, {}, 100, bots).targets("a", chart).targets.front().ex,
      4);
}
TEST_F(Rivals, RefreshFailureAndIncompleteRows) {
  heads(100);
  play("a", 800);
  Generation frozen(path, {}, 70, bots);
  sqlite3 *db = nullptr;
  ASSERT_EQ(sqlite3_open(path.c_str(), &db), SQLITE_OK);
  std::unique_ptr<sqlite3, decltype(&sqlite3_close)> connection(db,
                                                                sqlite3_close);
  ASSERT_EQ(sqlite3_exec(db, "BEGIN EXCLUSIVE", nullptr, nullptr, nullptr),
            SQLITE_OK);
  EXPECT_THROW(frozen = Generation(path, {}, 70, bots), std::runtime_error);
  ASSERT_EQ(sqlite3_exec(db, "ROLLBACK; UPDATE attempts SET completed=0",
                         nullptr, nullptr, nullptr),
            SQLITE_OK);
  EXPECT_TRUE(estimate().provisional);
  ASSERT_EQ(sqlite3_exec(db, "UPDATE attempts SET completed=1,ex=-1", nullptr,
                         nullptr, nullptr),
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
  if (!file || !digest)
    GTEST_SKIP();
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
