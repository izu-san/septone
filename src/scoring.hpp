#pragma once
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
  Max
};
struct Rules {
  double total;
  int rank = 100;
  Gauge selected = Gauge::Normal;
  Shift shift = Shift::None;
  Gauge bottom = Gauge::Assist;
  bool custom = false;
};
struct Note {
  int lane;
  int64_t start;
  std::optional<int64_t> end = {};
};
struct Edge {
  int lane;
  int64_t time;
  bool down = true;
};
struct Outcome {
  std::size_t note;
  int64_t time, offset;
  Grade grade;
  int combo, ex;
  std::array<float, 6> levels;
  Gauge active;
  bool operator==(const Outcome &) const = default;
};
struct Result {
  std::vector<Outcome> trace;
  bool stopped = false;
  Lamp lamp = Lamp::Failed;
};
// Borrows ordered notes for the session. Feed ordered alternating edges
// before committing silent deadlines through their timestamp. Live scratch
// reversals may press again while down only outside a pending LN.
class Live {
  struct State;
  std::unique_ptr<State> state;

public:
  Live(std::span<const Note>, Rules);
  ~Live();
  void advance(int64_t);
  void input(Edge);
  bool holdingScratch() const;
  std::optional<size_t> heldNote(int lane) const;
  const Result &result() const;
};
// All times are song microseconds. Invalid traces throw std::invalid_argument.
Result evaluate(std::span<const Note>, std::span<const Edge>, Rules);
} // namespace scoring
