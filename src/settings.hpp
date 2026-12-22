#pragma once
#include <SDL3/SDL_scancode.h>
#include <array>
#include <filesystem>
#include <optional>
#include <span>
#include <string>

namespace settings {
enum Action {
  Up,
  Down,
  Open,
  Parent,
  History,
  Layout,
  Leave,
  Key1,
  Key2,
  Key3,
  Key4,
  Key5,
  Key6,
  Key7,
  Scratch,
  Bga,
  Retry,
  Reroll,
  Save,
  Count
};
SDL_Scancode normalize(SDL_Scancode);
struct Options {
  std::array<SDL_Scancode, Count> keys{
      SDL_SCANCODE_UP,        SDL_SCANCODE_DOWN, SDL_SCANCODE_RETURN,
      SDL_SCANCODE_BACKSPACE, SDL_SCANCODE_H,    SDL_SCANCODE_RIGHT,
      SDL_SCANCODE_ESCAPE,    SDL_SCANCODE_Z,    SDL_SCANCODE_S,
      SDL_SCANCODE_X,         SDL_SCANCODE_D,    SDL_SCANCODE_C,
      SDL_SCANCODE_F,         SDL_SCANCODE_V,    SDL_SCANCODE_A,
      SDL_SCANCODE_B,         SDL_SCANCODE_R,    SDL_SCANCODE_N,
      SDL_SCANCODE_S};
  bool operator==(const Options &) const = default;
  bool visible = true;
  int volume = 100;
  std::string error() const;
  std::string label(int) const;
  std::string lanes() const;
  int lane(SDL_Scancode) const;
};
std::filesystem::path profile();
void save(const std::filesystem::path &, const Options &);
// Display order is independent of the v1 binding slots.
enum Media { Volume = Count, ShowBga };
struct Category {
  const char *name;
  std::span<const int> items;
};
std::span<const Category> categories();
const char *caption(int item);
class Editor {
  std::filesystem::path file;
  std::optional<Options> draft;
  size_t section = 0, row = 0;
  bool capture = false;
  std::string message;

public:
  Options active;
  std::string warning;
  explicit Editor(std::filesystem::path);
  bool open() const { return draft.has_value(); }
  bool capturing() const { return capture; }
  void blur();
  void press(SDL_Scancode);
  size_t category() const { return section; }
  int selected() const { return categories()[section].items[row]; }
  const Options &values() const { return draft.value(); }
  const std::string &status() const {
    return message.empty() ? warning : message;
  }
  std::string footer() const;
};
} // namespace settings
