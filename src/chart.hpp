#pragma once
#include "play_options.hpp"
#include "chart_rules.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace bms {
struct Position {
    uint32_t measure, numerator, denominator;
    bool operator==(const Position &) const = default;
};

struct Note {
    Position start;
    int lane, sound;
    std::optional<Position> end;
    int release = 0;
    Hold type = Hold::LN;
    bool operator==(const Note &) const = default;
};

// The note index survives placement. No index means background audio.
// Chart timestamps are relative to song start.
struct SoundEvent {
    int channel;
    std::optional<std::size_t> note;
    bool release;
    int64_t timeUs, offsetUs;
    std::optional<int64_t> durationUs; // Absent means play to EOF.
    bool operator==(const SoundEvent &) const = default;
};

struct BmsonInfo {
    uint32_t resolution;
    bool implicitLines;
    std::vector<int64_t> linesUs;
    bool operator==(const BmsonInfo &) const = default;
};

struct Picture {
    int64_t timeUs;
    int track;
    uint32_t id;
    bool operator==(const Picture &) const = default;
};

struct Tempo {
    int64_t timeUs;
    double bpm; // Zero during a STOP.
    bool operator==(const Tempo &) const = default;
};

struct LaneEvent {
    int64_t timeUs;
    int lane, sound;
    double damage; // Zero denotes a hidden assignment.
    bool operator==(const LaneEvent &) const = default;
};

struct ScrollRate {
    int64_t timeUs;
    double multiplier;
    bool operator==(const ScrollRate &) const = default;
};

struct NoteTime {
    int64_t startUs;
    std::optional<int64_t> endUs;
    bool operator==(const NoteTime &) const = default;
};

struct Chart {
    // Song time (us) to shuffle time (ms) where rounded playback differs.
    std::map<int64_t, int64_t> shuffleMillis;
    std::vector<LaneEvent> events;
    std::vector<ScrollRate> rates;
    void validateEvents();
    std::vector<Tempo> tempo;
    ChartRules rules;
    std::vector<NoteTime> times;
    std::map<uint32_t, std::string> images;
    std::vector<Picture> visuals;
    std::optional<BmsonInfo> bmson;
    std::vector<SoundEvent> timed;
    std::string preview, stageFile, title, subtitle, artist, subartist, genre;
    int level{}, difficulty{};
    bool playerWarning = false;
    std::vector<uint32_t> choices;
    std::map<int, std::string> wav;
    std::vector<Note> notes;
    bool operator==(const Chart &) const = default;
};

// Destination indexed by source. Lane 7 is scratch.
using Mapping = std::array<int, 8>;
Chart parse(std::string_view text, uint32_t branchSeed, bool playback = false,
            Hold fallback = Hold::LN);
Chart parseBmson(std::string_view text, Hold fallback = Hold::LN);

struct Source {
    std::string bytes;
    bool bmson;
    Chart decode(uint32_t branchSeed, bool playback, Hold fallback = Hold::LN) const;
};

Source source(const std::filesystem::path &);
Chart load(const std::filesystem::path &path, uint32_t branchSeed, bool playback = false);
Mapping layout(Mode mode, uint32_t laneSeed);
// Retain chronological order and source order within chords.
std::vector<Note> place(const Chart &chart, const Mapping &mapping);
} // namespace bms
