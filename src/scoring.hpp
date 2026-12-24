#pragma once
#include "chart_rules.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace scoring {
enum class Grade { PG, Great, Good, Bad, Miss, Empty };
enum class Gauge { Assist, Easy, Normal, Hard, ExHard, Hazard };
enum class Shift { None, Continue, Survival, Best, Under };
enum class Lamp {
    Failed,
    LightAssistEasy,
    Easy,
    Normal,
    Hard,
    ExHard,
    FullCombo,
    Perfect,
    Max,
    AssistEasy // Appended to preserve persisted lamp IDs.
};

struct CourseGauge {
    enum Profile { Seven, Five, Nine, Keyboard, LR2 } profile = Seven;

    float initial = 100;
    int index = 0;
    Grade limit = Grade::Good;
};

struct Rules {
    double total;
    int rank = 100;
    Gauge selected = Gauge::Normal;
    Shift shift = Shift::None;
    Gauge bottom = Gauge::Assist;
    bool custom = false;
    int assistLevel = 0;
    std::optional<CourseGauge> course = {};
};

struct Note {
    int lane;
    int64_t startUs;
    std::optional<int64_t> endUs = {};
    bms::Hold type = bms::Hold::LN;
};

// Judgment timestamps are relative to song start.
struct Edge {
    int lane;
    int64_t timeUs;
    bool down = true;
    int direction = 1;
};

struct Outcome {
    std::size_t note;
    int64_t timeUs, offsetUs;
    Grade grade;
    int combo, ex;
    std::array<float, 6> levels;
    Gauge active;
    bool tail = false;
    bool operator==(const Outcome &) const = default;
};

struct Tick {
    int64_t timeUs;
    std::array<float, 6> levels;
    Gauge active;
    size_t judgments; // Trace size when this gauge update was applied.
};

struct Result {
    std::vector<Outcome> trace;
    bool stopped = false;
    Lamp lamp = Lamp::Failed;
    std::vector<Tick> ticks;
};

// Borrows ordered notes for the session. Feed ordered alternating edges
// before committing silent deadlines through their timestamp. Live scratch
// input reports aggregate pressure with the attacking direction.
class Live {
    struct State;
    std::unique_ptr<State> state;

public:
    Live(std::span<const Note>, Rules);
    ~Live();
    void advance(int64_t);
    void mine(int64_t timeUs, double damage);
    void input(Edge, bool otherHeld = false);
    bool holdingScratch() const;
    std::optional<size_t> passing(int lane) const;
    bool gaining(int lane) const;
    std::optional<size_t> heldNote(int lane) const;
    // Only the settled prefix has a final active gauge.
    size_t settled() const;
    const Result &result() const;
};

// All times are song microseconds. Invalid traces throw std::invalid_argument.
Result evaluate(std::span<const Note>, std::span<const Edge>, Rules);
} // namespace scoring
