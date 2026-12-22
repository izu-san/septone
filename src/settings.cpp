#include "settings.hpp"
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <unistd.h>

namespace settings {
namespace fs = std::filesystem;
namespace {
constexpr int select = SelectionContext, decide = DecideContext,
              game = GameContext, result = ResultContext;
struct Field {
  const char *name;
  int contexts;
};
constexpr Field fields[] = {{"Move up", select},
                            {"Move down", select},
                            {"Open / Start", select | decide},
                            {"Parent folder", select},
                            {"Score history", select},
                            {"Cycle layout shortcut", decide},
                            {"Leave song", decide | game | result},
                            {"Key 1", game},
                            {"Key 2", game},
                            {"Key 3", game},
                            {"Key 4", game},
                            {"Key 5", game},
                            {"Key 6", game},
                            {"Key 7", game},
                            {"Scratch", game},
                            {"Toggle BGA", game},
                            {"Retry song", game | result},
                            {"Reroll random lanes", game | result},
                            {"Retry score save", result},
                            {"Scratch 2", game},
                            {"Master volume", 0},
                            {"Show BGA", 0}};
static_assert(std::size(fields) == ShowBga + 1);
constexpr int selectionItems[] = {Up, Down, Open, Parent, History};
constexpr int playItems[] = {Key1, Key2, Key3, Key4, Key5, Key6, Key7, Scratch};
constexpr int commands[] = {Layout, Leave, Bga, Retry, Reroll, Save};
constexpr int media[] = {Volume, ShowBga};
constexpr Category groups[] = {{"Song selection", selectionItems},
                               {"Play keys", playItems},
                               {"Commands", commands},
                               {"Audio & video", media}};
constexpr int padItems[] = {Key1, Key2, Key3,    Key4,         Key5,
                            Key6, Key7, Scratch, SecondScratch};
constexpr Category padGroups[] = {
    groups[0], {"Play keys", padItems}, groups[2]};
std::string name(SDL_Scancode code) {
  if (code >= SDL_SCANCODE_A && code <= SDL_SCANCODE_Z)
    return std::string(1, 'A' + code - SDL_SCANCODE_A);
  if (code >= SDL_SCANCODE_1 && code <= SDL_SCANCODE_0)
    return std::to_string((code - SDL_SCANCODE_1 + 1) % 10);
  switch (code) {
  case SDL_SCANCODE_UP:
    return "Up";
  case SDL_SCANCODE_DOWN:
    return "Down";
  case SDL_SCANCODE_LEFT:
    return "Left";
  case SDL_SCANCODE_RIGHT:
    return "Right";
  case SDL_SCANCODE_RETURN:
    return "Enter";
  case SDL_SCANCODE_ESCAPE:
    return "Esc";
  case SDL_SCANCODE_BACKSPACE:
    return "Bksp";
  case SDL_SCANCODE_SPACE:
    return "Space";
  default:
    return {};
  }
}
Options read(const fs::path &file) {
  if (file.empty())
    throw std::runtime_error("No configuration directory");
  auto status = fs::symlink_status(file);
  if (status.type() == fs::file_type::not_found)
    return {};
  if (!fs::is_regular_file(status))
    throw std::runtime_error("Expected a regular profile");
  std::ifstream input(file);
  char bytes[513];
  input.read(bytes, sizeof bytes);
  if (!input.eof() || input.bad())
    throw std::runtime_error("Cannot read settings");
  auto raw = std::string_view(bytes, input.gcount());
  if (raw.find_first_not_of("0123456789abcdef \t\n\r\v\f") !=
      std::string_view::npos)
    throw std::runtime_error("Expected decimal fields");
  std::istringstream in(std::string(bytes, input.gcount()));
  in.imbue(std::locale::classic());
  Options o;
  int version;
  if (!(in >> version) || (version != 1 && version != 2))
    throw std::runtime_error("Unknown settings version");
  for (auto &k : o.keys) {
    int value;
    if (!(in >> value) || value < 0 || value >= SDL_SCANCODE_COUNT)
      throw std::runtime_error("Invalid scancode");
    k = static_cast<SDL_Scancode>(value);
  }
  int reserved;
  if (!(in >> reserved >> o.visible >> o.volume) || reserved < 0 ||
      reserved > 2)
    throw std::runtime_error("Invalid settings");
  if (version == 2) {
    if (!std::isspace(in.peek()) || !(in >> o.pad.guid))
      throw std::runtime_error("Missing device");
    for (auto &b : o.pad.buttons)
      if (!(in >> b))
        throw std::runtime_error("Missing button");
  }
  if (!(in >> std::ws).eof() || !o.error().empty())
    throw std::runtime_error("Invalid settings");
  return o;
}
} // namespace
std::span<const Category> categories(bool controller) {
  if (controller)
    return padGroups;
  return groups;
}
int Pad::action(int button, Context context) const {
  for (int i = 0; i <= SecondScratch; i++)
    if (button && buttons[i] == button && (fields[i].contexts & context))
      return i;
  return -1;
}
const char *caption(int item) { return fields[item].name; }
SDL_Scancode normalize(SDL_Scancode code) {
  return code == SDL_SCANCODE_KP_ENTER ? SDL_SCANCODE_RETURN : code;
}
std::string Options::error() const {
  if (!pad.guid.empty() &&
      (pad.guid.size() != 32 ||
       pad.guid.find_first_not_of("0123456789abcdef") != std::string::npos ||
       pad.guid == std::string(32, '0')))
    return "Invalid device";
  for (int i = 0; i <= SecondScratch; i++) {
    int b = pad.buttons[i];
    if (!b)
      continue;
    if (pad.guid.empty() || b < 1 || b > 256)
      return "Invalid button";
    for (int j = 0; j < i; j++)
      if (pad.buttons[j] == b && (fields[i].contexts & fields[j].contexts))
        return std::string("Button conflict - ") + caption(j) + " and " +
               caption(i);
  }
  if (volume < 0 || volume > 100 || volume % 10)
    return "Invalid volume";
  for (int i = 0; i < Count; ++i) {
    if (label(i).empty())
      return "Unsupported key";
    for (int j = 0; j < i; ++j)
      if (keys[i] == keys[j] && (fields[i].contexts & fields[j].contexts))
        return std::string("Conflict - ") + fields[j].name + " and " +
               fields[i].name;
  }
  return {};
}
std::string Options::label(int i) const { return name(keys.at(i)); }
std::string Options::lanes() const {
  std::string out;
  for (int i = Key1; i < Scratch; ++i)
    out += label(i) + " ";
  return out + "+ " + label(Scratch) + " scratch";
}
int Options::lane(SDL_Scancode code) const {
  for (int i = Key1; i <= Scratch; ++i)
    if (keys[i] == normalize(code))
      return i - Key1;
  return -1;
}
fs::path profile() {
  if (auto base = std::getenv("XDG_CONFIG_HOME");
      base && fs::path(base).is_absolute())
    return fs::path(base) / "septone/settings.conf";
  if (auto home = std::getenv("HOME"); home && fs::path(home).is_absolute())
    return fs::path(home) / ".config/septone/settings.conf";
  return {};
}
void save(const fs::path &file, const Options &o) {
  if (auto error = o.error(); !error.empty())
    throw std::runtime_error(error);
  read(file);
  if (fs::exists(file) && access(file.c_str(), W_OK) != 0)
    throw std::runtime_error("Read-only settings");
  fs::create_directories(file.parent_path());
  std::string data = o.pad.guid.empty() ? "1" : "2";
  for (auto k : o.keys)
    data += " " + std::to_string(k);
  data += " 0 " + std::to_string(o.visible) + " " + std::to_string(o.volume);
  if (!o.pad.guid.empty()) {
    data += " " + o.pad.guid;
    for (int b : o.pad.buttons)
      data += " " + std::to_string(b);
  }
  data += "\n";
  auto temp = file.string() + ".XXXXXX";
  int fd = mkstemp(temp.data());
  if (fd < 0)
    throw std::runtime_error("Cannot create settings");
  bool wrote = write(fd, data.data(), data.size()) == ssize_t(data.size()) &&
               fsync(fd) == 0;
  if (close(fd) != 0 || !wrote || rename(temp.c_str(), file.c_str()) != 0) {
    unlink(temp.c_str());
    throw std::runtime_error("Cannot commit settings");
  }
}
Editor::Editor(fs::path path) : file(std::move(path)) {
  try {
    active = read(file);
  } catch (const std::exception &) {
    warning = "Using defaults. Repair settings.conf and restart before saving.";
  }
}
void Editor::blur() {
  capture = false;
  message.clear();
}
void Editor::press(SDL_Scancode code) {
  code = normalize(code);
  message.clear();
  if (!draft) {
    if (code == SDL_SCANCODE_F2) {
      draft = active;
      pending = chosen;
      cache.clear();
      controller = false;
      for (auto &[_, device] : devices.connected) {
        device.button.clear();
        device.axis.clear();
      }
      section = row = 0;
    }
    return;
  }
  if (capture) {
    if (code == SDL_SCANCODE_F2)
      capture = false;
    else if (controller)
      return;
    else if (name(code).empty())
      message = "Unsupported key";
    else {
      draft->keys[selected()] = code;
      capture = false;
    }
    return;
  }
  auto sections = categories(controller);
  auto n = sections.size();
  switch (code) {
  case SDL_SCANCODE_ESCAPE:
    draft.reset();
    break;
  case SDL_SCANCODE_LEFT:
  case SDL_SCANCODE_RIGHT:
    section = (section + (code == SDL_SCANCODE_LEFT ? n - 1 : 1)) % n;
    row = 0;
    break;
  case SDL_SCANCODE_UP:
    if (!row) {
      section = (section + n - 1) % n;
      row = sections[section].items.size();
    }
    --row;
    break;
  case SDL_SCANCODE_DOWN:
    if (++row == sections[section].items.size()) {
      section = (section + 1) % n;
      row = 0;
    }
    break;
  case SDL_SCANCODE_F3:
    controller = !controller;
    section = row = 0;
    break;
  case SDL_SCANCODE_TAB:
    if (controller)
      cycle();
    break;
  case SDL_SCANCODE_DELETE:
    if (controller && current())
      draft->pad.buttons[selected()] = 0;
    break;
  case SDL_SCANCODE_F5:
    cache.clear();
    pending = 0;
    draft.emplace();
    break;
  case SDL_SCANCODE_RETURN:
    if (controller && !current())
      message = "Use Tab to choose a connected device.";
    else if (selected() == Volume)
      draft->volume = draft->volume ? draft->volume - 10 : 100;
    else if (selected() == ShowBga)
      draft->visible = !draft->visible;
    else
      capture = true;
    break;
  case SDL_SCANCODE_F10:
    if (!warning.empty() || !draft->error().empty())
      break;
    try {
      save(file, *draft);
      active = *draft;
      chosen = pending;
      draft.reset();
    } catch (const std::exception &) {
      message = "Save failed. Check profile permissions and disk space.";
    }
    break;
  default:
    break;
  }
}
std::string Editor::footer() const {
  if (!warning.empty())
    return "F2 Settings    " + warning;
  return "F2 Settings    " + active.label(Up) + "/" + active.label(Down) +
         " Move    " + active.label(Open) + " Open    " + active.label(Parent) +
         " Parent    " + active.label(History) + " History";
}
} // namespace settings
