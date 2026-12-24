#include "launch.hpp"
#include "prism.hpp"
#include "score_saves.hpp"
#include "selection.hpp"
#include "window.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <unistd.h>
#include <xcb/xcb.h>

namespace launch {
namespace fs = std::filesystem;

namespace {
constexpr size_t limit = 4095;
constexpr std::array labels{"Selection skin", "Table snapshot", "Play skin root"};

bool printable(const std::string &s) {
    if (s.size() > limit || s.contains('\0')) {
        return false;
    }

    const char *p = s.c_str();
    while (*p) {
        auto start = p;
        auto cp = SDL_StepUTF8(&p, nullptr);
        if (cp < 32 || cp == 127 || (cp == SDL_INVALID_UNICODE_CODEPOINT && p - start != 3)) {
            return false;
        }
    }

    return true;
}

Paths defaults() {
    fs::path base;
    if (auto data = std::getenv("XDG_DATA_HOME"); data && fs::path(data).is_absolute()) {
        base = data;
    } else if (auto home = std::getenv("HOME"); home && fs::path(home).is_absolute()) {
        base = fs::path(home) / ".local/share";
    } else {
        return {};
    }

    base /= "septone";
    Paths paths{base / "skin/Luxe_Flat/music_select.luaskin", base / "tables/sp/tables.tsv",
                base / "skin"};
    for (auto &path : paths) {
        if (!printable(path)) {
            path.clear();
        }
    }

    return paths;
}

bool readable(const fs::path &file) {
    std::error_code ec;
    return fs::is_regular_file(file, ec) && access(file.c_str(), R_OK) == 0;
}
}

Profile read(const fs::path &file) {
    if (file.empty()) {
        throw std::runtime_error("No configuration directory");
    }

    auto status = fs::symlink_status(file);
    if (status.type() == fs::file_type::not_found) {
        return {};
    }

    if (!fs::is_regular_file(status)) {
        throw std::runtime_error("Expected a regular launch.conf");
    }

    std::ifstream in(file);
    char data[3 * (limit + 1) + 1];
    in.read(data, sizeof data);
    if (!in.eof() || in.bad()) {
        throw std::runtime_error("Cannot read launch.conf");
    }

    std::string_view rest(data, in.gcount());
    Paths paths;
    for (auto &path : paths) {
        auto end = rest.find('\n');
        if (end == rest.npos || !rest.starts_with('/')) {
            throw std::runtime_error("Expected an absolute path");
        }

        path = rest.substr(0, end);
        if (!printable(path)) {
            throw std::runtime_error("Invalid launch path");
        }

        rest.remove_prefix(end + 1);
    }

    if (!rest.empty()) {
        throw std::runtime_error("Extra launch fields");
    }

    return paths;
}

void save(const fs::path &file, const Profile &original, const Paths &paths) {
    std::string data;
    for (auto &path : paths) {
        if (!path.starts_with('/') || !printable(path)) {
            throw std::runtime_error("Invalid launch path");
        }

        data += path + "\n";
    }
    fs::create_directories(file.parent_path());
    auto temp = file.string() + ".XXXXXX";
    int fd = mkstemp(temp.data());
    if (fd < 0) {
        throw std::runtime_error("Cannot create launch profile");
    }

    bool wrote = write(fd, data.data(), data.size()) == ssize_t(data.size()) && fsync(fd) == 0;
    try {
        if (close(fd) != 0 || !wrote || read(file) != original ||
            (original && access(file.c_str(), W_OK) != 0) ||
            rename(temp.c_str(), file.c_str()) != 0) {
            throw std::runtime_error("Cannot commit launch profile");
        }
    } catch (...) {
        unlink(temp.c_str());
        throw;
    }
}

std::string missing(const Paths &paths) {
    for (size_t i = 0; i < paths.size(); ++i) {
        if (!paths[i].starts_with('/') || !printable(paths[i])) {
            return std::string(labels[i]) + " needs an absolute UTF-8 path.";
        }

        if (i < 2 && !readable(paths[i])) {
            return std::string(labels[i]) + " file is missing or unreadable.";
        }
    }

    for (auto entry : stages) {
        if (!readable(fs::path(paths[2]) / entry)) {
            return std::string("Missing or unreadable under play root: ") + entry;
        }
    }

    return {};
}

void HeldKeys::reset() {
    if (std::string_view(SDL_GetCurrentVideoDriver()) != "x11") {
        return;
    }
    // X11 may report the first repeat after focus as a fresh press.
    std::unique_ptr<xcb_connection_t, decltype(&xcb_disconnect)> connection(
        xcb_connect(nullptr, nullptr), xcb_disconnect);
    auto c = connection.get();
    std::unique_ptr<xcb_query_keymap_reply_t, decltype(&std::free)> state(
        xcb_query_keymap_reply(c, xcb_query_keymap(c), nullptr), std::free);
    if (!state) {
        throw std::runtime_error("Cannot check initial key state");
    }

    std::copy_n(state->keys, held.size(), held.begin());

    // Input can already be queued by the time the first frame is ready.
    // Keep releases to clear keys that were down during the snapshot.
    SDL_PumpEvents();
    SDL_FlushEvent(SDL_EVENT_KEY_DOWN);
    SDL_FlushEvent(SDL_EVENT_TEXT_INPUT);
    suppressText = false;
}

bool HeldKeys::ignore(const SDL_Event &event) {
    if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        held.fill(0);
        suppressText = false;
        return false;
    }

    if (event.type == SDL_EVENT_TEXT_INPUT) {
        return suppressText;
    }

    if (event.type != SDL_EVENT_KEY_DOWN && event.type != SDL_EVENT_KEY_UP) {
        return false;
    }

    auto raw = event.key.raw;
    bool inherited = raw < 256 && (held[raw / 8] & (1 << (raw % 8)));
    if (event.type == SDL_EVENT_KEY_DOWN) {
        suppressText = inherited;
    } else if (inherited) {
        held[raw / 8] &= ~(1 << (raw % 8));
        suppressText = false;
    }

    return inherited;
}

Action Setup::handle(const SDL_Event &e) {
    using enum Action;
    if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
        return Cancel;
    }

    if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST || e.type == SDL_EVENT_WINDOW_FOCUS_GAINED) {
        armed = SDL_SCANCODE_UNKNOWN;
        focused = e.type == SDL_EVENT_WINDOW_FOCUS_GAINED;
    }

    if (!focused) {
        return Wait;
    }

    if (skins) {
        if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && skins->press(e.key.scancode)) {
            skins.reset();
            error.clear();
        }

        return Wait;
    }

    if (library) {
        if (library->handle(e)) {
            library.reset();
            error = missing(paths);
        }

        return Wait;
    }

    auto &value = paths[row];
    if (e.type == SDL_EVENT_TEXT_INPUT) {
        auto next = value + e.text.text;
        if (printable(next)) {
            value = std::move(next);
            error.clear();
        } else {
            error = "Use a printable UTF-8 path up to 4095 bytes.";
        }
    }

    if (e.type != SDL_EVENT_KEY_DOWN && e.type != SDL_EVENT_KEY_UP) {
        return Wait;
    }

    auto key = e.key.scancode;
    if (e.key.repeat && key != SDL_SCANCODE_BACKSPACE) {
        return Wait;
    }

    if (e.type == SDL_EVENT_KEY_UP) {
        if (armed == SDL_SCANCODE_UNKNOWN || key != armed) {
            return Wait;
        }

        armed = SDL_SCANCODE_UNKNOWN;
        return !protection.empty() || key == SDL_SCANCODE_F10 ? Once : Submit;
    }

    switch (key) {
    case SDL_SCANCODE_F4:
        armed = SDL_SCANCODE_UNKNOWN;
        skins.emplace(skins::Set{paths}, skinFile);
        break;
    case SDL_SCANCODE_F6:
        armed = SDL_SCANCODE_UNKNOWN;
        library.emplace(paths[1]);
        break;
    case SDL_SCANCODE_ESCAPE:
        return Cancel;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_F10:
        armed = key;
        break;
    case SDL_SCANCODE_UP:
        row = (row + 2) % 3;
        break;
    case SDL_SCANCODE_TAB:
    case SDL_SCANCODE_DOWN:
        row = (row + 1) % 3;
        break;
    case SDL_SCANCODE_DELETE:
        value.clear();
        error.clear();
        break;
    case SDL_SCANCODE_BACKSPACE:
        if (!value.empty()) {
            auto end = value.c_str() + value.size();
            SDL_StepBackUTF8(value.c_str(), &end);
            value.resize(end - value.c_str());
            error.clear();
        }
        break;
    default:
        break;
    }

    return Wait;
}

void Setup::render(SDL_Surface *frame, TextRenderer &font) const {
    if (!frame || frame->w != 960 || frame->h != 540 || frame->format != SDL_PIXELFORMAT_XRGB8888) {
        throw std::invalid_argument("Expected a 960 by 540 setup surface");
    }

    using namespace prism;
    SDL_FillSurfaceRect(frame, nullptr, background);
    skin::Target target{static_cast<uint32_t *>(frame->pixels), 960, 540, frame->pitch / 4, 1, 1};
    auto label = [&](const std::string &s, float y, float size, Color c) {
        font.draw(s,
                  {.size = 32,
                   .overflow = 1,
                   .color = {Uint8(c >> 16), Uint8(c >> 8), Uint8(c), 255},
                   .box = {54, 540 - y, 852, size},
                   .filter = true},
                  target);
    };
    if (skins) {
        return skins->render(frame, font);
    }

    if (library) {
        auto &lib = *library;
        label(lib.dirty ? "Library   /   Unsaved changes" : "Library", 51, 28, text);
        label("Private library directory only. Built-in tables stay first. "
              "Delete removes registrations only.",
              84, 15, secondary);
        int total = int(lib.roots.size() + lib.tables.size());
        int first = std::max(0, lib.row - 4);
        for (int i = first; i < std::min(first + 5, total); ++i) {
            int y = 102 + 40 * (i - first);
            bool active = i == lib.row;
            SDL_Rect box{38, y, 884, 38};
            SDL_FillSurfaceRect(frame, &box, active ? focus : panel);
            bool folder = i < int(lib.roots.size());
            auto &value = folder ? lib.roots[i] : lib.tables[i - lib.roots.size()].second;
            std::string prefix = "Folder";
            if (!folder) {
                auto &id = lib.tables[i - lib.roots.size()].first;
                prefix = id.empty() ? "New table" : id;
            }
            label(std::string(active ? "> " : "") + prefix + "    " + value, y + 25, 16,
                  active ? onFocus : text);
        }

        if (!total && lib.ready) {
            label("Add a song folder or refresh the built-in tables.", 155, 17, text);
        }

        if (lib.editing) {
            auto tail = lib.input.c_str() + lib.input.size();
            for (int i = 0; i < 60 && tail != lib.input.c_str(); ++i) {
                SDL_StepBackUTF8(lib.input.c_str(), &tail);
            }
            label(std::string(lib.editing == SDL_SCANCODE_F1 ? "Absolute folder    "
                                                             : "HTTPS header JSON URL    ") +
                      tail + "_",
                  343, 16, focus);
        } else {
            label("Up / Down   Select      Left / Right   Move table      Delete   Unregister", 343,
                  15, secondary);
        }
        label(lib.status, 386, 16, lib.warning ? warning : text);
        if (lib.busy()) {
            label("Working...   Close window to stop", 480, 16, secondary);
        } else if (lib.editing) {
            label(
                "Type or Ctrl+V   Paste      Backspace   Erase      Enter   Add      Esc   Cancel",
                480, 16, text);
        } else {
            label("F1   Add folder      F2   Add table      Esc   Back and discard unsaved changes",
                  449, 16, text);
            label("F5   Apply and rescan offline      F10   Apply and refresh online", 499, 17,
                  focus);
        }

        return;
    }

    label("Set up Septone", 55, 28, text);
    label("Choose trusted local files. Skins run scripts. Use absolute paths.", 89, 16, secondary);
    label("F4 scans trusted skin scripts under the play skin root.", 114, 15, secondary);
    for (int i = 0; i < 3; ++i) {
        bool active = i == row;
        int y = 135 + 74 * i;
        SDL_Rect box{38, y, 884, 66};
        SDL_FillSurfaceRect(frame, &box, active ? focus : panel);
        label(std::string(active ? "> " : "") + labels[i], y + 23, 15,
              active ? onFocus : secondary);
        auto &path = paths[i];
        auto tail = path.c_str() + path.size();
        for (int n = 0; n < 64 && tail != path.c_str(); ++n) {
            SDL_StepBackUTF8(path.c_str(), &tail);
        }
        label(path.empty()           ? "Type a path"
              : tail == path.c_str() ? path
                                     : std::string("...") + tail,
              y + 51, 17, active ? onFocus : text);
    }
    label(error, 385, 16, warning);
    if (!protection.empty()) {
        label(protection, 411, 15, warning);
    }
    label("Up / Down   Choose field        Type   Append        Backspace   "
          "Erase        Delete   Clear field",
          459, 15, secondary);
    label(!protection.empty()
              ? "F6   Library    F4   Skins    Enter   Launch once          Esc   Quit"
              : "F6   Library    F4   Skins    Enter   Save and launch          "
                "F10   Launch once          Esc   Quit",
          504, 17, focus);
}

namespace {
void draw(SDL_Window *window, SDL_Surface *frame, TextRenderer &font, const Setup &setup) {
    setup.render(frame, font);
    auto dest = SDL_GetWindowSurface(window);
    if (!dest) {
        throw std::runtime_error(SDL_GetError());
    }

    auto fit = presentation::fit(dest->w, dest->h);
    if (!SDL_FillSurfaceRect(dest, nullptr, 0) ||
        !SDL_BlitSurfaceScaled(frame, nullptr, dest, &fit, SDL_SCALEMODE_LINEAR) ||
        !SDL_UpdateWindowSurface(window)) {
        throw std::runtime_error(SDL_GetError());
    }
}

}

std::unique_ptr<Selection> Setup::prepare(const fs::path &file, const Profile &original,
                                          bool commit) {
    active = skins::Set{paths};
    if (!file.empty()) {
        skinFile = fs::path(file).replace_filename("skins.json");
    }

    try {
        active.read(skinFile);
    } catch (const std::exception &e) {
        std::fprintf(stderr, "Using default skins: %s\n", e.what());
    }
    error.clear();
    for (int i = 0; i < 3; ++i) {
        if (!paths[i].starts_with('/') || !printable(paths[i])) {
            error = std::string(labels[i]) + " needs an absolute UTF-8 path.";
            return {};
        }
    }

    if (!readable(paths[1])) {
        error = "Missing or unreadable table snapshot.";
        return {};
    }

    for (int i = 0; i < 5; ++i) {
        if (!readable(active.entry(i)) && !readable(skins::Set{paths}.entry(i))) {
            error = "Missing skin. Press F4 to select a replacement.";
            return {};
        }
    }

    std::unique_ptr<Selection> skin;
    try {
        skin = active.load(0, paths[1], {}, {});
        if (commit && protection.empty()) {
            save(file, original, paths);
        }

        return skin;
    } catch (const std::exception &e) {
        std::fprintf(stderr, "Launch: %s\n", e.what());
        error = skin ? "Cannot save launch.conf. Check permissions or changes, retry or use F10."
                     : "Cannot load selection. Check the skin and table snapshot, then retry.";
        return {};
    }
}

namespace {
std::unique_ptr<Selection> configure(Setup &setup, const fs::path &file, Profile &original,
                                     std::unique_ptr<Selection> previous = {}) {
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("Septone setup", 960, 540, SDL_WINDOW_RESIZABLE), SDL_DestroyWindow);
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> frame(
        SDL_CreateSurface(960, 540, SDL_PIXELFORMAT_XRGB8888), SDL_DestroySurface);
    if (!window || !frame || !SDL_StartTextInput(window.get())) {
        throw std::runtime_error(SDL_GetError());
    }

    TextRenderer font;
    draw(window.get(), frame.get(), font, setup);
    HeldKeys keys;
    SDL_Event event;
    for (;;) {
        if (setup.library && setup.library->busy()) {
            auto status = setup.library->status;
            setup.library->poll();
            if (!setup.library->busy() || setup.library->status != status) {
                draw(window.get(), frame.get(), font, setup);
            }

            if (!SDL_WaitEventTimeout(&event, 50)) {
                continue;
            }
        } else if (!SDL_WaitEvent(&event)) {
            break;
        }

        if (event.type == SDL_EVENT_WINDOW_FOCUS_GAINED) {
            keys.reset();
        }

        if (keys.ignore(event)) {
            continue;
        }

        bool editing = setup.skins.has_value();
        auto action = setup.handle(event);
        if (editing != setup.skins.has_value()) {
            keys.reset();
            if (previous) {
                if (event.key.scancode == SDL_SCANCODE_ESCAPE) {
                    return previous;
                }

                if (auto next = setup.prepare(file, original, false)) {
                    return next;
                }

                previous.reset();
            }
        }

        if (action == Action::Cancel) {
            return {};
        }

        if (action == Action::Submit || action == Action::Once) {
            if (auto skin = setup.prepare(file, original, action == Action::Submit)) {
                if (action == Action::Submit) {
                    original = setup.paths;
                }

                return skin;
            }

            keys.reset();
        }

        if (event.type == SDL_EVENT_WINDOW_EXPOSED ||
            event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
            event.type == SDL_EVENT_TEXT_INPUT || event.type == SDL_EVENT_KEY_DOWN ||
            action != Action::Wait) {
            draw(window.get(), frame.get(), font, setup);
        }
    }
    throw std::runtime_error(SDL_GetError());
}
}

int daily() {
    auto file = settings::profile();
    if (!file.empty()) {
        file.replace_filename("launch.conf");
    }
    Setup setup;
    if (!file.empty()) {
        setup.skinFile = fs::path(file).replace_filename("skins.json");
    }
    Profile original;
    try {
        original = read(file);
    } catch (const std::exception &e) {
        std::fprintf(stderr, "Launch: %s\n", e.what());
        setup.protection =
            file.empty()
                ? "Set HOME or XDG_CONFIG_HOME to an absolute path and restart to save."
                : "Cannot read launch.conf. Move it aside and restart to save launch paths.";
    }
    setup.paths = original ? *original : defaults();
    std::unique_ptr<Selection> skin;
    if (original) {
        skin = setup.prepare(file, original, false);
    } else {
        setup.error = missing(setup.paths);
    }
    play::ScoreSaves scores;
    for (;;) {
        if (!skin) {
            skin = configure(setup, file, original);
        }

        if (!skin) {
            return 0;
        }

        Manage manage = Manage::None;
        int result = run_window(scores, skin.get(), setup.paths[2].c_str(), settings::profile(),
                                &manage, &setup.active);
        if (manage == Manage::None) {
            return result;
        }

        if (manage == Manage::Skins) {
            setup.skins.emplace(skins::Set{setup.paths}, setup.skinFile);
            skin = configure(setup, file, original, std::move(skin));
            if (!skin) {
                return 0;
            }

            continue;
        }

        skin.reset();
        setup.library.emplace(setup.paths[1]);
    }
}
}
