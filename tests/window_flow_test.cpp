#include "window_launch.hpp"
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
        EXPECT_FALSE(menu.prepareCourse("course", request));
        EXPECT_EQ(menu.grade.lines.front(), "Course replay and autoplay are disabled.");
    }
    EXPECT_FALSE(menu.prepareCourse("", {}));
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
    EXPECT_FALSE(menu.prepareCourse("next", {settings::Key7}));
    EXPECT_TRUE(menu.pendingCourse);
    std::filesystem::remove(db);
    EXPECT_FALSE(menu.prepareCourse("next", {settings::Key7}));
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
