#pragma once
#include "device.hpp"
#include "settings.hpp"
#include "sounds.hpp"
#include <optional>

class WindowAudio {
    settings::Editor &editor;
    // Output borrows sounds and must stop before the mixer is destroyed.
    audio::Sounds sounds;
    std::optional<audio::Output<audio::Sounds>> output;
    bool inAudio = false, discoveryFailed = false;
    void openOutput();
    void discoverSinks();

public:
    explicit WindowAudio(settings::Editor &editor) : editor(editor) {
    }

    WindowAudio(const WindowAudio &) = delete;
    WindowAudio &operator=(const WindowAudio &) = delete;
    void selectionMusic(const char *root);
    bool monitor();

    void volume() {
        sounds.master = editor.active.volume;
    }

    void play(audio::Sound cue) {
        sounds.play(cue);
    }

    audio::Sounds *connected() {
        return output ? &sounds : nullptr;
    }
};

bool reportAudio(settings::Editor &, const audio::OutputSnapshot &, audio::Health,
                 bool discoveryFailed);
