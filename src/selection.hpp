#pragma once
#include "lane_view.hpp"
#include "text.hpp"
#include <array>
#include <chrono>
#include <cstdint>

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// Immutable after the render worker publishes its first frame. Microseconds.
struct SkinTiming {
  int64_t input{}, scene{}, fade{}, load{}, play{}, close{}, margin{};
};
struct SkinFrame {
  int64_t us{}, fade = -1, ready = -1, play = -1;
  int ex{}, combo{}, notes{}, maxCombo{}, gaugeType{};
  float gauge{};
  bool clear = false;
};
struct Element {
  std::string id;
  float x, y, w, h;
  std::string text, path;
  float sx, sy, sw, sh;
  bool selected;
  TextStyle style;
  int angle{}, center{}, blend{};
  bool filter{};
  SDL_FRect clip{};
  SDL_Color tint{255, 255, 255, 255}; // Independent of the optional row label.
  // Skin traces round the interpolated color. Vertex packing truncates it.
  std::optional<SDL_Color> vertex;
  SDL_FPoint pivot() const {
    int key = center >= 1 && center <= 9 ? center - 1 : 4;
    return {(key % 3) * .5f, 1.f - (key / 3) * .5f};
  }
};

// Negative best values indicate unavailable history. Zero is a real score.
struct ResultScores {
  int64_t ex = 0, bp = 0, bestEx = -1, bestBp = -1;
};

struct SongRecord {
  int lamp = 0;
  int64_t ex = -1, bp = -1, plays = 0, clears = 0;
  std::array<int64_t, 6> counts{};
};

struct ConfirmedChart {
  bool operator==(const ConfirmedChart &) const = default;
  std::filesystem::path path;
  std::string digest;
};

// Initialize a snapshot without evaluating intermediate folders at time zero.
struct SelectionStart {
  int64_t us{};
  unsigned folderDepth{};
  int64_t barMovedUs{};
};

// One owner thread per VM. Items live until the next evaluation.
class Selection {
public:
  explicit Selection(const std::filesystem::path &entry,
                     const std::filesystem::path &tables = {},
                     ResultScores = {}, SelectionStart = {});
  ~Selection();
  SkinTiming timing;
  SongRecord record;
  // A script failure is terminal. Discard the preview if move throws.
  void move(int step);
  enum class Navigation { None, Open, Back };
  void sample(SkinFrame, int panel = 0, settings::LaneView = {},
              bool visible = true, int step = 0,
              Navigation navigation = Navigation::None);
  static constexpr int OpenBar = 1, CloseBar = 2;
  int click(float x, float y, bool right = false);
  void panel(int number, const settings::LaneView &, bool bga);
  void open();
  void back();
  void save() const;
  const auto &highlighted() const { return row; }
  const auto &confirmed() const { return selectedChart; }
  bool visible(const std::string &id) const;
  bool folder() const { return directory; }

  const auto &items() const { return elements; }
  const auto &title() const { return current; }
  float width() const { return w; }
  float height() const { return h; }

private:
  void update(int step, const char *action, int panel = 0, float x = 0,
              float y = 0, bool right = false, bool sampled = false);
  SkinFrame frame;
  int activePanel{}, event{};
  settings::LaneView view;
  bool bga = true;
  struct Script;
  std::unique_ptr<Script> script;
  std::vector<Element> elements;
  std::string current, cursor;
  std::filesystem::path cursorFile;
  std::optional<ConfirmedChart> selectedChart, row;
  bool directory = false;
  float w, h;
  const std::chrono::steady_clock::time_point epoch =
      std::chrono::steady_clock::now();
};
