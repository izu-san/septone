#include "selection_window.hpp"
#include "score_saves.hpp"
#include "frame.hpp"
#include <algorithm>
#include <cstdio>
#include <memory>
#include <SDL3/SDL.h>

using namespace settings;

namespace {
int fail(const char *operation) {
    std::fprintf(stderr, "%s: %s\n", operation, SDL_GetError());
    return 1;
}

bool present(SDL_Window *window) {
    // SDL owns the surface and may replace it after a size change.
    auto *surface = SDL_GetWindowSurface(window);
    return surface &&
           SDL_FillSurfaceRect(surface, nullptr, SDL_MapSurfaceRGB(surface, 24, 26, 32)) &&
           SDL_UpdateWindowSurface(window);
}

} // namespace

int run_window(Selection *skin, const char *root, const std::filesystem::path &file) {
    play::ScoreSaves scores;
    return run_window(scores, skin, root, file, nullptr, nullptr);
}

int run_window(play::ScoreSaves &scores, Selection *skin, const char *root,
               const std::filesystem::path &file, Manage *manage, const skins::Set *configured) {
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("Septone", 960, 540, 0), SDL_DestroyWindow);
    if (!window) {
        return fail("SDL_CreateWindow");
    }

    std::optional<PreviewRenderer> preview;
    if (skin) {
        preview.emplace(window.get());
    }

    Editor editor(skin ? file : std::filesystem::path{});

    if (skin) {
        editor.screen.start(window.get(), editor.active.display);
    }

    SelectionWindow selection{scores, window.get(), skin,    root,
                              manage, configured,   preview, editor};
    return selection.run();
}

void SelectionWindow::move(int step) {
    grade.clear();
    music.play(audio::Scratch);
    skin->move(step);
}

void SelectionWindow::showPanel() {
    auto &v = editor.active.view;
    records.poll(skin->highlighted());
    records.updateBars(*skin);
    if (opponents) {
        opponents->update(*skin, v);
    }
    skin->record = records.current;
    skin->totals = records.totals;
    skin->panel(panel(), v, editor.active.visible);
}

void SelectionWindow::option(int id, int step) {
    grade.clear();
    if (std::abs(id) == 77 || std::abs(id) == 79) {
        if (std::abs(id) == 77) {
            skin->target.turn(id > 0 ? 1 : -1, !skin->rivalName.empty());
        } else if (opponents) {
            opponents->select(id > 0 ? 1 : -1);
        }
        music.play(audio::Change);
        showPanel();
        return;
    }

    auto v = editor.active.view;
    bool visible = editor.active.visible;
    optionEvent(v, visible, id, step);
    if (v != editor.active.view || visible != editor.active.visible) {
        music.play(audio::Change);
    }
    editor.remember(v, visible);
    showPanel();
}

bool SelectionWindow::refresh() {
    music.volume();
    if (!skin) {
        return present(window);
    }

    bool inactive = music.monitor();
    bool showRivals = false;
    history::Lines lines{};
    std::string heading;
    grade.poll();
    if (editor.open()) {
        grade.clear();
        bool shown = preview->settingsScreen(editor);
        if (shown && editor.deadline && !editor.trialShownNs) {
            // Some backends timestamp pending key events when they are pumped.
            SDL_PumpEvents();
            editor.trialShownNs = SDL_GetTicksNS();
        }

        return shown;
    }

    if (panel()) {
        return preview->present(*skin);
    }

    if (pendingCourse && !pendingCourse->saved) {
        heading = "Course not saved";
        lines = {"Confirm a course to retry saving.", "Exiting discards this attempt."};
    } else if (!grade.lines.front().empty()) {
        heading = "Grade course";
        lines = grade.lines;
    } else if (!problem.empty()) {
        heading = "Unable to play";
        lines = {problem};
    } else if (opponents) {
        showRivals = opponents->overlay(heading, lines);
    }

    return SDL_SetWindowTitle(window, ("Septone - " + skin->title()).c_str()) &&
           preview->present(*skin, lines, heading,
                            inactive ? "Audio inactive. F2   Audio   Reconnect" : editor.footer(),
                            showRivals);
}

Route SelectionWindow::redraw(const char *operation) {
    if (refresh()) {
        return Route::Handled;
    }
    fail(operation);
    return Route::Failed;
}

bool SelectionWindow::animate(Uint64 now) {
    int delta = repeat.poll(now, panel() == 3);
    if (delta && panel() == 3) {
        option(delta < 0 ? -59 : 59, std::abs(delta));
    } else {
        if (delta) {
            move(delta);
        }
        showPanel();
    }

    return refresh();
}

Route SelectionWindow::wait(SDL_Event &event, Uint64 &lastDraw, Uint64 &lastSkin) {
    if (skin && !editor.open()) {
        auto interval = std::max<Uint64>(16, std::chrono::ceil<std::chrono::milliseconds>(
                                                 play::frameInterval(editor.screen.live.cap))
                                                 .count());
        if (SDL_GetTicks() - lastSkin >= interval) {
            lastSkin = SDL_GetTicks();
            if (!animate(lastSkin)) {
                fail("Animate selection");
                return Route::Failed;
            }
        }

        auto elapsed = SDL_GetTicks() - lastSkin;
        if (!SDL_WaitEventTimeout(&event, elapsed >= interval ? 0 : int(interval - elapsed))) {
            return Route::Handled;
        }
    } else if (editor.open() && (editor.audioPage || editor.deadline)) {
        if (SDL_GetTicks() - lastDraw >= 250) {
            if (!refresh()) {
                fail("Refresh audio");
                return Route::Failed;
            }

            lastDraw = SDL_GetTicks();
        }

        if (!SDL_WaitEventTimeout(&event, 250)) {
            return Route::Handled;
        }
    } else if (monitorDirty) {
        if (!SDL_WaitEventTimeout(&event, 33)) {
            return Route::Handled;
        }
    } else if (!SDL_WaitEvent(&event)) {
        fail("SDL_WaitEvent");
        return Route::Failed;
    }

    return Route::Pass;
}

int SelectionWindow::run() {
    music.selectionMusic(root);
    if (skin && root) {
        try {
            opponents.emplace(history::database(), skin->tableFile);
        } catch (const std::exception &e) {
            std::fprintf(stderr, "Rivals unavailable: %s\n", e.what());
        }
    }
    if (skin) {
        showPanel();
    }

    if (!refresh()) {
        return fail("Present initial window surface");
    }

    return loop();
}

int SelectionWindow::loop() {
    SDL_Event event;
    focus = {SDL_GetWindowID(window), SDL_GetKeyboardFocus() == window};
    Uint64 lastDraw = 0, lastSkin = SDL_GetTicks();
    for (;;) {
        if (editor.expire(SDL_GetTicks()) && !refresh()) {
            return fail("Restore display");
        }

        if (monitorDirty && SDL_GetTicks() - lastDraw >= 33) {
            if (editor.open() && !refresh()) {
                return fail("Refresh monitor");
            }

            monitorDirty = false;
            lastDraw = SDL_GetTicks();
        }

        const auto ready = wait(event, lastDraw, lastSkin);
        if (ready == Route::Handled) {
            continue;
        }
        if (ready == Route::Failed) {
            return 1;
        }

        const auto result = route(event);
        if (result == Route::Quit) {
            return 0;
        }
        if (result == Route::Failed) {
            return 1;
        }
    }
}
