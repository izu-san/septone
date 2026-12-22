#include "settings.hpp"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <unistd.h>

namespace settings {
namespace fs = std::filesystem;
namespace {
constexpr int select = 1, decide = 2, game = 4, result = 8;
struct Field {
  const char *name;
  int contexts;
};
constexpr Field fields[] = {{"Up", select},
                            {"Down", select},
                            {"Open / Start", select | decide},
                            {"Parent", select},
                            {"History", select},
                            {"Cycle layout", decide},
                            {"Leave", decide | game | result},
                            {"Key 1", game},
                            {"Key 2", game},
                            {"Key 3", game},
                            {"Key 4", game},
                            {"Key 5", game},
                            {"Key 6", game},
                            {"Key 7", game},
                            {"Scratch", game},
                            {"Toggle BGA", game},
                            {"Retry", game | result},
                            {"Reroll", game | result},
                            {"Retry score save", result},
                            {"Initial layout", 0},
                            {"Show BGA", 0},
                            {"Volume", 0}};
static_assert(std::size(fields) == Count + 3);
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
  if (std::string_view(bytes, input.gcount())
          .find_first_not_of("0123456789 \t\n\r\v\f") != std::string_view::npos)
    throw std::runtime_error("Expected decimal fields");
  std::istringstream in(std::string(bytes, input.gcount()));
  in.imbue(std::locale::classic());
  Options o;
  int version;
  if (!(in >> version) || version != 1)
    throw std::runtime_error("Unknown settings version");
  for (auto &k : o.keys) {
    int value;
    if (!(in >> value) || value < 0 || value >= SDL_SCANCODE_COUNT)
      throw std::runtime_error("Invalid scancode");
    k = static_cast<SDL_Scancode>(value);
  }
  if (!(in >> o.mode >> o.visible >> o.volume) || !(in >> std::ws).eof() ||
      !o.error().empty())
    throw std::runtime_error("Invalid settings");
  return o;
}
} // namespace
SDL_Scancode normalize(SDL_Scancode code) {
  return code == SDL_SCANCODE_KP_ENTER ? SDL_SCANCODE_RETURN : code;
}
std::string Options::error() const {
  if (mode < 0 || mode > 2 || volume < 0 || volume > 100 || volume % 10)
    return "Invalid layout or volume";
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
  std::string data = "1";
  for (auto k : o.keys)
    data += " " + std::to_string(k);
  data += " " + std::to_string(o.mode) + " " + std::to_string(o.visible) + " " +
          std::to_string(o.volume) + "\n";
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
      row = 0;
    }
    return;
  }
  if (capture) {
    if (code == SDL_SCANCODE_F2)
      capture = false;
    else if (name(code).empty())
      message = "Unsupported key";
    else {
      draft->keys[row] = code;
      capture = false;
    }
    return;
  }
  constexpr int count = std::size(fields);
  switch (code) {
  case SDL_SCANCODE_ESCAPE:
    draft.reset();
    break;
  case SDL_SCANCODE_UP:
    row = (row + count - 1) % count;
    break;
  case SDL_SCANCODE_DOWN:
    row = (row + 1) % count;
    break;
  case SDL_SCANCODE_F5:
    draft.emplace();
    break;
  case SDL_SCANCODE_RETURN:
    if (row < Count)
      capture = true;
    else if (row == Count)
      draft->mode = (draft->mode + 1) % 3;
    else if (row == Count + 1)
      draft->visible = !draft->visible;
    else
      draft->volume = (draft->volume + 10) % 110;
    break;
  case SDL_SCANCODE_F10:
    if (!warning.empty() || !draft->error().empty())
      break;
    try {
      save(file, *draft);
      active = *draft;
      draft.reset();
    } catch (const std::exception &) {
      message = "Save failed. Check profile permissions and disk space.";
    }
    break;
  default:
    break;
  }
}
std::array<std::string, 4> Editor::lines() const {
  constexpr const char *modes[] = {"NORMAL", "MIRROR", "RANDOM"};
  std::string value;
  if (row < Count)
    value = draft->label(row);
  else if (row == Count)
    value = modes[draft->mode];
  else if (row == Count + 1)
    value = draft->visible ? "Yes" : "No";
  else
    value = std::to_string(draft->volume) + "%";
  return {std::to_string(row + 1) + " / " + std::to_string(std::size(fields)) +
              "     " + fields[row].name + "     [ " + value + " ]",
          capture ? "Press a US key (A-Z, 0-9, arrows, Enter, Esc, Space, "
                    "Bksp)   F2 abort"
                  : "Up/Down browse   Enter edit   F5 defaults   F10 apply   "
                    "Esc cancel",
          draft->error(), message.empty() ? warning : message};
}
std::string Editor::footer() const {
  if (open())
    return capture ? "F2 abort capture"
                   : "Use physical US keys. Changes take effect after Apply.";
  if (!warning.empty())
    return "F2 Settings    " + warning;
  return "F2 Settings    " + active.label(Up) + "/" + active.label(Down) +
         " Move    " + active.label(Open) + " Open    " + active.label(Parent) +
         " Parent    " + active.label(History) + " History";
}
} // namespace settings
