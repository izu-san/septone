#pragma once
#include "window.hpp"
#include "window_audio.hpp"
#include "course.hpp"
#include "launch.hpp"
#include "menu.hpp"
#include "menu_records.hpp"
#include "preview_renderer.hpp"
#include "rival_menu.hpp"
#include <optional>

struct WindowPlay;
enum class Route { Pass, Handled, Quit, Failed };

struct Confirmation {
    int action = settings::Open;
    int slot = -1;
    bool joystick = false;

    bool manualPlay() const {
        return action != settings::Key5 && action != settings::Key7 && slot < 0;
    }
};

// Main-thread state. The caller keeps the window, preview, editor and selection alive.
struct SelectionWindow {
    play::ScoreSaves &scores;
    SDL_Window *window;
    Selection *skin;
    const char *root;
    Manage *manage;
    const skins::Set *configured;
    std::optional<PreviewRenderer> &preview;
    settings::Editor &editor;
    WindowAudio music{editor};
    course::Entry grade;
    std::optional<course::Run> pendingCourse;
    std::optional<rivals::Menu> opponents;
    MenuRecords records;
    std::string problem;
    settings::MenuRepeat repeat;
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

    void move(int step);
    void showPanel();
    void option(int id, int step = 1);
    bool refresh();
    Route redraw(const char *operation);
    Route route(SDL_Event event);
    Route open(Confirmation request);
    bool prepareCourse(const std::string &data, Confirmation request);
    bool launchCourse(const WindowPlay &, const std::string &data);
    bool launchSong(const WindowPlay &, Confirmation request);
    bool launchPlay(Confirmation request, bool courseReady, const std::string &data);
    Route restore();
    bool animate(Uint64 now);
    Route wait(SDL_Event &, Uint64 &lastDraw, Uint64 &lastSkin);
    int loop();
    int run();
};
