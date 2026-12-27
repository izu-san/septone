#include "diagnostics.hpp"
#include "selection_window.hpp"
#include "obs.hpp"
#include "failure.hpp"
#include "window_play.hpp"
#include "score_saves.hpp"
#include "frame.hpp"
#include <algorithm>
#include <cstdio>
#include <format>
#include <memory>
#include <SDL3/SDL.h>

using namespace settings;

namespace {
int fail(const char *operation) {
    diagnostics::record("error video window_operation_unknown");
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

    obs::Server overlay(editor.active.overlay, editor.active.port);
    editor.server = &overlay;
    editor.serverPort = editor.active.port;
    editor.serverEnabled = editor.active.overlay;
    if (skin) {
        editor.screen.start(window.get(), editor.active.display);
    }

    SelectionWindow selection{scores, window.get(), skin,    root,
                              manage, configured,   preview, editor};
    return selection.run();
}

void SelectionWindow::move(int step) {
    launches.problem.clear();
    launches.grade.clear();
    music.play(audio::Scratch);
    skin->move(step);
}

void SelectionWindow::showPanel() {
    skin->levels = {editor.active.volume, editor.active.keysound, editor.active.music};
    auto &v = editor.active.view;
    launches.records.poll(skin->highlighted());
    launches.records.updateBars(*skin);
    if (launches.opponents) {
        launches.opponents->update(*skin, v);
    }
    skin->record = launches.records.current;
    skin->totals = launches.records.totals;
    skin->panel(controls.panel(), v, editor.active.visible);
}

void SelectionWindow::option(int id, int step) {
    launches.grade.clear();
    if (std::abs(id) == 77 || std::abs(id) == 79) {
        if (std::abs(id) == 77) {
            skin->target.turn(id > 0 ? 1 : -1, !skin->rivalName.empty());
        } else if (launches.opponents) {
            launches.opponents->select(id > 0 ? 1 : -1);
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

    skin->levels = {editor.active.volume, editor.active.keysound, editor.active.music};
    const auto &row = skin->highlighted();
    if (editor.server && editor.server->running()) {
        const auto &details = skin->record.details;
        editor.server->menu(editor.open(), row && !skin->folder() ? row->digest : "",
                            details ? &*details : nullptr, int(editor.active.view.mode));
    }
    if (row && !editor.open() && !skin->folder()) {
        music.highlight(row->path, row->digest);
    } else {
        music.highlight();
    }
    const bool inactive = launches.monitorAudio();

    preview->synchronize(editor.screen.live.sync);
    if (editor.open()) {
        deadline = 0;
        pacer = {};
        launches.grade.clear();
        bool shown = preview->settingsScreen(editor);
        if (shown && editor.deadline && !editor.trialShownNs) {
            // Some backends timestamp pending key events when they are pumped.
            SDL_PumpEvents();
            editor.trialShownNs = SDL_GetTicksNS();
        }

        return shown;
    }

    return schedule(inactive);
}

bool SelectionWindow::schedule(bool inactive) {
    using std::chrono::nanoseconds;
    auto start = SDL_GetTicksNS();
    if (start < deadline) {
        return true;
    }

    if (SDL_GetWindowFlags(window) &
        (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED)) {
        deadline = start + 100 * SDL_NS_PER_MS;
        return true;
    }

    const auto *mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
    const auto &live = editor.screen.live;
    if (!drawSelection(inactive)) {
        return false;
    }

    deadline = pacer
                   .wake(nanoseconds(start), nanoseconds(SDL_GetTicksNS()),
                         play::displayRate(mode ? mode->refresh_rate : 0), preview->accelerated(),
                         live.sync, live.cap, false)
                   .count();
    return true;
}

bool SelectionWindow::drawSelection(bool inactive) {
    if (controls.panel()) {
        return preview->present(*skin);
    }

    history::Lines lines{};
    std::string heading;
    if (launches.opponents) {
        launches.opponents->overlay(heading, lines);
    }

    auto title = "Septone - " + skin->title();
    return (title == SDL_GetWindowTitle(window) || SDL_SetWindowTitle(window, title.c_str())) &&
           preview->present(*skin, lines, heading, notices(inactive));
}

prism::Notices SelectionWindow::notices(bool inactive) const {
    using enum prism::Severity;
    auto result = launches.opponents ? launches.opponents->notices() : prism::Notices{};
    if (scores.pendingCount()) {
        result.add(Error, std::format("Unsaved scores ({}). Quit risks loss. Fix history. {}",
                                      scores.pendingCount(),
                                      scores.full() ? "Retry play." : "Auto-retry on Result."));
    }
    if (launches.pendingCourse && !launches.pendingCourse->saved) {
        result.add(Error, "Unsaved course lost on quit. Confirm a course to retry.");
    }
    if (!launches.problem.empty()) {
        result.add(Error, "Cannot play. " + launches.problem);
    }
    if (inactive) {
        result.add(Error, failure::audioRecovery);
    }
    if (launches.grade.checking()) {
        result.add(Info, "Checking all songs. Back to cancel.");
    } else {
        const auto &grade = launches.grade.lines.front();
        result.add(grade == "Course saved." ? Info : Warning, grade);
    }
    result.add(editor.status().empty() ? Info : Warning, editor.footer());
    return result;
}

Route SelectionWindow::redraw(const char *operation) {
    if (draining && !editor.open()) {
        return Route::Handled;
    }

    if (refresh()) {
        return Route::Handled;
    }
    fail(operation);
    return Route::Failed;
}

bool SelectionWindow::animate(Uint64 now) {
    // Consume modal input already in the queue before enabling confirmation.
    if (!SDL_HasEvents(SDL_EVENT_KEY_DOWN, SDL_EVENT_KEY_UP) &&
        !SDL_HasEvent(SDL_EVENT_MOUSE_BUTTON_DOWN) &&
        !SDL_HasEvent(SDL_EVENT_JOYSTICK_BUTTON_DOWN)) {
        search.poll(*skin);
    }
    int delta = controls.repeat.poll(now, controls.panel() == 3);
    if (delta && controls.panel() == 3) {
        option(delta < 0 ? -59 : 59, std::abs(delta));
    } else {
        if (delta) {
            move(delta);
        }
        showPanel();
        search.checkVisible(*skin);
    }

    return refresh();
}

Route SelectionWindow::wait(SDL_Event &event, Uint64 &lastDraw) {
    if (skin && !editor.open()) {
        if (SDL_GetTicksNS() >= deadline && !animate(SDL_GetTicks())) {
            fail("Animate selection");
            return Route::Failed;
        }

        const auto now = SDL_GetTicksNS();
        const auto remaining = deadline > now ? deadline - now : 0;
        if (!SDL_WaitEventTimeout(&event, int(remaining / SDL_NS_PER_MS))) {
            if (remaining && remaining < SDL_NS_PER_MS) {
                SDL_DelayNS(remaining);
            }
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
    } else if (controls.monitorDirty) {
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
    diagnostics::selection();
    music.selectionMusic(root);
    if (skin && root) {
        try {
            launches.opponents.emplace(history::database(), skin->tableFile);
        } catch (const std::exception &e) {
            diagnostics::record("warn startup rivals_history_unavailable");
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

Route SelectionWindow::drain(SDL_Event event) {
    // One blocking swap per event would throttle the input queue to the refresh rate.
    // Route in order, leaving the next scheduled animation to draw the latest state.
    if (!skin || editor.open()) {
        return route(event);
    }

    draining = true;
    Route result;
    int remaining = 512;
    do {
        if (event.type == SDL_EVENT_WINDOW_RESTORED || event.type == SDL_EVENT_WINDOW_EXPOSED) {
            deadline = 0;
        }
        result = route(event);
    } while (result == Route::Handled && draining && !editor.open() && --remaining &&
             SDL_PollEvent(&event));
    draining = false;
    return result;
}

int SelectionWindow::loop() {
    SDL_Event event;
    controls.focus = {SDL_GetWindowID(window), SDL_GetKeyboardFocus() == window};
    Uint64 lastDraw = 0;
    for (;;) {
        if (editor.expire(SDL_GetTicks()) && !refresh()) {
            return fail("Restore display");
        }

        if (controls.monitorDirty && SDL_GetTicks() - lastDraw >= 33) {
            if (editor.open() && !refresh()) {
                return fail("Refresh monitor");
            }

            controls.monitorDirty = false;
            lastDraw = SDL_GetTicks();
        }

        auto result = wait(event, lastDraw);
        if (result == Route::Pass) {
            result = drain(event);
        }
        if (result == Route::Handled && launches.grade.checking() &&
            !SDL_HasEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST)) {
            result = pollCourse();
        }
        if (result == Route::Quit) {
            return 0;
        }
        if (result == Route::Failed) {
            return 1;
        }
    }
}

bool SelectionWindow::managementAvailable() const {
    return (!launches.opponents || !launches.opponents->editorOpen()) &&
           (!launches.pendingCourse || launches.pendingCourse->saved);
}

void SelectionWindow::cycleReplay() {
    showPanel();
    launches.records.cycleReplay();
    showPanel();
}

bool SelectionWindow::rivalShortcut(SDL_Scancode code, bool shift) {
    if (!launches.opponents) {
        return false;
    }
    if (launches.opponents->editorOpen() && code == SDL_SCANCODE_ESCAPE) {
        launches.opponents->dismiss();
        return true;
    }
    if (code < SDL_SCANCODE_F7 || code > SDL_SCANCODE_F9) {
        return false;
    }
    launches.problem.clear();
    launches.opponents->press(code - SDL_SCANCODE_F7 + 7, shift);
    showPanel();
    return true;
}

void SelectionWindow::back() {
    if (launches.grade.checking()) {
        cancelCourse();
        return;
    }

    launches.problem.clear();
    controls.repeat = {};
    if (skin->folderDepth()) {
        music.play(audio::FolderClose);
    }
    launches.grade.clear();
    skin->back();
}

Route SelectionWindow::restore() {
    diagnostics::selection();
    if (skin->query) {
        skin->query->invalidate();
    }
    controls.settling = false;
    controls.wheel = {};
    music.selectionMusic(root);
    launches.records.reset();
    if (launches.opponents) {
        launches.opponents->resume();
    }
    skin->resume(editor.active.view, editor.active.visible);

    if (redraw("Restore selection") == Route::Failed) {
        return Route::Failed;
    }
    controls.returnedAt = SDL_GetTicksNS();
    controls.focus.active = SDL_GetKeyboardFocus() == window;
    showPanel();
    return Route::Handled;
}

Route SelectionWindow::open(Confirmation request) {
    launches.problem.clear();
    controls.repeat = {};
    int before = skin->folderDepth();
    skin->open();
    if (skin->folderDepth() > before) {
        music.play(audio::FolderOpen);
    }

    launches.prepareCourse(skin->confirmedCourse(), request, skin->courseVersion());
    if (root && skin->confirmed()) {
        return play(request, {});
    }
    return redraw("Refresh window surface");
}

Route SelectionWindow::pollCourse() {
    const bool available = root && controls.focus.active && !editor.open() && !controls.panel() &&
                           managementAvailable();
    auto plan = launches.takeCourse(skin->courseVersion(), available);
    if (!plan) {
        return Route::Handled;
    }

    // The release may already have been processed while checking the course.
    return play({.action = -1, .joystick = launches.intent->joystick}, std::move(plan));
}

Route SelectionWindow::play(Confirmation request, std::optional<course::Plan> plan) {
    music.highlight();
    WindowPlay playWindow{.scores = scores,
                          .window = window,
                          .root = root,
                          .editor = editor,
                          .skin = *skin,
                          .returnedAt = controls.returnedAt,
                          .confirmation = request.action,
                          .joystick = request.joystick,
                          .pointer = request.pointer,
                          .sounds = music.connected(),
                          .configured = configured};

    draining = false;
    preview->release();
    pacer = {};
    deadline = 0;
    if (launches.launchPlay(playWindow, request, std::move(plan))) {
        return Route::Quit;
    }
    return restore();
}
