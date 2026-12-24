#include "selection_window.hpp"
#include "replay.hpp"
#include <algorithm>
#include <SDL3/SDL.h>

namespace {
using namespace settings;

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

// Keep the physical source and confirmation even when navigation synthesizes a key.
struct WindowInput {
    SelectionWindow &s;
    SDL_Event event;
    Editor &editor = s.editor;
    Selection *skin = s.skin;
    const std::array<SDL_Scancode, Count> &keys = editor.active.keys;
    bool joystick =
        event.type >= SDL_EVENT_JOYSTICK_AXIS_MOTION && event.type <= SDL_EVENT_JOYSTICK_REMOVED;
    int action = -1;
    bool down = event.type == SDL_EVENT_KEY_DOWN;
    bool analog = event.type == SDL_EVENT_JOYSTICK_AXIS_MOTION;
    int source = 0;
    int confirmation = Open, clickedSlot = -1;

    bool idle() const {
        return s.manage && !editor.open() && !s.panel() &&
               (!s.opponents || !s.opponents->editorOpen()) &&
               (!s.pendingCourse || s.pendingCourse->saved) && s.focus.accepts(event, s.returnedAt);
    }

    Route setupChanged() {
        s.repeat = {};
        s.movement = SDL_SCANCODE_UNKNOWN;
        s.wheel = {};
        s.monitorDirty = false;
        if (!editor.open()) {
            s.settling = event.type == SDL_EVENT_JOYSTICK_AXIS_MOTION;
            if (s.settling) {
                auto time = event.jaxis.timestamp / 1000;
                auto calibration = editor.active.calibration();
                s.wheel.sample(calibration, event.jaxis.value, time);
                s.wheel.direction = 1;
                s.wheel.deadline = time + calibration.stopMs * 1000;
            }
            s.showPanel();
        }

        return s.redraw("Controller setup");
    }

    Route controller() {
        bool accepted = s.focus.accepts(event, s.returnedAt);
        auto before = editor.current();
        bool editing = editor.open();
        int edge = editor.joystick(event, accepted, skin && !s.panel());
        if (editing != editor.open()) {
            return setupChanged();
        }
        if (before != editor.current()) {
            s.settling = false;
            s.repeat = {};
            s.modifiers[1] = 0;
            s.wheel = {};
        }

        if (editor.open() && editor.controller) {
            s.monitorDirty = true;
        }

        if (!skin || editor.open()) {
            return Route::Handled;
        }

        if (event.type == SDL_EVENT_JOYSTICK_AXIS_MOTION &&
            editor.acceptsAxis(event.jaxis, accepted)) {
            auto time = event.jaxis.timestamp / 1000;
            if (s.wheel.expire(time)) {
                s.settling = false;
            }
            int direction = s.wheel.sample(editor.active.calibration(), event.jaxis.value, time);
            if (s.settling) {
                return Route::Handled;
            }

            s.wheel.direction = 0;
            if (direction) {
                action = direction > 0 ? Scratch : SecondScratch;
                down = true;
            }
        } else if (edge) {
            action = editor.active.pad.action(std::abs(edge));
            down = edge > 0;
        }
        return Route::Pass;
    }

    Route buttons() {
        const auto oldPanel = s.panel();
        if (joystick) {
            const auto result = controller();
            if (result != Route::Pass) {
                return result;
            }
        } else if (skin && !editor.open() &&
                   (event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP) &&
                   (!event.key.windowID || event.key.windowID == s.focus.window) &&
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

        source = joystick                                   ? -action - 1
                 : (down || event.type == SDL_EVENT_KEY_UP) ? int(normalize(event.key.scancode))
                                                            : 0;
        if (!down && source) {
            s.repeat.release(source);
        }

        return modifiers(oldPanel);
    }

    Route modifiers(unsigned oldPanel) {
        if (action == Start || action == Select) {
            unsigned bit = action == Start ? 1 : 2;
            if (down) {
                s.modifiers[joystick] |= bit;
            } else {
                s.modifiers[joystick] &= ~bit;
            }
        }

        if (s.panel() != oldPanel) {
            if (!s.settling) {
                s.wheel = {};
            }

            if (!oldPanel) {
                s.music.play(audio::PanelOpen);
            } else if (!s.panel()) {
                s.music.play(audio::PanelClose);
            }
            s.repeat = {};
            s.movement = SDL_SCANCODE_UNKNOWN;
            s.showPanel();
            return s.redraw("Options");
        }
        return Route::Pass;
    }

    Route pointer() {
        if (skin && event.type == SDL_EVENT_WINDOW_MOUSE_LEAVE &&
            event.window.windowID == s.focus.window) {
            skin->pointer.reset();
        }

        if (skin && event.type == SDL_EVENT_MOUSE_MOTION &&
            event.motion.windowID == s.focus.window) {
            skin->pointer = skinPointer(s.window, *skin, event.motion.x, event.motion.y);
        }

        if (skin && editor.open() && event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
            event.button.windowID == s.focus.window && event.button.button == SDL_BUTTON_LEFT &&
            s.focus.accepts(event, s.returnedAt)) {
            int w, h;
            if (SDL_GetWindowSize(s.window, &w, &h)) {
                editor.clickTab(event.button.x, event.button.y, w, h);
            }

            return s.redraw("Select settings category");
        }

        if (skin && !editor.open() && event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
            event.button.windowID == s.focus.window &&
            (event.button.button == SDL_BUTTON_LEFT || event.button.button == SDL_BUTTON_RIGHT)) {
            return click();
        }
        return Route::Pass;
    }

    Route click() {
        skin->pointer = skinPointer(s.window, *skin, event.button.x, event.button.y);
        if (!skin->pointer) {
            return Route::Handled;
        }

        int id = skin->click(skin->pointer->x, skin->pointer->y,
                             event.button.button == SDL_BUTTON_RIGHT);
        if (id == 14 || id == -14) {
            if (!idle()) {
                return Route::Handled;
            }

            skin->save();
            *s.manage = Manage::Skins;
            return Route::Quit;
        }

        if ((id == 79 || id == -79) && (s.panel() || !s.focus.accepts(event, s.returnedAt))) {
            return Route::Handled;
        }

        clickedSlot = replay::button(id < 0 && id >= -318 ? -id : id);
        if (clickedSlot >= 0 &&
            (!s.focus.accepts(event, s.returnedAt) || s.panel() || !skin->highlighted())) {
            return Route::Handled;
        }

        if (clickedSlot >= 0 || id == Selection::OpenBar || id == Selection::CloseBar) {
            confirmation = -1;
            event = {};
            event.type = SDL_EVENT_KEY_DOWN;
            event.key.scancode = keys[id == Selection::CloseBar ? Parent : Open];
        } else {
            if (id) {
                s.option(id);
            }

            return s.redraw("Skin click");
        }
        return Route::Pass;
    }

    Route navigate() {
        if (s.panel() &&
            (joystick || event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP ||
             event.type == SDL_EVENT_MOUSE_BUTTON_DOWN)) {
            int id = panelEvent(s.panel(), action);
            if (down && id) {
                if (std::abs(id) == 59) {
                    s.repeat.press(source, id < 0 ? -1 : 1, SDL_GetTicks());
                }
                s.option(id);
                return s.redraw("Options");
            }
            return Route::Handled;
        }

        if (skin && !editor.open() && down &&
            (action == Key6 ||
             (!joystick && event.key.scancode == SDL_SCANCODE_4 && !event.key.repeat))) {
            s.showPanel();
            s.records.cycleReplay();
            s.showPanel();
            return Route::Handled;
        }

        if (joystick || (down && action >= Key1 &&
                         std::find(keys.begin(), keys.begin() + Parent + 1,
                                   normalize(event.key.scancode)) == keys.begin() + Parent + 1)) {
            if (!down) {
                return Route::Handled;
            }

            int menu = navigation(action, skin && skin->folder());
            if (menu < 0) {
                return Route::Handled;
            }

            confirmation = action;
            event = {};
            event.type = SDL_EVENT_KEY_DOWN;
            event.key.scancode = keys[menu];
        }
        return Route::Pass;
    }

    Route dispatch() {
        switch (event.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            if (skin) {
                skin->save();
            }

            return Route::Quit;
        case SDL_EVENT_KEY_UP:
            if ((!event.key.windowID || event.key.windowID == SDL_GetWindowID(s.window)) &&
                normalize(event.key.scancode) == s.movement) {
                s.movement = SDL_SCANCODE_UNKNOWN;
            }
            return Route::Handled;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            s.settling = false;
            s.repeat = {};
            s.movement = SDL_SCANCODE_UNKNOWN;
            s.wheel = {};
            if (s.panel()) {
                s.music.play(audio::PanelClose);
                s.modifiers[0] = s.modifiers[1] = 0;
                s.showPanel();
            }
            editor.blur();
            return s.redraw("Refresh");
        case SDL_EVENT_KEY_DOWN:
            return keyDown();
        case SDL_EVENT_WINDOW_EXPOSED:
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            return s.redraw("Refresh window surface");
        default:
            return Route::Handled;
        }
    }

    void settingsKey(SDL_Scancode code) {
        s.repeat = {};
        bool captured = editor.capturing();
        editor.press(code, event.key.timestamp);
        s.settling = false;
        s.wheel = {};
        if (!editor.open()) {
            s.showPanel();
        }

        if (!joystick && editor.open() && (code == SDL_SCANCODE_UP || code == SDL_SCANCODE_DOWN) &&
            !captured) {
            s.movement = code;
        }
    }

    Route keyDown() {
        if (!skin || (event.key.windowID && event.key.windowID != SDL_GetWindowID(s.window))) {
            return Route::Handled;
        }

        auto code = normalize(event.key.scancode);
        if (event.key.repeat && !editor.open()) {
            return Route::Handled;
        }

        if (event.key.repeat && (s.movement == SDL_SCANCODE_UNKNOWN || s.movement != code)) {
            return Route::Handled;
        }

        s.movement = SDL_SCANCODE_UNKNOWN;
        if ((code == SDL_SCANCODE_F6 || code == SDL_SCANCODE_F4) && idle() &&
            std::ranges::find(keys, code) == std::end(keys)) {
            skin->save();
            *s.manage = code == SDL_SCANCODE_F6 ? Manage::Library : Manage::Skins;
            return Route::Quit;
        }

        return shortcut(code);
    }

    Route shortcut(SDL_Scancode code) {
        if (editor.open() || code == SDL_SCANCODE_F2) {
            settingsKey(code);
        } else if (s.opponents && s.opponents->editorOpen() && action < 0 &&
                   code == SDL_SCANCODE_ESCAPE) {
            s.opponents->dismiss();
        } else if (s.opponents && code >= SDL_SCANCODE_F7 && code <= SDL_SCANCODE_F9 &&
                   action < 0) {
            s.problem.clear();
            s.opponents->press(code - SDL_SCANCODE_F7 + 7, event.key.mod & SDL_KMOD_SHIFT);
            s.showPanel();
        } else if (code == keys[Up] || code == keys[Down]) {
            s.problem.clear();
            if (!analog) {
                s.repeat.press(source, code == keys[Down] ? 1 : -1, SDL_GetTicks());
            }
            s.move(code == keys[Down] ? 1 : -1);
        } else if (code == keys[Open]) {
            return s.open({confirmation, clickedSlot, joystick});
        } else if (code == keys[Parent]) {
            s.problem.clear();
            s.repeat = {};
            if (skin->folderDepth()) {
                s.music.play(audio::FolderClose);
            }
            s.grade.clear();
            skin->back();
        } else {
            return Route::Handled;
        }
        return s.redraw("Refresh window surface");
    }

    Route route() {
        if (s.root && event.type == SDL_EVENT_WINDOW_FOCUS_GAINED &&
            event.window.windowID == s.focus.window) {
            s.inherited.reset();
        }

        if (s.inherited.ignore(event)) {
            return Route::Handled;
        }

        s.focus.observe(event);
        if (skin && editor.screen.event(event, s.focus.accepts(event, s.returnedAt), editor.open(),
                                        editor.active.display)) {
            editor.checkTrial();
            skin->pointer.reset();
            return s.redraw("Refresh display");
        }

        for (auto step : {&WindowInput::buttons, &WindowInput::pointer, &WindowInput::navigate}) {
            const auto result = (this->*step)();
            if (result != Route::Pass) {
                return result;
            }
        }
        return dispatch();
    }
};
} // namespace

Route SelectionWindow::route(SDL_Event event) {
    return WindowInput{*this, event}.route();
}
