#pragma once
#include "audition.hpp"
#include <random>

namespace audio {
enum Sound {
    Silence,
    Select,
    Clear,
    Fail,
    Close,
    Decide,
    Ready,
    Stop,
    Scratch,
    FolderOpen,
    FolderClose,
    PanelOpen,
    PanelClose,
    Change,
    Count
};

struct Sounds {
    // Load offline. Replace on the main thread with the output loop locked.
    std::array<std::vector<float>, Count> pcm;
    bool loopResult = false;
    unsigned volume = 50;
    std::atomic<unsigned> master{100}, music{100}, keys{100}, effectsLevel{100};
    std::atomic<bool> normalize{};
    Audition audition;
    void replace(Sounds &fresh, bool continuous) noexcept;
    bool load(const std::filesystem::path &root, std::mt19937 &);
    void play(Sound) noexcept;
    void mix(std::span<float>, int64_t);

private:
    // A playing transition can finish from its original bank after a shuffle.
    std::array<std::vector<float>, 3> tails;
    // One producer. The low byte holds the foreground cue and the high
    // bits distinguish repeated starts. Effects cannot crowd out transitions.
    std::atomic<unsigned> requested{};
    std::array<std::atomic<bool>, 3> shots{};

    struct Event {
        unsigned revision;
        Sound cue;
    };

    Ring<Event> menu;
    // Callback only while running.
    unsigned current = 0;

    struct Voice {
        Sound cue = Silence;
        size_t offset = 0;
        bool loop = false, tail = false;
    };

    Voice foreground;
    std::array<Voice, 3> transitions{};
    std::array<Voice, 32> effects{};
};
} // namespace audio
