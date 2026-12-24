#include "window_launch.hpp"
#include "window_play.hpp"
#include "failure.hpp"
#include "pcm_budget.hpp"
#include "play.hpp"
#include "replay.hpp"
#include <cstdio>

using namespace settings;

bool WindowLaunch::prepareCourse(const std::string &data, Confirmation request) {
    const auto &view = editor.active.view;
    if (data.empty()) {
        grade.clear();
        return false;
    }
    if (pendingCourse) {
        if (pendingCourse->save(history::database().parent_path() / "courses.sqlite3")) {
            pendingCourse.reset();
            grade.lines = {"Course saved."};
        }
    } else if (!request.manualPlay()) {
        grade.clear();
        grade.lines = {"Course replay and autoplay are disabled."};
    } else if (grade.checked(data, view)) {
        return true;
    } else {
        grade.start(data, view);
    }

    return false;
}

bool WindowLaunch::launchCourse(const WindowPlay &playWindow, const std::string &data) {
    const auto &view = editor.active.view;
    grade.clear();
    auto plan = course::check(data, view.mode, view.gauge);
    problem.clear();
    if (!plan) {
        grade.lines = {plan.error()};
        return false;
    }
    auto &run = pendingCourse.emplace(std::move(*plan), playWindow.skin.courseVersion());
    auto options = editor.active;
    options.view = run.plan.apply(options.view);
    music.play(audio::Silence);
    bool quit = false;
    try {
        quit = playWindow.courseStages(run, options);
    } catch (const std::exception &ex) {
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
        pendingCourse.reset();
    }

    return quit && !pendingCourse;
}

bool WindowLaunch::launchSong(const WindowPlay &playWindow, Confirmation request) {
    const auto &view = editor.active.view;
    auto &row = *playWindow.skin.confirmed();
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
        problem = "Rivals unavailable. F9 refresh or choose MAX.";
        lineup = opponents->confirm(playWindow.skin.target, id, source.decode(0, true), view);
    }
    problem.clear();
    music.play(audio::Silence);
    auto destination = playWindow.song(row.path, source, id, slot, lineup,
                                       lineup.empty() ? nullptr : &opponents->writes);
    if (destination == play::Destination::HistoryFull) {
        problem = "8 unsaved scores. Unlock or repair history and retry. "
                  "Exiting loses unsaved scores.";
    }

    return destination == play::Destination::Quit;
}

bool WindowLaunch::launchPlay(const WindowPlay &playWindow, Confirmation request, bool courseReady,
                              const std::string &data) {
    problem = "Chart unavailable or changed. Rescan tables.";
    try {
        if (opponents) {
            opponents->pause();
        }

        return courseReady ? launchCourse(playWindow, data) : launchSong(playWindow, request);
    } catch (const audio::PcmError &ex) {
        problem = ex.what();
    } catch (const play::UnsupportedRules &ex) {
        problem = ex.what();
    } catch (const std::exception &ex) {
        if (problem.empty()) {
            problem = failure::guidance(ex);
        }

        std::fprintf(stderr, "Play: %s\n", ex.what());
    }

    return false;
}
