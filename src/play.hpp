#pragma once
#include "chart.hpp"
#include "scoring.hpp"
#include <random>
#include <stdexcept>
namespace settings {
struct Options;
class Editor;
} // namespace settings
struct SDL_Window;
namespace play {
struct Cue {
  int64_t time;
  uint32_t id;
  bool operator==(const Cue &) const = default;
};
using Frame = std::array<std::optional<Cue>, 3>;
struct UnsupportedRules : std::runtime_error {
  using std::runtime_error::runtime_error;
};
struct Timeline {
  const bms::ChartRules rules;
  std::vector<scoring::Note> notes;
  std::map<uint32_t, std::string> images;
  std::array<std::vector<Cue>, 3> tracks;
  int64_t finish = 0;
  explicit Timeline(const bms::Chart &);
  Frame at(int64_t now, std::optional<int64_t> miss) const;
};
bms::Mapping reroll(bms::Mapping, std::mt19937 &);
void run(SDL_Window *selection, const std::filesystem::path &,
         const std::filesystem::path &, const bms::Source &,
         const std::string &, const settings::Options &,
         settings::Editor * = nullptr);
} // namespace play
