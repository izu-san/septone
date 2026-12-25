#pragma once
#include <stdexcept>
#include <string>

namespace failure {
enum class Kind {
    Preparation,
    Replay,
    X11,
    AudioOutput,
    Rendering,
    Changed,
    Missing,
    UnsupportedMode
};

struct Error : std::runtime_error {
    Kind kind;

    Error(Kind cause, const std::string &message) : std::runtime_error(message), kind(cause) {
    }
};

inline Kind classify(const std::exception &error) {
    auto cause = dynamic_cast<const Error *>(&error);
    return cause ? cause->kind : Kind::Preparation;
}

inline constexpr auto audioRecovery = "Audio unavailable. F2   Audio   Reconnect.";

inline const char *guidance(const std::exception &error) {
    switch (classify(error)) {
    case Kind::Replay:
        return "Replay unavailable, incompatible or out of sync.";
    case Kind::X11:
        return "Start with X11 or XWayland enabled.";
    case Kind::AudioOutput:
        return audioRecovery;
    case Kind::Rendering:
        return "Check the play skin and its image files.";
    default:
        return "Check chart, skin and audio. See log for details.";
    }
}
} // namespace failure
