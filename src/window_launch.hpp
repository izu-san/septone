#pragma once
#include "window.hpp"
#include "window_audio.hpp"
#include "course.hpp"
#include "menu_records.hpp"
#include "rival_menu.hpp"
#include <optional>

struct WindowPlay;

struct Confirmation {
    int action = settings::Open;
    int slot = -1;
    bool joystick = false;

    bool manualPlay() const {
        return action != settings::Key5 && action != settings::Key7 && slot < 0;
    }
};

struct WindowLaunch {
    settings::Editor &editor;
    WindowAudio &music;
    course::Entry grade;
    std::optional<course::Run> pendingCourse;
    std::optional<rivals::Menu> opponents;
    MenuRecords records;
    std::string problem;

    bool prepareCourse(const std::string &data, Confirmation request);
    bool settleCourse(bool quit);
    bool launchPlay(const WindowPlay &, Confirmation request, bool courseReady,
                    const std::string &data);

private:
    bool launchCourse(const WindowPlay &, const std::string &data);
    bool launchSong(const WindowPlay &, Confirmation request);
};
