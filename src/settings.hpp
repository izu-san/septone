#pragma once
#include "turntable.hpp"
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_scancode.h>
#include <array>
#include <bitset>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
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
constexpr int SecondScratch = Count, Settings = Count + 1;
enum Context {
  SelectionContext = 1,
  DecideContext = 2,
  GameContext = 4,
  ResultContext = 8
};
struct Pad {
  std::string guid;
  // Zero is unbound. SDL button indices are zero-based.
  std::array<int, Settings + 1> buttons{};
  bool operator==(const Pad &) const = default;
  bool resultOnly(int action) const;
  bool extended() const {
    return buttons[Settings] || resultOnly(Retry) || resultOnly(Reroll);
  }
  int contexts(int action) const;
  int action(int button, Context) const;
};
struct InputFocus {
  SDL_WindowID window;
  bool active = false;
  bool accepts(const SDL_Event &event, Uint64 since) const {
    return active && event.common.timestamp >= since;
  }
  void observe(const SDL_Event &event) {
    if ((event.type == SDL_EVENT_WINDOW_FOCUS_LOST ||
         event.type == SDL_EVENT_WINDOW_FOCUS_GAINED) &&
        event.window.windowID == window)
      active = event.type == SDL_EVENT_WINDOW_FOCUS_GAINED;
  }
};
struct Device {
  std::string guid, name;
  std::unique_ptr<SDL_Joystick, decltype(&SDL_CloseJoystick)> handle{
      nullptr, SDL_CloseJoystick};
  void opened(Uint64 nowNs);
  Uint64 readyAt = 0; // SDL event time in nanoseconds.
  std::bitset<256> held, awaitingRelease;
  std::string button, axis;
};
// Owned and pumped by the main thread in both event loops.
struct Devices {
  std::map<SDL_JoystickID, Device> connected;
  std::set<std::string> ambiguous, disconnected;
  void add(SDL_JoystickID, std::string, std::string);
  void remove(SDL_JoystickID);
  SDL_JoystickID resolve(const std::string &, SDL_JoystickID) const;
};
struct Options {
  Pad pad;
  std::map<std::string, Calibration> calibrations;
  Calibration calibration() const {
    auto it = calibrations.find(pad.guid);
    return it == calibrations.end() ? Calibration{} : it->second;
  }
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
enum Media {
  Volume = Settings + 1,
  ShowBga,
  Axis,
  Direction,
  Travel,
  Noise,
  Stop
};
struct Category {
  const char *name;
  std::span<const int> items;
};
std::span<const Category> categories(bool controller = false);
const char *caption(int item);
class Editor {
  std::filesystem::path file;
  std::optional<Options> draft;
  size_t section = 0, row = 0;
  bool capture = false;
  std::string message;
  SDL_JoystickID chosen = 0, pending = 0;
  std::map<std::string, Pad> cache;
  void cycle();
  struct {
    Turntable motion;
    int lastDirection = 0;
  } preview;
  void calibrate();

public:
  Options active;
  Devices devices;
  bool controller = false;
  SDL_JoystickID current() const;
  int lastDirection() const { return preview.lastDirection; }
  bool acceptsAxis(const SDL_JoyAxisEvent &, bool focused) const;
  std::string monitor() const;
  std::string deviceName() const;
  bool padNavigation() const;
  SDL_Scancode selectionKey(const SDL_Event &, bool focused);
  // Positive press, negative release, zero for non-routing events.
  int joystick(const SDL_Event &, bool focused);
  std::string warning;
  explicit Editor(std::filesystem::path);
  bool open() const { return draft.has_value(); }
  bool dirty() const {
    return draft && (*draft != active || pending != chosen);
  }
  bool capturing() const { return capture; }
  void blur();
  void press(SDL_Scancode);
  size_t category() const { return section; }
  int selected() const { return categories(controller)[section].items[row]; }
  const Options &values() const { return draft.value(); }
  const std::string &status() const {
    return message.empty() ? warning : message;
  }
  std::string footer() const;
};
} // namespace settings
