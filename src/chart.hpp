#pragma once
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

struct PulsePoint {
    std::optional<double> bpm;
    std::optional<uint32_t> stop;
    int64_t timeUs = 0;
    bool operator==(const PulsePoint &) const = default;
};

// The note index survives placement. No index means background audio.
struct SoundEvent {
    uint32_t pulse;
    int channel;
    std::optional<std::size_t> note;
    bool release;
    int64_t timeUs, offsetUs;
    std::optional<int64_t> durationUs; // Absent means play to EOF.
    bool operator==(const SoundEvent &) const = default;
};

enum class VisualKind { Main, Layer, Poor };

struct Visual {
    uint32_t pulse, id;
    VisualKind kind;
    bool operator==(const Visual &) const = default;
};

struct PulseTimeline {
    uint32_t resolution;
    double initialBpm;
    bool implicitLines;
    std::vector<uint32_t> lines;
    std::map<uint32_t, PulsePoint> points;
    std::vector<SoundEvent> sounds;
    std::map<uint32_t, std::string> images;
    std::vector<Visual> visuals;
    bool operator==(const PulseTimeline &) const = default;
};

struct Picture {
    int64_t time;
    int track;
    uint32_t id;
    bool operator==(const Picture &) const = default;
};

struct Tempo {
    int64_t time;
    double bpm; // Zero during a STOP.
    bool operator==(const Tempo &) const = default;
};

struct LaneEvent {
    int64_t time;
    int lane, sound;
    double damage; // Zero denotes a hidden assignment.
    bool operator==(const LaneEvent &) const = default;
};

struct Chart {
    // Sparse differences from rounded playback time at shuffle boundaries.
    std::map<int64_t, int64_t> shuffleMillis;
    std::vector<LaneEvent> events;
    std::vector<std::pair<int64_t, double>> rates;
    void validateEvents();
    std::vector<Tempo> tempo;
    ChartRules rules;
    std::vector<std::pair<int64_t, std::optional<int64_t>>> times;
    std::map<uint32_t, std::string> images;
    std::vector<Picture> visuals;
    std::optional<PulseTimeline> pulses;
    std::vector<SoundEvent> timed; // Text playback only, pulse unused.
    std::string stageFile, title, subtitle, artist, subartist, genre;
    int level{}, difficulty{};
    bool playerWarning = false;
    std::vector<uint32_t> choices;
    std::map<int, std::string> wav;
    std::vector<Note> notes;
    bool operator==(const Chart &) const = default;
};

enum class Mode { Normal, Mirror, Random };
// Destination indexed by source. Lane 7 is scratch.
using Mapping = std::array<int, 8>;
Chart parse(std::string_view text, uint32_t branchSeed, bool playback = false,
            Hold fallback = Hold::LN);
Chart parseBmson(std::string_view text, Hold fallback = Hold::LN);

struct Source {
    std::string bytes;
    bool bmson;
    Chart decode(uint32_t branchSeed, bool playback,
                 Hold fallback = Hold::LN) const;
};

Source source(const std::filesystem::path &);
Chart load(const std::filesystem::path &path, uint32_t branchSeed,
           bool playback = false);
Mapping layout(Mode mode, uint32_t laneSeed);
// Retain chronological order and source order within chords.
std::vector<Note> place(const Chart &chart, const Mapping &mapping);
} // namespace bms
