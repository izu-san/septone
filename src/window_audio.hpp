#pragma once
#include "device.hpp"
#include "preview_worker.hpp"
#include "settings.hpp"
#include "sounds.hpp"
#include <optional>

class WindowAudio {
    settings::Editor &editor;
    // Output borrows sounds and must stop before the mixer is destroyed.
    audio::Sounds sounds;
    std::optional<audio::Output<audio::Sounds>> output;
    audio::PreviewWorker worker;
    audio::PreviewCursor cursor;
    void install(audio::Audition);
    bool inAudio = false, discoveryFailed = false;
    unsigned observedRate{}, observedGraph{};
    uint64_t observedQuantum{};
    void openOutput();
    void discoverSinks();

public:
    explicit WindowAudio(settings::Editor &editor) : editor(editor) {
    }

    WindowAudio(const WindowAudio &) = delete;
    WindowAudio &operator=(const WindowAudio &) = delete;
    void selectionMusic(const char *root);
    bool monitor();

    void highlight(const std::filesystem::path &path = {}, std::string_view identity = {});

    void volume() {
        sounds.music = editor.active.music;
        sounds.keys = editor.active.keysound;
        sounds.effectsLevel = editor.active.effects;
        sounds.normalize = editor.active.normalizeCharts;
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
