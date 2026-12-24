#include "course.hpp"
#include <format>
#include <fstream>
#include <gtest/gtest.h>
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
    if (!root.empty())
      fs::remove_all(root);
  }
  std::string slot(std::string name,
                   std::string bytes = "#BPM 120\n#00118:01\n") {
    auto path = root / name;
    std::ofstream(path) << bytes;
    std::string hex;
    for (unsigned char ch : path.string())
      hex += std::format("{:02x}", ch);
    return "[\"" + history::sha256(bytes) + "\",\"" + hex + "\"]";
  }
  std::string
  payload(std::string list,
          std::string rules = "\"grade_mirror\",\"gauge_lr2\",\"ln\"") {
    return "{\"version\":1,\"constraint\":[" + rules + "],\"songs\":[" + list +
           "]}";
  }
};
TEST_F(CourseTest, OrderedAndIsolated) {
  auto a = slot("a.bms"), b = slot("b.bme");
  auto data = payload(a + "," + b + "," + a);
  auto skin = root / "preview.luaskin";
  std::ofstream(skin) << R"(
local row={dst={{x=0,y=0,w=10,h=20}}}
return {type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},text={{id="title",ref=12}},destination={{id="title",dst=row.dst}}}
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
  auto plan = course::check(menu.confirmedCourse(), 1, 3);
  ASSERT_TRUE(plan) << plan.error();
  ASSERT_EQ(plan->songs.size(), 3);
  EXPECT_EQ(plan->songs[0].path, root / "a.bms");
  EXPECT_EQ(plan->songs[1].path, root / "b.bme");
  EXPECT_EQ(plan->songs[2], plan->songs[0]);
  EXPECT_EQ(plan->mode, 1);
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
  EXPECT_EQ(course::check(payload(a + "," + a + "," + missing), 0, 2).error(),
            "Song 3: missing. Rescan tables.");
  EXPECT_EQ(course::check(payload(a + "," + b), 0, 2).error(),
            "Song 2: requires seven-key SP.");
  std::ofstream(root / "a.bms") << "changed";
  EXPECT_EQ(course::check(payload(a + "," + missing), 0, 2).error(),
            "Song 1: changed. Rescan tables.");
  fs::remove(root / "a.bms");
  EXPECT_EQ(course::check(payload(a), 0, 2).error(),
            "Song 1: missing. Rescan tables.");
  EXPECT_FALSE(course::check(payload(""), 0, 0));
  EXPECT_FALSE(course::check(payload(a, "\"other\""), 0, 0));
}
TEST_F(CourseTest, RejectsReplacedLinkAndUnsupportedModes) {
  auto original = slot("original.bms");
  auto link = slot("link.bms");
  fs::remove(root / "link.bms");
  fs::create_symlink(root / "original.bms", root / "link.bms");
  EXPECT_FALSE(course::check(payload(link), 0, 0));
  auto dp = slot("dp.bms", "#BPM 120\n#00118:01\n#00121:01\n");
  auto pms = slot("chart.pms");
  auto bmson = slot("chart.bmson",
                    R"({"version":"1.0.0","info":{"mode_hint":"beat-14k"}})");
  for (const auto &bad : {dp, pms, bmson}) {
    auto check = course::check(payload(original + "," + bad), 0, 0);
    ASSERT_FALSE(check);
    EXPECT_EQ(check.error(), "Song 2: requires seven-key SP.");
  }
  std::stop_source stop;
  stop.request_stop();
  EXPECT_FALSE(course::check(payload(original), 0, 0, stop.get_token()));
}
TEST_F(CourseTest, ReferenceConstraints) {
  auto a = slot("a.bms");
  for (int mode = 0; mode <= 9; mode++) {
    EXPECT_EQ(
        course::check(payload(a, "\"grade\",\"grade_random\""), mode, 0)->mode,
        0);
    EXPECT_EQ(course::check(payload(a), mode, 0)->mode, mode == 1 ? 1 : 0);
    EXPECT_EQ(course::check(payload(a, "\"grade_random\""), mode, 0)->mode,
              mode <= 5 ? mode : 0);
  }
  for (auto profile :
       {"gauge_lr2", "gauge_5k", "gauge_7k", "gauge_9k", "gauge_24k"})
    for (int g = 0; g < 6; g++) {
      auto plan = course::check(
          payload(a, std::format("\"{}\",\"no_speed\",\"no_good\",\"cn\"",
                                 profile)),
          2, g);
      ASSERT_TRUE(plan);
      EXPECT_EQ(plan->gauge, g < 3 ? 6 : g == 3 ? 7 : 8);
      EXPECT_EQ(plan->rules[3], profile);
      EXPECT_EQ(plan->rules[2], "no_good");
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
  while (entry.lines.front() == "Checking all songs..." &&
         std::chrono::steady_clock::now() < deadline) {
    entry.poll();
    std::this_thread::yield();
  }
  EXPECT_EQ(entry.lines.front(), "Song 1: requires seven-key SP.");
  entry.start(good, {});
  entry.clear();
  entry.poll();
  EXPECT_TRUE(entry.lines.front().empty());
}
