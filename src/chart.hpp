#pragma once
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
  bool operator==(const Note &) const = default;
};

struct Chart {
  bool playerWarning = false;
  std::vector<uint32_t> choices;
  std::map<int, std::string> wav;
  std::vector<Note> notes;
  bool operator==(const Chart &) const = default;
};

enum class Mode { Normal, Mirror, Random };
// Destination indexed by source. Lane 7 is scratch.
using Mapping = std::array<int, 8>;
Chart parse(std::string_view text, uint32_t branchSeed);
Chart load(const std::filesystem::path &path, uint32_t branchSeed);
Mapping layout(Mode mode, uint32_t laneSeed);
// Retain chronological order and source order within chords.
std::vector<Note> place(const Chart &chart, const Mapping &mapping);
} // namespace bms
