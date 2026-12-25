#pragma once
#include "chart.hpp"
#include "score_target.hpp"
#include <filesystem>
#include <span>
#include <string>

namespace skins {
struct Set;
}

namespace history {
struct Match;
class Matches;
} // namespace history

namespace course {
struct Run;
}

namespace audio {
struct Sounds;
}

namespace settings {
struct Options;
class Editor;
} // namespace settings
struct SDL_Window;

namespace play {
class ScoreSaves;
enum class Destination { Selection, Quit, HistoryFull };

// References, pointers and the lineup are borrowed until run returns.
struct SessionRequest {
    ScoreSaves &scores;
    SDL_Window *selection;
    const std::filesystem::path &path;
    const std::filesystem::path &root;
    const bms::Source &source;
    const std::string &chartId;
    const settings::Options &options;
    uint64_t returnedAt;
    settings::Editor *editor = nullptr;
    int confirmation = -1;
    bool pointer = false;
    bool pad = false;
    std::string tableLabel;
    audio::Sounds *sounds = nullptr;
    int slot = -1;
    course::Run *run = nullptr;
    std::span<const history::Match> lineup;
    history::Matches *writes = nullptr;
    ScoreTarget target;
    const skins::Set *configured = nullptr;
};

Destination run(SessionRequest);
} // namespace play
