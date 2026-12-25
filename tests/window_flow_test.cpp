#include "failure.hpp"
#include "window_launch.hpp"
#include <fstream>
#include <format>
#include <thread>
#include <cstdlib>
#include <type_traits>
#include <gtest/gtest.h>

namespace {
static_assert(!std::is_move_constructible_v<WindowAudio>);

TEST(WindowFlow, AudioHealthAndDiscoveryPrecedence) {
    settings::Editor editor({});
    WindowAudio music(editor);
    EXPECT_TRUE(music.monitor());
    EXPECT_EQ(music.connected(), nullptr);
    EXPECT_EQ(editor.audioClock, "Rate and quantum unavailable");
    EXPECT_EQ(editor.audioDelay, "Delay unavailable");

    using enum audio::Health;
    audio::OutputSnapshot info{
        .rate = 48000, .graph = 48000, .quantum = 256, .stampMs = 100, .delayUs = 2500};
    EXPECT_FALSE(reportAudio(editor, info, info.state(false, 0, 100), false));
    EXPECT_EQ(editor.audioStatus, "Playing");
    EXPECT_EQ(editor.audioClock, "PCM 48000 Hz   Graph 48000 Hz / 256 frames");
    EXPECT_EQ(editor.audioDelay, "Estimated delay   2.50 ms");
    info.graph = 44100;
    EXPECT_FALSE(reportAudio(editor, info, Live, false));
    EXPECT_EQ(editor.audioStatus, "Graph differs from request");
    info.quantum = 0;
    EXPECT_FALSE(reportAudio(editor, info, Live, false));
    EXPECT_EQ(editor.audioStatus, "Negotiating");
    EXPECT_FALSE(reportAudio(editor, info, Live, true));
    EXPECT_EQ(editor.audioStatus, "Scan failed. Retry.");
    EXPECT_FALSE(reportAudio(editor, info, Starting, false));
    EXPECT_EQ(editor.audioStatus, "Connecting");
    EXPECT_FALSE(reportAudio(editor, info, Waiting, false));
    EXPECT_EQ(editor.audioStatus, "Waiting for audio");
    EXPECT_TRUE(reportAudio(editor, info, Stalled, false));
    EXPECT_EQ(editor.audioStatus, "Output stalled. Retry.");
    EXPECT_TRUE(reportAudio(editor, info, Failed, true));
    EXPECT_EQ(editor.audioStatus, "Disconnected. Retry.");
}

TEST(WindowFlow, ReplayAndAutoplayExcludeRivalsAndCourses) {
    using namespace settings;
    Editor editor({});
    WindowAudio music(editor);
    WindowLaunch menu{editor, music};
    EXPECT_TRUE(Confirmation{}.manualPlay());
    for (auto request : {Confirmation{Key5}, Confirmation{Key7, -1, true}, Confirmation{-1, 0}}) {
        EXPECT_FALSE(request.manualPlay());
        menu.prepareCourse("course", request, "version");
        EXPECT_EQ(menu.grade.lines.front(), "Course replay and autoplay are disabled.");
    }
    menu.prepareCourse("", {}, "version");
    EXPECT_TRUE(menu.grade.lines.front().empty());
}

TEST(WindowFlow, PendingCourseTakesPriorityEvenOnReplayConfirmation) {
    char temp[] = "/tmp/recovery-XXXXXX";
    ASSERT_TRUE(mkdtemp(temp));
    const auto home = std::getenv("XDG_DATA_HOME");
    const std::string previous = home ? home : "";
    ASSERT_EQ(setenv("XDG_DATA_HOME", temp, 1), 0);
    settings::Editor editor({});
    WindowAudio music(editor);
    WindowLaunch menu{editor, music};
    menu.pendingCourse.emplace(course::Plan{.gauge = 6}, "version");
    menu.pendingCourse->withdraw();
    const auto db = history::database().parent_path() / "courses.sqlite3";
    std::filesystem::create_directories(db);
    EXPECT_FALSE(menu.settleCourse(true));
    EXPECT_TRUE(menu.pendingCourse);
    menu.prepareCourse("next", {settings::Key7}, "version");
    EXPECT_TRUE(menu.pendingCourse);
    std::filesystem::remove(db);
    menu.prepareCourse("next", {settings::Key7}, "version");
    EXPECT_FALSE(menu.pendingCourse);
    EXPECT_EQ(menu.grade.lines.front(), "Course saved.");

    for (bool quit : {false, true}) {
        menu.pendingCourse.emplace(course::Plan{.gauge = 6}, "version");
        menu.pendingCourse->withdraw();
        EXPECT_EQ(menu.settleCourse(quit), quit);
        EXPECT_FALSE(menu.pendingCourse);
    }

    if (home) {
        setenv("XDG_DATA_HOME", previous.c_str(), 1);
    } else {
        unsetenv("XDG_DATA_HOME");
    }
    std::filesystem::remove_all(temp);
}
} // namespace

TEST(WindowFlow, CourseLaunchConsumesOnlyCurrentSuccessfulCheck) {
    settings::Editor editor({});
    WindowAudio music(editor);
    WindowLaunch menu{editor, music};
    char temp[] = "/tmp/course-launch-XXXXXX";
    ASSERT_TRUE(mkdtemp(temp));
    const auto path = std::filesystem::path(temp) / "song.bms";
    const std::string bytes = "#TITLE A\n#BPM 120\n#00118:01\n";
    std::string hex;
    for (unsigned char ch : path.string()) {
        hex += std::format("{:02x}", ch);
    }
    auto data = "{\"songs\":[[\"" + history::sha256(bytes) + "\",\"" + hex +
                "\"]],\"constraint\":[\"grade_random\"]}";
    auto wait = [&]() {
        std::optional<course::Plan> result;
        auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (menu.grade.checking() && std::chrono::steady_clock::now() < limit) {
            result = menu.takeCourse("A", true);
            std::this_thread::yield();
        }
        return result;
    };
    menu.prepareCourse(data, {}, "A");
    EXPECT_FALSE(wait());
    EXPECT_EQ(menu.grade.lines.front(), "Song 1: missing. Rescan tables.");
    std::ofstream(path) << bytes;
    menu.prepareCourse(data, {}, "A");
    EXPECT_FALSE(menu.takeCourse("A", false));
    EXPECT_FALSE(menu.grade.checking());
    menu.prepareCourse(data, {}, "A");
    EXPECT_FALSE(menu.takeCourse("B", true));
    EXPECT_FALSE(menu.grade.checking());
    menu.prepareCourse(data, {}, "A");
    editor.active.view.gauge = 4;
    EXPECT_FALSE(menu.takeCourse("A", true));
    EXPECT_FALSE(menu.grade.checking());
    menu.prepareCourse(data, {}, "B");
    editor.active.view.gauge = 3;
    menu.prepareCourse(data, {.joystick = true}, "A");
    menu.prepareCourse(data, {}, "A");
    auto plan = wait();
    ASSERT_TRUE(plan);
    EXPECT_TRUE(menu.intent->joystick);
    EXPECT_EQ(plan->gauge, 7);
    EXPECT_TRUE(menu.grade.lines.front().empty());
    EXPECT_FALSE(menu.takeCourse("A", true));
    std::filesystem::remove_all(temp);
}

TEST(WindowFlow, AudioRecoveryClearsOnlyTheMatchingLaunchError) {
    settings::Editor editor({});
    WindowAudio music(editor);
    WindowLaunch menu{editor, music};
    menu.problem = failure::audioRecovery;
    EXPECT_TRUE(menu.monitorAudio());
    EXPECT_TRUE(menu.problem.empty());
    menu.problem = "Chart unavailable";
    EXPECT_TRUE(menu.monitorAudio());
    EXPECT_EQ(menu.problem, "Chart unavailable");
}
