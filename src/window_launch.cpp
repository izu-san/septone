#include "selection_window.hpp"
#include "window_play.hpp"
#include "failure.hpp"
#include "pcm_budget.hpp"
#include "play.hpp"
#include "replay.hpp"
#include <cstdio>

using namespace settings;

bool SelectionWindow::prepareCourse(const std::string &data, Confirmation request) {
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

bool SelectionWindow::launchCourse(const WindowPlay &playWindow, const std::string &data) {
    const auto &view = editor.active.view;
    grade.clear();
    auto plan = course::check(data, view.mode, view.gauge);
    problem.clear();
    if (!plan) {
        grade.lines = {plan.error()};
        return false;
    }
    auto &run = pendingCourse.emplace(std::move(*plan), skin->courseVersion());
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

    if (!run.saved) {
        run.save(history::database().parent_path() / "courses.sqlite3");
    }

    if (run.saved) {
        pendingCourse.reset();
    }

    return quit && !pendingCourse;
}

bool SelectionWindow::launchSong(const WindowPlay &playWindow, Confirmation request) {
    const auto &view = editor.active.view;
    auto &row = *skin->confirmed();
    auto source = bms::source(row.path);
    auto id = history::identity(source.bytes, row.digest);
    int slot = request.slot;
    if (request.action == Key7) {
        problem = "Cannot read replay slots.";
        records.poll(skin->highlighted());
        slot = records.selectedReplay(replay::slots(history::database().parent_path(), id));
    }

    std::vector<history::Match> lineup;
    if (opponents && skin->target.rank == ScoreTarget::rival && request.manualPlay()) {
        problem = "Rivals unavailable. F9 refresh or choose MAX.";
        lineup = opponents->confirm(skin->target, id, source.decode(0, true), view);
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

bool SelectionWindow::launchPlay(Confirmation request, bool courseReady, const std::string &data) {
    problem = "Chart unavailable or changed. Rescan tables.";
    try {
        if (opponents) {
            opponents->pause();
        }

        WindowPlay playWindow{.scores = scores,
                              .window = window,
                              .root = root,
                              .editor = editor,
                              .skin = *skin,
                              .returnedAt = returnedAt,
                              .confirmation = request.action,
                              .joystick = request.joystick,
                              .sounds = music.connected(),
                              .configured = configured};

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

Route SelectionWindow::restore() {
    settling = false;
    wheel = {};
    music.selectionMusic(root);
    records.reset();
    if (opponents) {
        opponents->resume();
    }
    skin->resume(editor.active.view, editor.active.visible);

    if (redraw("Restore selection") == Route::Failed) {
        return Route::Failed;
    }
    returnedAt = SDL_GetTicksNS();
    focus.active = SDL_GetKeyboardFocus() == window;
    showPanel();
    return Route::Handled;
}

Route SelectionWindow::open(Confirmation request) {
    problem.clear();
    repeat = {};
    int before = skin->folderDepth();
    skin->open();
    if (skin->folderDepth() > before) {
        music.play(audio::FolderOpen);
    }

    auto data = skin->confirmedCourse();

    const bool ready = prepareCourse(data, request);
    if (root && (ready || skin->confirmed())) {
        if (launchPlay(request, ready, data)) {
            return Route::Quit;
        }
        if (restore() == Route::Failed) {
            return Route::Failed;
        }
    }
    return redraw("Refresh window surface");
}
