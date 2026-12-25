#include "selection_window.hpp"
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
    WindowControls &input;
    Editor &editor;
    Selection *skin;
    SDL_Window *window;
    Manage *manage;
    bool resetHeld;

    const std::array<SDL_Scancode, Count> &keys = editor.active.keys;
    bool joystick =
        event.type >= SDL_EVENT_JOYSTICK_AXIS_MOTION && event.type <= SDL_EVENT_JOYSTICK_REMOVED;
    int action = -1;
    bool down = event.type == SDL_EVENT_KEY_DOWN;
    bool analog = event.type == SDL_EVENT_JOYSTICK_AXIS_MOTION;
    int source = 0;
    int confirmation = Open;

    bool idle() const {
        return manage && !editor.open() && !input.panel() && s.managementAvailable() &&
               input.focus.accepts(event, input.returnedAt);
    }

    Route setupChanged() {
        input.repeat = {};
        input.movement = SDL_SCANCODE_UNKNOWN;
        input.wheel = {};
        input.monitorDirty = false;
        if (!editor.open()) {
            input.settling = event.type == SDL_EVENT_JOYSTICK_AXIS_MOTION;
            if (input.settling) {
                auto time = event.jaxis.timestamp / 1000;
                auto calibration = editor.active.calibration();
                input.wheel.sample(calibration, event.jaxis.value, time);
                input.wheel.direction = 1;
                input.wheel.deadline = time + calibration.stopMs * 1000;
            }
            s.showPanel();
        }

        return s.redraw("Controller setup");
    }

    Route controller() {
        bool accepted = input.focus.accepts(event, input.returnedAt);
        auto before = editor.current();
        bool editing = editor.open();
        int edge = editor.joystick(event, accepted, skin && !input.panel());
        if (editing != editor.open()) {
            return setupChanged();
        }
        if (before != editor.current()) {
            input.settling = false;
            input.repeat = {};
            input.modifiers[1] = 0;
            input.wheel = {};
        }

        if (editor.open() && editor.controller) {
            input.monitorDirty = true;
        }

        if (!skin || editor.open()) {
            return Route::Handled;
        }

        if (event.type == SDL_EVENT_JOYSTICK_AXIS_MOTION &&
            editor.acceptsAxis(event.jaxis, accepted)) {
            auto time = event.jaxis.timestamp / 1000;
            if (input.wheel.expire(time)) {
                input.settling = false;
            }
            int direction =
                input.wheel.sample(editor.active.calibration(), event.jaxis.value, time);
            if (input.settling) {
                return Route::Handled;
            }

            input.wheel.direction = 0;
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
        const auto oldPanel = input.panel();
        if (joystick) {
            const auto result = controller();
            if (result != Route::Pass) {
                return result;
            }
        } else if (skin && !editor.open() &&
                   (event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP) &&
                   (!event.key.windowID || event.key.windowID == input.focus.window) &&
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
            input.repeat.release(source);
        }

        return modifiers(oldPanel);
    }

    Route modifiers(unsigned oldPanel) {
        if (action == Start || action == Select) {
            unsigned bit = action == Start ? 1 : 2;
            if (down) {
                input.modifiers[joystick] |= bit;
            } else {
                input.modifiers[joystick] &= ~bit;
            }
        }

        if (input.panel() != oldPanel) {
            if (!input.settling) {
                input.wheel = {};
            }

            if (!oldPanel) {
                s.cancelCourse();
                s.cue(audio::PanelOpen);
            } else if (!input.panel()) {
                s.cue(audio::PanelClose);
            }
            input.repeat = {};
            input.movement = SDL_SCANCODE_UNKNOWN;
            s.showPanel();
            return s.redraw("Options");
        }
        return Route::Pass;
    }

    Route pointer() {
        if (skin && event.type == SDL_EVENT_WINDOW_MOUSE_LEAVE &&
            event.window.windowID == input.focus.window) {
            skin->pointer.reset();
        }

        if (skin && event.type == SDL_EVENT_MOUSE_MOTION &&
            event.motion.windowID == input.focus.window) {
            skin->pointer = skinPointer(window, *skin, event.motion.x, event.motion.y);
            if (skin->pointer && input.drag.move(editor, *skin->pointer, skin->items())) {
                return Route::Handled;
            }
        }

        if (skin && editor.open() && event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
            event.button.windowID == input.focus.window && event.button.button == SDL_BUTTON_LEFT &&
            input.focus.accepts(event, input.returnedAt)) {
            int w, h;
            if (SDL_GetWindowSize(window, &w, &h)) {
                editor.clickTab(event.button.x, event.button.y, w, h);
            }

            return s.redraw("Select settings category");
        }

        if (skin && !editor.open() && event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
            event.button.windowID == input.focus.window &&
            (event.button.button == SDL_BUTTON_LEFT || event.button.button == SDL_BUTTON_RIGHT)) {
            return click();
        }
        return Route::Pass;
    }

    Route selectionShortcut(int id) {
        const unsigned panel = id == 400 ? 3 : 0;
        if (input.panel() != panel || !s.managementAvailable() ||
            !input.focus.accepts(event, input.returnedAt)) {
            return Route::Handled;
        }

        if (id == 13) {
            input.movement = SDL_SCANCODE_UNKNOWN;
            settingsKey(SDL_SCANCODE_F2);
        } else {
            s.option(id);
        }

        return s.redraw("Skin shortcut");
    }

    Route search(int direction = 0) {
        if (!editor.open() && !input.panel() && input.focus.accepts(event, input.returnedAt) &&
            s.managementAvailable() && s.search.begin(window, *skin, direction)) {
            input.repeat = {};
            input.movement = SDL_SCANCODE_UNKNOWN;
            input.wheel = {};
            s.cancelCourse();
            s.clearProblem();
            return s.redraw("Chart search");
        }
        return Route::Handled;
    }

    Route shortcutClick(int id) {
        if (id == 30 || std::abs(id) == 12) {
            return search(id == 30 ? 0 : id / 12);
        }
        if (std::abs(id) == 13 || std::abs(id) == 400) {
            return selectionShortcut(std::abs(id));
        }

        if (id == 14 || id == -14) {
            if (!idle()) {
                return Route::Handled;
            }

            skin->save();
            *manage = Manage::Skins;
            return Route::Quit;
        }

        if ((id == 79 || id == -79) &&
            (input.panel() || !input.focus.accepts(event, input.returnedAt))) {
            return Route::Handled;
        }

        return Route::Pass;
    }

    Route click() {
        skin->pointer = skinPointer(window, *skin, event.button.x, event.button.y);
        if (!skin->pointer) {
            return Route::Handled;
        }

        const auto row = skin->highlighted();
        int id = skin->click(skin->pointer->x, skin->pointer->y,
                             event.button.button == SDL_BUTTON_RIGHT);
        if (id >= 10017 && id <= 10019) {
            if (input.focus.accepts(event, input.returnedAt)) {
                input.drag.begin(editor, *skin->pointer, skin->items(), id - 10000);
            }
            return Route::Handled;
        }
        if (auto result = shortcutClick(id); result != Route::Pass) {
            return result;
        }

        if (const auto request = Confirmation::songButton(id)) {
            if (!input.focus.accepts(event, input.returnedAt) || input.panel() ||
                !s.managementAvailable() || !row || row != skin->highlighted()) {
                return Route::Handled;
            }

            input.movement = SDL_SCANCODE_UNKNOWN;
            return s.open(*request);
        }

        if (id == Selection::OpenBar || id == Selection::CloseBar) {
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
        if (input.panel() &&
            (joystick || event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP ||
             event.type == SDL_EVENT_MOUSE_BUTTON_DOWN)) {
            int id = panelEvent(input.panel(), action);
            if (down && id) {
                if (std::abs(id) == 59) {
                    input.repeat.press(source, id < 0 ? -1 : 1, SDL_GetTicks());
                }
                s.option(id);
                return s.redraw("Options");
            }
            return Route::Handled;
        }

        if (skin && !editor.open() && down &&
            (action == Key6 ||
             (!joystick && event.key.scancode == SDL_SCANCODE_4 && !event.key.repeat))) {
            s.cycleReplay();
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
            if ((!event.key.windowID || event.key.windowID == SDL_GetWindowID(window)) &&
                normalize(event.key.scancode) == input.movement) {
                input.movement = SDL_SCANCODE_UNKNOWN;
            }
            return Route::Handled;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            input.settling = false;
            input.repeat = {};
            input.movement = SDL_SCANCODE_UNKNOWN;
            input.wheel = {};
            if (input.panel()) {
                s.cue(audio::PanelClose);
                input.modifiers[0] = input.modifiers[1] = 0;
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
        input.repeat = {};
        bool captured = editor.capturing();
        editor.press(code, event.common.timestamp);
        input.settling = false;
        input.wheel = {};
        if (!editor.open()) {
            s.showPanel();
        }

        if (!joystick && editor.open() && (code == SDL_SCANCODE_UP || code == SDL_SCANCODE_DOWN) &&
            !captured) {
            input.movement = code;
        }
    }

    Route keyDown() {
        if (!skin || (event.key.windowID && event.key.windowID != SDL_GetWindowID(window))) {
            return Route::Handled;
        }

        auto code = normalize(event.key.scancode);
        if (event.key.repeat && !editor.open()) {
            return Route::Handled;
        }

        if (event.key.repeat &&
            (input.movement == SDL_SCANCODE_UNKNOWN || input.movement != code)) {
            return Route::Handled;
        }

        input.movement = SDL_SCANCODE_UNKNOWN;
        if (code == SDL_SCANCODE_F3 && !editor.open() &&
            std::ranges::find(keys, code) == keys.end()) {
            return search();
        }
        if ((code == SDL_SCANCODE_F6 || code == SDL_SCANCODE_F4) && idle() &&
            std::ranges::find(keys, code) == std::end(keys)) {
            skin->save();
            *manage = code == SDL_SCANCODE_F6 ? Manage::Library : Manage::Skins;
            return Route::Quit;
        }

        return shortcut(code);
    }

    Route shortcut(SDL_Scancode code) {
        if (editor.open() || code == SDL_SCANCODE_F2) {
            settingsKey(code);
        } else if (action < 0 && s.rivalShortcut(code, event.key.mod & SDL_KMOD_SHIFT)) {
            return s.redraw("Refresh window surface");
        } else if (code == keys[Up] || code == keys[Down]) {
            s.clearProblem();
            if (!analog) {
                input.repeat.press(source, code == keys[Down] ? 1 : -1, SDL_GetTicks());
            }
            s.move(code == keys[Down] ? 1 : -1);
        } else if (code == keys[Open]) {
            return s.open({.action = confirmation, .joystick = joystick});
        } else if (code == keys[Parent]) {
            s.back();
        } else {
            return Route::Handled;
        }
        return s.redraw("Refresh window surface");
    }

    Route queryInput() {
        return s.queryInput(event, joystick);
    }

    Route route() {
        if (resetHeld && event.type == SDL_EVENT_WINDOW_FOCUS_GAINED &&
            event.window.windowID == input.focus.window) {
            input.inherited.reset();
        }

        if (input.inherited.ignore(event)) {
            return Route::Handled;
        }

        input.drag.observe(event.type, editor);
        input.focus.observe(event);
        if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST && !input.focus.active) {
            s.cancelCourse();
        }
        if (skin && editor.screen.event(event, input.focus.accepts(event, input.returnedAt),
                                        editor.open(), editor.active.display)) {
            editor.checkTrial();
            skin->pointer.reset();
            return s.redraw("Refresh display");
        }

        for (auto step : {&WindowInput::queryInput, &WindowInput::buttons, &WindowInput::pointer,
                          &WindowInput::navigate}) {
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
    return WindowInput{*this, event, controls, editor, skin, window, manage, root != nullptr}
        .route();
}
