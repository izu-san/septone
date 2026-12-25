#include "diagnostics.hpp"
#include "window_launch.hpp"
#include "window_play.hpp"
#include "failure.hpp"
#include "pcm_budget.hpp"
#include "play.hpp"
#include "replay.hpp"
#include <cstdio>

using namespace settings;

bool WindowLaunch::monitorAudio() {
    const bool inactive = music.monitor();
    // Once disconnected, the monitor owns the warning through reconnection.
    if (inactive && problem == failure::audioRecovery) {
        problem.clear();
    }
    return inactive;
}

void WindowLaunch::prepareCourse(const std::string &data, Confirmation request,
                                 const std::string &version) {
    const auto &view = editor.active.view;
    if (data.empty()) {
        grade.clear();
        return;
    }
    if (pendingCourse) {
        if (pendingCourse->save(history::database().parent_path() / "courses.sqlite3")) {
            pendingCourse.reset();
            grade.lines = {"Course saved."};
        }
    } else if (!request.manualPlay()) {
        grade.clear();
        grade.lines = {"Course replay and autoplay are disabled."};
    } else if (!grade.checking() || !intent || intent->version != version ||
               intent->options != editor.active) {
        grade.clear();
        intent.emplace(version, editor.active, request.joystick);
        grade.start(data, view);
    }
}

std::optional<course::Plan> WindowLaunch::takeCourse(const std::string &version, bool available) {
    if (!grade.checking()) {
        return {};
    }
    if (!available || pendingCourse || !intent || intent->version != version ||
        intent->options != editor.active) {
        grade.clear();
        return {};
    }
    grade.poll();
    return grade.take();
}

bool WindowLaunch::launchCourse(const WindowPlay &playWindow, course::Plan plan) {
    problem.clear();
    auto &run = pendingCourse.emplace(std::move(plan), intent->version);
    auto options = intent->options;
    options.view = run.plan.apply(options.view);
    music.play(audio::Silence);
    bool quit = false;
    try {
        quit = playWindow.courseStages(run, options);
    } catch (const std::exception &ex) {
        diagnostics::record("error course stage_failed_kind", int(failure::classify(ex)));
        run.interrupt(ex);
        std::fprintf(stderr, "Course: %s\n", ex.what());
        problem = "Course interrupted. Check chart, skin and audio.";
    }

    return settleCourse(quit);
}

bool WindowLaunch::settleCourse(bool quit) {
    if (!pendingCourse) {
        return quit;
    }

    auto &run = *pendingCourse;
    if (!run.saved) {
        run.save(history::database().parent_path() / "courses.sqlite3");
    }

    if (run.saved) {
        diagnostics::record("info course saved");
        pendingCourse.reset();
    }

    return quit && !pendingCourse;
}

bool WindowLaunch::launchSong(const WindowPlay &playWindow, Confirmation request) {
    const auto &view = editor.active.view;
    auto &row = *playWindow.skin.confirmed();
    diagnostics::beginAttempt();
    diagnostics::record("info assets read_chart");
    auto source = bms::source(row.path);
    auto id = history::identity(source.bytes, row.digest);
    int slot = request.slot;
    if (request.action == Key7) {
        problem = "Cannot read replay slots.";
        records.poll(playWindow.skin.highlighted());
        slot = records.selectedReplay(replay::slots(history::database().parent_path(), id));
    }

    std::vector<history::Match> lineup;
    if (opponents && playWindow.skin.target.rank == ScoreTarget::rival && request.manualPlay()) {
        problem = opponents->writes.conflicted() ? "Rivals unavailable. Choose MAX."
                                                 : "Rivals unavailable. F9 refresh or choose MAX.";
        lineup = opponents->confirm(playWindow.skin.target, id, source.decode(0, true), view);
    }
    problem.clear();
    music.play(audio::Silence);
    auto destination = playWindow.song(row.path, source, id, slot, lineup,
                                       lineup.empty() ? nullptr : &opponents->writes);
    return destination == play::Destination::Quit;
}

bool WindowLaunch::launchPlay(const WindowPlay &playWindow, Confirmation request,
                              std::optional<course::Plan> plan) {
    problem = "Chart unavailable or changed. Rescan tables.";
    try {
        if (opponents) {
            opponents->pause();
        }

        return plan ? launchCourse(playWindow, std::move(*plan)) : launchSong(playWindow, request);
    } catch (const audio::PcmError &ex) {
        diagnostics::record("error audio pcm_budget_exceeded");
        problem = ex.what();
        std::fprintf(stderr, "Play: %s\n", ex.what());
    } catch (const play::UnsupportedRules &ex) {
        diagnostics::record("error play unsupported_rules");
        problem = ex.what();
        std::fprintf(stderr, "Play: %s\n", ex.what());
    } catch (const std::exception &ex) {
        diagnostics::record("error play failed_kind", int(failure::classify(ex)));
        if (problem == "Chart unavailable or changed. Rescan tables.") {
            diagnostics::record("error assets chart_unreadable_or_changed_rescan");
        }
        if (problem.empty()) {
            problem = failure::guidance(ex);
        }

        std::fprintf(stderr, "Play: %s\n", ex.what());
    }

    return false;
}
