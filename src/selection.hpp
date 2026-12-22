#pragma once
#include "text.hpp"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct Element {
  std::string id;
  float x, y, w, h;
  std::string text, path;
  float sx, sy, sw, sh;
  bool selected;
  TextStyle style;
};

struct ConfirmedChart {
  std::filesystem::path path;
  std::string digest;
};

// Owned and evaluated on the main thread. Items live until the next move.
class Selection {
public:
  explicit Selection(const std::filesystem::path &entry,
                     const std::filesystem::path &tables = {});
  ~Selection();
  // A script failure is terminal. Discard the preview if move throws.
  void move(int step);
  void panel(int number, int mode, int duration, bool sudden, bool lifted,
             bool bga);
  void open();
  void back();
  void save() const;
  const auto &highlighted() const { return row; }
  const auto &confirmed() const { return selectedChart; }
  bool visible(const std::string &id) const;
  const auto &items() const { return elements; }
  const auto &title() const { return current; }
  float width() const { return w; }
  float height() const { return h; }

private:
  void update(int step, const char *action, int panel = 0, int mode = 0,
              int duration = 0, bool sudden = false, bool lifted = false,
              bool bga = false);
  struct Script;
  std::unique_ptr<Script> script;
  std::vector<Element> elements;
  std::string current, cursor;
  std::filesystem::path cursorFile;
  std::optional<ConfirmedChart> selectedChart, row;
  float w, h;
};
