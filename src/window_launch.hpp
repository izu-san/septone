#pragma once
#include "window.hpp"
#include "window_audio.hpp"
#include "course.hpp"
#include "menu_records.hpp"
#include "replay.hpp"
#include "rival_menu.hpp"
#include <optional>

struct WindowPlay;

struct Confirmation {
    int action = settings::Open;
    int slot = -1;
    bool joystick = false;
    bool pointer = false;

    static std::optional<Confirmation> songButton(int event) {
        const int id = event < 0 && event >= -318 ? -event : event;
        const int slot = replay::button(id);
        if (id != 15 && id != 16 && slot < 0) {
            return {};
        }

        return Confirmation{.action = id == 15   ? settings::Key1
                                      : id == 16 ? settings::Key5
                                                 : -1,
                            .slot = slot,
                            .pointer = true};
    }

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

    struct CourseStart {
        std::string version;
        settings::Options options;
        bool joystick;
    };

    std::optional<CourseStart> intent;
    bool monitorAudio();
    void prepareCourse(const std::string &data, Confirmation request, const std::string &version);
    std::optional<course::Plan> takeCourse(const std::string &version, bool available);
    bool settleCourse(bool quit);
    bool launchPlay(const WindowPlay &, Confirmation request, std::optional<course::Plan> plan);

private:
    bool launchCourse(const WindowPlay &, course::Plan plan);
    bool launchSong(const WindowPlay &, Confirmation request);
};
