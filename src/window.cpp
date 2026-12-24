#include "window.hpp"
#include "score_saves.hpp"
#include "course.hpp"
#include "device.hpp"
#include "frame.hpp"
#include "launch.hpp"
#include "menu.hpp"
#include "menu_records.hpp"
#include "pcm_budget.hpp"
#include "play.hpp"
#include "preview_renderer.hpp"
#include "replay.hpp"
#include "rival_menu.hpp"
#include "selection.hpp"
#include "settings.hpp"
#include "sounds.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cstdio>
#include <format>
#include <memory>
#include <optional>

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

[[nodiscard]] std::optional<SDL_FPoint> skinPointer(SDL_Window *window, const Selection &skin,
                                                    float x, float y) {
    int w, h;
    if (!SDL_GetWindowSize(window, &w, &h) || w <= 0 || h <= 0) {
        return {};
    }

    const auto point =
        presentation::pointer(x, y, presentation::fit(w, h, skin.width(), skin.height()));
    if (!point) {
        return {};
    }

    return SDL_FPoint{point->x * skin.width(), point->y * skin.height()};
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
    using namespace settings;
    Editor editor(skin ? file : std::filesystem::path{});

    if (skin) {
        editor.screen.start(window.get(), editor.active.display);
    }
    audio::Sounds sounds;
    std::optional<audio::Output<audio::Sounds>> output;
    auto openOutput = [&] {
        editor.audioStatus = "Connecting";
        try {
            output.emplace(sounds).open(editor.active.sink, editor.active.bufferFrames);
        } catch (const std::exception &) {
            output.reset();
            editor.audioStatus = "Output unavailable. Retry.";
        }
    };

    auto selectionMusic = [&] {
        if (!root) {
            return;
        }

        try {
            std::mt19937 rng(std::random_device{}());
            sounds.master = editor.active.volume;
            audio::Sounds fresh;
            fresh.load(root, rng);
            // Without PW_STREAM_FLAG_RT_PROCESS, process runs on this thread loop.
            if (output) {
                pw_thread_loop_lock(output->loop);
                if (output->failed || !output->frames) {
                    pw_thread_loop_unlock(output->loop);
                    output.reset();
                }
            }
            sounds.replace(fresh, output.has_value());
            sounds.play(audio::Select);
            if (output) {
                pw_thread_loop_unlock(output->loop);
            } else {
                openOutput();
            }
        } catch (const std::exception &e) {
            output.reset();
            editor.audioStatus = "Scene audio unavailable. Retry.";
            std::fprintf(stderr, "Scene sounds unavailable: %s\n", e.what());
        }
    };
    selectionMusic();
    course::Entry grade;
    std::optional<course::Run> pendingCourse;
    auto move = [&](int step) {
        grade.clear();
        sounds.play(audio::Scratch);
        skin->move(step);
    };
    const auto &keys = editor.active.keys;
    SDL_Scancode movement = SDL_SCANCODE_UNKNOWN;

    std::optional<rivals::Menu> opponents;
    if (skin && root) {
        try {
            opponents.emplace(history::database(), skin->tableFile);
        } catch (const std::exception &e) {
            std::fprintf(stderr, "Rivals unavailable: %s\n", e.what());
        }
    }
    MenuRecords records;
    MenuRepeat repeat;
    unsigned modifiers[2]{};
    auto panel = [&] { return modifiers[0] | modifiers[1]; };
    auto showPanel = [&] {
        auto &v = editor.active.view;
        records.poll(skin->highlighted());
        records.updateBars(*skin);
        if (opponents) {
            opponents->update(*skin, v);
        }
        skin->record = records.current;
        skin->totals = records.totals;
        skin->panel(panel(), v, editor.active.visible);
    };

    auto option = [&](int id, int step = 1) {
        grade.clear();
        if (std::abs(id) == 77 || std::abs(id) == 79) {
            if (std::abs(id) == 77) {
                skin->target.turn(id > 0 ? 1 : -1, !skin->rivalName.empty());
            } else if (opponents) {
                opponents->select(id > 0 ? 1 : -1);
            }
            sounds.play(audio::Change);
            showPanel();
            return;
        }

        auto v = editor.active.view;
        bool visible = editor.active.visible;
        optionEvent(v, visible, id, step);
        if (v != editor.active.view || visible != editor.active.visible) {
            sounds.play(audio::Change);
        }
        editor.remember(v, visible);
        showPanel();
    };
    Turntable wheel;
    std::string problem;
    bool inAudio = false, discoveryFailed = false;
    auto monitorAudio = [&] {
        bool visible = editor.open() && editor.audioPage;
        if ((visible && !inAudio) || editor.retryAudio) {
            editor.sinks.clear();
            discoveryFailed = false;
            try {
                for (auto &[name, serial] : audio::discover()) {
                    if (!serial.empty() && name.size() <= 255) {
                        editor.sinks.insert(name);
                    }
                }
            } catch (const std::exception &) {
                discoveryFailed = true;
            }
        }
        inAudio = visible;
        if (editor.retryAudio) {
            editor.retryAudio = false;
            output.reset();
            openOutput();
        }
        editor.audioClock = "Rate and quantum unavailable";
        editor.audioDelay = "Delay unavailable";
        if (!output) {
            return true;
        }

        auto info = output->read();
        auto state = info.state(output->failed, output->opened, SDL_GetTicks());
        switch (state) {
        case audio::Health::Failed:
            editor.audioStatus = "Disconnected. Retry.";
            break;
        case audio::Health::Stalled:
            editor.audioStatus = "Output stalled. Retry.";
            break;
        case audio::Health::Starting:
            editor.audioStatus = "Connecting";
            return false;
        case audio::Health::Waiting:
            editor.audioStatus = "Waiting for audio";
            return false;
        case audio::Health::Live:
            editor.audioStatus =
                discoveryFailed               ? "Scan failed. Retry."
                : !info.quantum || !info.rate ? "Negotiating"
                : info.quantum != unsigned(editor.active.bufferFrames) || info.graph != 48000
                    ? "Graph differs from request"
                    : "Playing";
            if (info.rate && info.graph && info.quantum) {
                editor.audioClock = std::format("PCM {} Hz   Graph {} Hz / {} frames", info.rate,
                                                info.graph, info.quantum);
            }
            editor.audioDelay = std::format("Estimated delay   {:.2f} ms", info.delayUs / 1000.);
            return false;
        }

        output.reset();
        return true;
    };

    auto refresh = [&] {
        sounds.master = editor.active.volume;
        if (!skin) {
            return present(window.get());
        }

        bool inactive = monitorAudio();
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

        return SDL_SetWindowTitle(window.get(), ("Septone - " + skin->title()).c_str()) &&
               preview->present(*skin, lines, heading,
                                inactive ? "Audio inactive. F2   Audio   Reconnect"
                                         : editor.footer(),
                                showRivals);
    };
    if (skin) {
        showPanel();
    }

    if (!refresh()) {
        return fail("Present initial window surface");
    }

    SDL_Event event;
    launch::HeldKeys inherited;
    InputFocus focus{SDL_GetWindowID(window.get()), SDL_GetKeyboardFocus() == window.get()};
    Uint64 returnedAt = 0;
    // Ignore the tail of the setup turn until the platter pauses.
    bool settling = false;
    bool monitorDirty = false;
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

        if (skin && !editor.open()) {
            auto interval = std::max<Uint64>(16, std::chrono::ceil<std::chrono::milliseconds>(
                                                     play::frameInterval(editor.screen.live.cap))
                                                     .count());
            if (SDL_GetTicks() - lastSkin >= interval) {
                lastSkin = SDL_GetTicks();
                int delta = repeat.poll(lastSkin, panel() == 3);
                if (delta && panel() == 3) {
                    option(delta < 0 ? -59 : 59, std::abs(delta));
                } else {
                    if (delta) {
                        move(delta);
                    }
                    showPanel();
                }

                if (!refresh()) {
                    return fail("Animate selection");
                }
            }

            auto elapsed = SDL_GetTicks() - lastSkin;
            if (!SDL_WaitEventTimeout(&event, elapsed >= interval ? 0 : int(interval - elapsed))) {
                continue;
            }
        } else if (editor.open() && (editor.audioPage || editor.deadline)) {
            if (SDL_GetTicks() - lastDraw >= 250) {
                if (!refresh()) {
                    return fail("Refresh audio");
                }

                lastDraw = SDL_GetTicks();
            }

            if (!SDL_WaitEventTimeout(&event, 250)) {
                continue;
            }
        } else if (monitorDirty) {
            if (!SDL_WaitEventTimeout(&event, 33)) {
                continue;
            }
        } else if (!SDL_WaitEvent(&event)) {
            break;
        }

        if (root && event.type == SDL_EVENT_WINDOW_FOCUS_GAINED &&
            event.window.windowID == focus.window) {
            inherited.reset();
        }

        if (inherited.ignore(event)) {
            continue;
        }

        focus.observe(event);
        if (skin && editor.screen.event(event, focus.accepts(event, returnedAt), editor.open(),
                                        editor.active.display)) {
            editor.checkTrial();
            skin->pointer.reset();
            if (!refresh()) {
                return fail("Refresh display");
            }

            continue;
        }

        bool joystick = event.type >= SDL_EVENT_JOYSTICK_AXIS_MOTION &&
                        event.type <= SDL_EVENT_JOYSTICK_REMOVED;
        int action = -1;
        bool down = event.type == SDL_EVENT_KEY_DOWN;
        auto oldPanel = panel();
        if (joystick) {
            bool accepted = focus.accepts(event, returnedAt);
            auto before = editor.current();
            bool editing = editor.open();
            int edge = editor.joystick(event, accepted, skin && !panel());
            if (editing != editor.open()) {
                repeat = {};
                movement = SDL_SCANCODE_UNKNOWN;
                wheel = {};
                monitorDirty = false;
                if (!editor.open()) {
                    settling = event.type == SDL_EVENT_JOYSTICK_AXIS_MOTION;
                    if (settling) {
                        auto time = event.jaxis.timestamp / 1000;
                        auto calibration = editor.active.calibration();
                        wheel.sample(calibration, event.jaxis.value, time);
                        wheel.direction = 1;
                        wheel.deadline = time + calibration.stopMs * 1000;
                    }
                    showPanel();
                }

                if (!refresh()) {
                    return fail("Controller setup");
                }

                continue;
            }

            if (before != editor.current()) {
                settling = false;
                repeat = {};
                modifiers[1] = 0;
                wheel = {};
            }

            if (editor.open() && editor.controller) {
                monitorDirty = true;
            }

            if (!skin || editor.open()) {
                continue;
            }

            if (event.type == SDL_EVENT_JOYSTICK_AXIS_MOTION &&
                editor.acceptsAxis(event.jaxis, accepted)) {
                auto time = event.jaxis.timestamp / 1000;
                if (wheel.expire(time)) {
                    settling = false;
                }
                int direction = wheel.sample(editor.active.calibration(), event.jaxis.value, time);
                if (settling) {
                    continue;
                }

                wheel.direction = 0;
                if (direction) {
                    action = direction > 0 ? Scratch : SecondScratch;
                    down = true;
                }
            } else if (edge) {
                action = editor.active.pad.action(std::abs(edge));
                down = edge > 0;
            }
        } else if (skin && !editor.open() &&
                   (event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP) &&
                   (!event.key.windowID || event.key.windowID == focus.window) &&
                   !event.key.repeat) {
            auto code = normalize(event.key.scancode);
            if (code == keys[Start]) {
                action = Start;
            } else if (code == keys[Select]) {
                action = Select;
            } else if (int lane = editor.active.lane(code); lane >= 0) {
                action = Key1 + lane;
            }
        }
        bool analog = event.type == SDL_EVENT_JOYSTICK_AXIS_MOTION;
        int source = joystick                                   ? -action - 1
                     : (down || event.type == SDL_EVENT_KEY_UP) ? int(normalize(event.key.scancode))
                                                                : 0;
        if (!down && source) {
            repeat.release(source);
        }

        if (action == Start || action == Select) {
            unsigned bit = action == Start ? 1 : 2;
            if (down) {
                modifiers[joystick] |= bit;
            } else {
                modifiers[joystick] &= ~bit;
            }
        }

        if (panel() != oldPanel) {
            if (!settling) {
                wheel = {};
            }

            if (!oldPanel) {
                sounds.play(audio::PanelOpen);
            } else if (!panel()) {
                sounds.play(audio::PanelClose);
            }
            repeat = {};
            movement = SDL_SCANCODE_UNKNOWN;
            showPanel();
            if (!refresh()) {
                return fail("Options");
            }

            continue;
        }

        int confirmation = Open, clickedSlot = -1;
        if (skin && event.type == SDL_EVENT_WINDOW_MOUSE_LEAVE &&
            event.window.windowID == focus.window) {
            skin->pointer.reset();
        }

        if (skin && event.type == SDL_EVENT_MOUSE_MOTION && event.motion.windowID == focus.window) {
            skin->pointer = skinPointer(window.get(), *skin, event.motion.x, event.motion.y);
        }

        if (skin && editor.open() && event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
            event.button.windowID == focus.window && event.button.button == SDL_BUTTON_LEFT &&
            focus.accepts(event, returnedAt)) {
            int w, h;
            if (SDL_GetWindowSize(window.get(), &w, &h)) {
                editor.clickTab(event.button.x, event.button.y, w, h);
            }

            if (!refresh()) {
                return fail("Select settings category");
            }

            continue;
        }

        auto idle = [&] {
            return manage && !editor.open() && !panel() &&
                   (!opponents || !opponents->editorOpen()) &&
                   (!pendingCourse || pendingCourse->saved) && focus.accepts(event, returnedAt);
        };
        if (skin && !editor.open() && event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
            event.button.windowID == focus.window &&
            (event.button.button == SDL_BUTTON_LEFT || event.button.button == SDL_BUTTON_RIGHT)) {
            skin->pointer = skinPointer(window.get(), *skin, event.button.x, event.button.y);
            if (!skin->pointer) {
                continue;
            }

            int id = skin->click(skin->pointer->x, skin->pointer->y,
                                 event.button.button == SDL_BUTTON_RIGHT);
            if (id == 14 || id == -14) {
                if (!idle()) {
                    continue;
                }

                skin->save();
                *manage = Manage::Skins;
                return 0;
            }

            if ((id == 79 || id == -79) && (panel() || !focus.accepts(event, returnedAt))) {
                continue;
            }

            clickedSlot = replay::button(id < 0 && id >= -318 ? -id : id);
            if (clickedSlot >= 0 &&
                (!focus.accepts(event, returnedAt) || panel() || !skin->highlighted())) {
                continue;
            }

            if (clickedSlot >= 0 || id == Selection::OpenBar || id == Selection::CloseBar) {
                confirmation = -1;
                event = {};
                event.type = SDL_EVENT_KEY_DOWN;
                event.key.scancode = keys[id == Selection::CloseBar ? Parent : Open];
            } else {
                if (id) {
                    option(id);
                }

                if (!refresh()) {
                    return fail("Skin click");
                }

                continue;
            }
        }

        if (panel() &&
            (joystick || event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP ||
             event.type == SDL_EVENT_MOUSE_BUTTON_DOWN)) {
            int id = panelEvent(panel(), action);
            if (down && id) {
                if (std::abs(id) == 59) {
                    repeat.press(source, id < 0 ? -1 : 1, SDL_GetTicks());
                }
                option(id);
                if (!refresh()) {
                    return fail("Options");
                }
            }
            continue;
        }

        if (skin && !editor.open() && down &&
            (action == Key6 ||
             (!joystick && event.key.scancode == SDL_SCANCODE_4 && !event.key.repeat))) {
            showPanel();
            records.cycleReplay();
            showPanel();
            continue;
        }

        if (joystick || (down && action >= Key1 &&
                         std::find(keys.begin(), keys.begin() + Parent + 1,
                                   normalize(event.key.scancode)) == keys.begin() + Parent + 1)) {
            if (!down) {
                continue;
            }

            int menu = navigation(action, skin && skin->folder());
            if (menu < 0) {
                continue;
            }

            confirmation = action;
            event = {};
            event.type = SDL_EVENT_KEY_DOWN;
            event.key.scancode = keys[menu];
        }
        switch (event.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            if (skin) {
                skin->save();
            }

            return 0;
        case SDL_EVENT_KEY_UP:
            if ((!event.key.windowID || event.key.windowID == SDL_GetWindowID(window.get())) &&
                normalize(event.key.scancode) == movement) {
                movement = SDL_SCANCODE_UNKNOWN;
            }
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            settling = false;
            repeat = {};
            movement = SDL_SCANCODE_UNKNOWN;
            wheel = {};
            if (panel()) {
                sounds.play(audio::PanelClose);
                modifiers[0] = modifiers[1] = 0;
                showPanel();
            }
            editor.blur();
            if (!refresh()) {
                return fail("Refresh");
            }

            break;
        case SDL_EVENT_KEY_DOWN: {
            if (!skin ||
                (event.key.windowID && event.key.windowID != SDL_GetWindowID(window.get()))) {
                break;
            }

            auto code = normalize(event.key.scancode);
            if (event.key.repeat && !editor.open()) {
                break;
            }

            if (event.key.repeat && (movement == SDL_SCANCODE_UNKNOWN || movement != code)) {
                break;
            }

            movement = SDL_SCANCODE_UNKNOWN;
            if ((code == SDL_SCANCODE_F6 || code == SDL_SCANCODE_F4) && idle() &&
                std::ranges::find(keys, code) == std::end(keys)) {
                skin->save();
                *manage = code == SDL_SCANCODE_F6 ? Manage::Library : Manage::Skins;
                return 0;
            }

            if (editor.open() || code == SDL_SCANCODE_F2) {
                repeat = {};
                bool captured = editor.capturing();
                editor.press(code, event.key.timestamp);
                settling = false;
                wheel = {};
                if (!editor.open()) {
                    showPanel();
                }

                if (!joystick && editor.open() &&
                    (code == SDL_SCANCODE_UP || code == SDL_SCANCODE_DOWN) && !captured) {
                    movement = code;
                }
            } else if (opponents && opponents->editorOpen() && action < 0 &&
                       code == SDL_SCANCODE_ESCAPE) {
                opponents->dismiss();
            } else if (opponents && code >= SDL_SCANCODE_F7 && code <= SDL_SCANCODE_F9 &&
                       action < 0) {
                problem.clear();
                opponents->press(code - SDL_SCANCODE_F7 + 7, event.key.mod & SDL_KMOD_SHIFT);
                showPanel();
            } else if (code == keys[Up] || code == keys[Down]) {
                problem.clear();
                if (!analog) {
                    repeat.press(source, code == keys[Down] ? 1 : -1, SDL_GetTicks());
                }
                move(code == keys[Down] ? 1 : -1);
            } else if (code == keys[Open]) {
                problem.clear();
                repeat = {};
                int before = skin->folderDepth();
                skin->open();
                if (skin->folderDepth() > before) {
                    sounds.play(audio::FolderOpen);
                }

                auto data = skin->confirmedCourse();
                auto &view = editor.active.view;
                bool launch = false;
                if (!data.empty()) {
                    if (pendingCourse) {
                        if (pendingCourse->save(history::database().parent_path() /
                                                "courses.sqlite3")) {
                            pendingCourse.reset();
                            grade.lines = {"Course saved."};
                        }
                    } else if (confirmation == Key5 || confirmation == Key7 || clickedSlot >= 0) {
                        grade.clear();
                        grade.lines = {"Course replay and autoplay are disabled."};
                    } else if (grade.checked(data, view)) {
                        launch = true;
                    } else {
                        grade.start(data, view);
                    }
                } else {
                    grade.clear();
                }

                if (root && (launch || skin->confirmed())) {
                    problem = "Chart unavailable or changed. Rescan tables.";
                    try {
                        if (opponents) {
                            opponents->pause();
                        }

                        if (launch) {
                            grade.clear();
                            auto plan = course::check(data, view.mode, view.gauge);
                            problem.clear();
                            if (!plan) {
                                grade.lines = {plan.error()};
                            } else {
                                auto &run =
                                    pendingCourse.emplace(std::move(*plan), skin->courseVersion());
                                auto options = editor.active;
                                options.view = run.plan.apply(options.view);
                                sounds.play(audio::Silence);
                                bool quit = false;
                                try {
                                    for (auto &song : run.plan.songs) {
                                        run.beginStage();
                                        if (!std::filesystem::is_regular_file(
                                                std::filesystem::symlink_status(song.path))) {
                                            throw std::runtime_error("Missing course stage");
                                        }

                                        auto source = bms::source(song.path);
                                        auto id = history::identity(source.bytes, song.digest);
                                        quit = play::run(scores, window.get(), song.path, root,
                                                         source, id, options, returnedAt, &editor,
                                                         run.confirmation(confirmation), joystick,
                                                         skin->tableLabel(),
                                                         output ? &sounds : nullptr, -1, &run, {},
                                                         nullptr, {},
                                                         configured) == play::Destination::Quit;
                                        returnedAt = SDL_GetTicksNS();
                                        if (quit || run.outcome != "running") {
                                            break;
                                        }
                                    }
                                } catch (const std::exception &ex) {
                                    run.interrupt(ex.what());
                                    problem = "Course interrupted. Check chart, skin and audio.";
                                }

                                if (!run.saved) {
                                    run.save(history::database().parent_path() / "courses.sqlite3");
                                }

                                if (run.saved) {
                                    pendingCourse.reset();
                                }

                                if (quit && !pendingCourse) {
                                    return 0;
                                }
                            }
                        } else {
                            auto &row = *skin->confirmed();
                            auto source = bms::source(row.path);
                            auto id = history::identity(source.bytes, row.digest);
                            int slot = clickedSlot;
                            if (confirmation == Key7) {
                                problem = "Cannot read replay slots.";
                                records.poll(skin->highlighted());
                                slot = records.selectedReplay(
                                    replay::slots(history::database().parent_path(), id));
                            }

                            std::vector<history::Match> lineup;
                            if (opponents && skin->target.rank == ScoreTarget::rival &&
                                confirmation != Key5 && slot < 0 && confirmation != Key7) {
                                problem = "Rivals unavailable. F9 refresh or choose MAX.";
                                lineup = opponents->confirm(skin->target, id,
                                                            source.decode(0, true), view);
                            }
                            problem.clear();
                            sounds.play(audio::Silence);
                            auto destination = play::run(
                                scores, window.get(), row.path, root, source, id, editor.active,
                                returnedAt, &editor, confirmation, joystick, skin->tableLabel(),
                                output ? &sounds : nullptr, slot, nullptr, lineup,
                                lineup.empty() ? nullptr : &opponents->writes, skin->target,
                                configured);
                            if (destination == play::Destination::HistoryFull) {
                                problem = "8 unsaved scores. Unlock or repair history and retry. "
                                          "Exiting loses unsaved scores.";
                            }

                            if (destination == play::Destination::Quit) {
                                return 0;
                            }
                        }
                    } catch (const audio::PcmError &ex) {
                        problem = ex.what();
                    } catch (const play::UnsupportedRules &ex) {
                        problem = ex.what();
                    } catch (const std::exception &ex) {
                        if (problem.empty()) {
                            std::string_view reason = ex.what();
                            if (reason.contains("replay")) {
                                problem = "Replay unavailable, incompatible or out of sync.";
                            } else if (reason == "Play requires X11") {
                                problem = "Start with X11 or XWayland enabled.";
                            } else if (reason.contains("PipeWire")) {
                                problem = "Audio unavailable. F2   Audio   Reconnect.";
                            } else if (reason == "Cannot render play stage") {
                                problem = "Check the play skin and its image files.";
                            } else {
                                problem = "Check chart, skin and audio. See log for details.";
                            }
                        }

                        std::fprintf(stderr, "Play: %s\n", ex.what());
                    }
                    settling = false;
                    wheel = {};
                    selectionMusic();
                    records.reset();
                    if (opponents) {
                        opponents->resume();
                    }
                    skin->resume(editor.active.view, editor.active.visible);
                    if (!refresh()) {
                        return fail("Restore selection");
                    }

                    returnedAt = SDL_GetTicksNS();
                    focus.active = SDL_GetKeyboardFocus() == window.get();
                    showPanel();
                }
            } else if (code == keys[Parent]) {
                problem.clear();
                repeat = {};
                if (skin->folderDepth()) {
                    sounds.play(audio::FolderClose);
                }
                grade.clear();
                skin->back();
            } else {
                break;
            }
        }
            [[fallthrough]];
        case SDL_EVENT_WINDOW_EXPOSED:
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            if (!refresh()) {
                return fail("Refresh window surface");
            }

            break;
        default:
            break;
        }
    }

    return fail("SDL_WaitEvent");
}
