#include "rival_menu.hpp"
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <future>
#include <gtest/gtest.h>
#include <sys/inotify.h>
#include <thread>
#include <unistd.h>

namespace {
using namespace std::chrono_literals;

TEST(RivalScan, PauseBetweenRowsAndStopWhilePaused) {
    for (bool shutdown : {false, true}) {
        rivals::ScanGate gate;
        std::promise<void> entered, finish;
        auto worker = std::async(std::launch::async, [&] {
            if (!gate.admit()) {
                return false;
            }

            entered.set_value();
            finish.get_future().wait();
            return gate.admit();
        });
        entered.get_future().wait();
        gate.pause();
        finish.set_value();
        EXPECT_EQ(worker.wait_for(20ms), std::future_status::timeout);
        if (shutdown) {
            gate.stop();
        } else {
            gate.resume();
        }
        EXPECT_EQ(worker.get(), !shutdown);
    }
}

TEST(RivalScan, LogsSynchronousHistoryFailure) {
    char temp[] = "/tmp/scan-XXXXXX";
    ASSERT_TRUE(mkdtemp(temp));
    const std::filesystem::path root(temp);
    std::ofstream(root / "scores") << "invalid database";
    testing::internal::CaptureStderr();
    rivals::Menu menu(root / "scores", root / "tables.tsv");
    const auto log = testing::internal::GetCapturedStderr();
    EXPECT_TRUE(log.starts_with("Rival refresh: "));
    EXPECT_GT(log.size(), std::string_view("Rival refresh: \n").size());
    std::filesystem::remove_all(root);
}

TEST(RivalScan, OpensOnlyTaggedCharts) {
    namespace fs = std::filesystem;
    char temp[] = "/tmp/scan-XXXXXX";
    ASSERT_TRUE(mkdtemp(temp));
    const fs::path root(temp);
    const auto table = root / "tables.tsv";
    const auto entry = root / "music_select.luaskin";
    std::ofstream(entry) << R"(
local row={dst={{x=0,y=0,w=40,h=10}}}
return {type=5,w=100,h=100,songlist={center=0,clickable={0},liston={row},listoff={row}},
text={{id="title",ref=10}},destination={{id="title",dst=row.dst,op={2}}}}
)";
    auto add = [&](std::string name, std::string prefix) {
        auto path = root / name;
        std::string data = "#TITLE " + name + "\n#BPM 120\n#00119:01\n";
        std::ofstream(path) << data;
        std::ofstream out(table, std::ios::app);
        out << "Local songs\t1\t" << name << "\t" << history::sha256(data) << "\t" << prefix;
        for (unsigned char c : path.string()) {
            out << std::format("{:02x}", c);
        }
        out << "\n";
        return path;
    };
    auto local = add("local.bms", "");
    auto peer = add("peer.bms", "table:");
    Selection skin(entry, table);
    skin.open();
    skin.open();
    skin.move(1);
    skin.open();
    ASSERT_TRUE(skin.confirmed());
    EXPECT_EQ(skin.confirmed()->path, peer);

    const int fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    ASSERT_GE(fd, 0);
    ASSERT_GE(inotify_add_watch(fd, local.c_str(), IN_OPEN), 0);
    const int expected = inotify_add_watch(fd, peer.c_str(), IN_OPEN);
    ASSERT_GE(expected, 0);
    {
        rivals::Menu menu(root / "scores", table);
        for (int i = 0; i < 500 && !skin.rivalsAvailable; ++i) {
            menu.update(skin, {});
            std::this_thread::sleep_for(2ms);
        }
        EXPECT_TRUE(skin.rivalsAvailable);
    }
    inotify_event event{};
    EXPECT_EQ(read(fd, &event, sizeof(event)), sizeof(event));
    EXPECT_EQ(event.wd, expected);
    EXPECT_EQ(read(fd, &event, sizeof(event)), -1);
    close(fd);
    fs::remove_all(root);
}
} // namespace
