#pragma once
#include "window_launch.hpp"
#include "frame.hpp"
#include "chart_query.hpp"
#include "launch.hpp"
#include "menu.hpp"
#include "level_drag.hpp"
#include "preview_renderer.hpp"
#include <optional>

enum class Route { Pass, Handled, Quit, Failed };

struct WindowControls {
    settings::MenuRepeat repeat;

    LevelDrag drag;
    unsigned modifiers[2]{};
    settings::Turntable wheel;
    SDL_Scancode movement = SDL_SCANCODE_UNKNOWN;
    launch::HeldKeys inherited;
    settings::InputFocus focus{};
    Uint64 returnedAt = 0;
    // Ignore the tail of the setup turn until the platter pauses.
    bool settling = false;
    bool monitorDirty = false;

    unsigned panel() const {
        return modifiers[0] | modifiers[1];
    }
};

// Main-thread coordinator. The caller keeps the window, preview, editor and selection alive.
class SelectionWindow {
    play::ScoreSaves &scores;
    SDL_Window *window;
    Selection *skin;
    const char *root;
    Manage *manage;
    const skins::Set *configured;
    std::optional<PreviewRenderer> &preview;
    settings::Editor &editor;
    WindowAudio music{editor};
    WindowLaunch launches{editor, music};
    prism::Notices notices(bool inactive) const;
    bool refresh();
    bool animate(Uint64 now);
    play::FramePacer pacer;
    Uint64 deadline{};
    bool draining{};
    Route drain(SDL_Event);
    bool schedule(bool inactive);
    bool drawSelection(bool inactive);
    Route wait(SDL_Event &, Uint64 &lastDraw);
    Route play(Confirmation request, std::optional<course::Plan> plan);
    Route pollCourse();
    int loop();

public:
    WindowControls controls;
    QueryEditor search;

    SelectionWindow(play::ScoreSaves &scores, SDL_Window *window, Selection *skin, const char *root,
                    Manage *manage, const skins::Set *configured,
                    std::optional<PreviewRenderer> &preview, settings::Editor &editor)
        : scores(scores), window(window), skin(skin), root(root), manage(manage),
          configured(configured), preview(preview), editor(editor) {
    }

    int run();
    Route route(SDL_Event event);
    Route queryInput(const SDL_Event &, bool joystick);
    Route restore();
    Route redraw(const char *operation);
    Route open(Confirmation request);
    bool managementAvailable() const;
    bool rivalShortcut(SDL_Scancode code, bool shift);
    void cycleReplay();
    void move(int step);
    void back();
    void showPanel();
    void option(int id, int step = 1);

    void cancelCourse() {
        launches.grade.clear();
    }

    void clearProblem() {
        launches.problem.clear();
    }

    void cue(audio::Sound sound) {
        music.play(sound);
    }
};
