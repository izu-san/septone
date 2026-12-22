#include "window.hpp"
#include "play.hpp"
#include "preview_renderer.hpp"
#include "selection.hpp"
#include "settings.hpp"
#include <SDL3/SDL.h>
#include <cstdio>
#include <memory>
#include <optional>

namespace {
int fail(const char *operation) {
  std::fprintf(stderr, "%s: %s\n", operation, SDL_GetError());
  return 1;
}

bool present(SDL_Window *window) {
  // SDL owns the surface and may replace it after a size change.
  auto *surface = SDL_GetWindowSurface(window);
  return surface &&
         SDL_FillSurfaceRect(surface, nullptr,
                             SDL_MapSurfaceRGB(surface, 24, 26, 32)) &&
         SDL_UpdateWindowSurface(window);
}
} // namespace

int run_window(Selection *skin, const char *root,
               const std::filesystem::path &file) {
  std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
      SDL_CreateWindow("Septone", 960, 540, 0), SDL_DestroyWindow);
  if (!window)
    return fail("SDL_CreateWindow");
  std::optional<PreviewRenderer> preview;
  if (skin)
    preview.emplace(window.get());
  using namespace settings;
  Editor editor(skin ? file : std::filesystem::path{});

  const auto &keys = editor.active.keys;
  SDL_Scancode movement = SDL_SCANCODE_UNKNOWN;
  bool historyVisible = false;
  std::string problem;
  auto refresh = [&] {
    if (!skin)
      return present(window.get());
    history::Lines lines{};
    std::string heading;
    if (editor.open())
      return preview->settingsScreen(editor);
    if (!problem.empty()) {
      heading = "Unable to play";
      lines = {problem};
    } else if (historyVisible) {
      heading = editor.active.label(History) + "  SCORE HISTORY";
      lines = {"History unavailable. Select a local chart."};
      if (auto &row = skin->highlighted(); row) {
        try {
          auto id =
              history::identity(bms::source(row->path).bytes, row->digest);
          auto summary = history::read(history::database(), id);
          heading = editor.active.label(History) + "  " + summary.heading();
          lines = summary.lines();
        } catch (const std::exception &e) {
          std::fprintf(stderr, "History: %s\n", e.what());
          lines = {"History unavailable. Check chart and database."};
        }
      }
    }
    return SDL_SetWindowTitle(window.get(),
                              ("Septone - " + skin->title()).c_str()) &&
           preview->present(*skin, lines, heading, editor.footer());
  };
  if (!refresh())
    return fail("Present initial window surface");

  SDL_Event event;
  InputFocus focus{SDL_GetWindowID(window.get()),
                   SDL_GetKeyboardFocus() == window.get()};
  Uint64 returnedAt = 0;
  bool monitorDirty = false;
  Uint64 lastDraw = 0;
  for (;;) {
    if (monitorDirty && SDL_GetTicks() - lastDraw >= 33) {
      if (editor.open() && !refresh())
        return fail("Refresh monitor");
      monitorDirty = false;
      lastDraw = SDL_GetTicks();
    }
    if (monitorDirty) {
      if (!SDL_WaitEventTimeout(&event, 33))
        continue;
    } else if (!SDL_WaitEvent(&event))
      break;
    focus.observe(event);
    bool joystick = event.type >= SDL_EVENT_JOYSTICK_AXIS_MOTION &&
                    event.type <= SDL_EVENT_JOYSTICK_REMOVED;
    if (joystick) {
      bool wasOpen = editor.open();
      auto key = editor.selectionKey(event, focus.accepts(event, returnedAt));
      if (!wasOpen && editor.open())
        movement = SDL_SCANCODE_UNKNOWN;
      if (editor.open() &&
          (editor.controller || event.type != SDL_EVENT_JOYSTICK_AXIS_MOTION))
        monitorDirty = true;
      if (key == SDL_SCANCODE_UNKNOWN)
        continue;
      event = {};
      event.type = SDL_EVENT_KEY_DOWN;
      event.key.scancode = key;
    }
    switch (event.type) {
    case SDL_EVENT_QUIT:
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
      if (skin)
        skin->save();
      return 0;
    case SDL_EVENT_KEY_UP:
      if ((!event.key.windowID ||
           event.key.windowID == SDL_GetWindowID(window.get())) &&
          normalize(event.key.scancode) == movement)
        movement = SDL_SCANCODE_UNKNOWN;
      break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
      movement = SDL_SCANCODE_UNKNOWN;
      editor.blur();
      if (!refresh())
        return fail("Refresh");
      break;
    case SDL_EVENT_KEY_DOWN: {
      if (!skin || (event.key.windowID &&
                    event.key.windowID != SDL_GetWindowID(window.get())))
        break;
      auto code = normalize(event.key.scancode);
      if (event.key.repeat &&
          (movement == SDL_SCANCODE_UNKNOWN || movement != code))
        break;
      movement = SDL_SCANCODE_UNKNOWN;
      if (editor.open() || code == SDL_SCANCODE_F2) {
        bool captured = editor.capturing();
        editor.press(code);
        if (!joystick && editor.open() &&
            (code == SDL_SCANCODE_UP || code == SDL_SCANCODE_DOWN) && !captured)
          movement = code;
      } else if (code == keys[History]) {
        problem.clear();
        historyVisible = !historyVisible;
      } else if (code == keys[Up] || code == keys[Down]) {
        problem.clear();
        if (!joystick)
          movement = code;
        skin->move(code == keys[Down] ? 1 : -1);
      } else if (code == keys[Open]) {
        problem.clear();
        skin->open();
        if (root && skin->confirmed()) {
          problem = "Chart unavailable or changed. Rescan tables.";
          try {
            auto &row = *skin->confirmed();
            auto source = bms::source(row.path);
            auto id = history::identity(source.bytes, row.digest);
            problem.clear();
            play::run(window.get(), row.path, root, source, id, editor.active,
                      &editor);
          } catch (const play::UnsupportedRules &ex) {
            problem = ex.what();
          } catch (const std::exception &ex) {
            if (problem.empty())
              problem = "Check chart, skin and audio. See log for details.";
            std::fprintf(stderr, "Play: %s\n", ex.what());
          }
          returnedAt = SDL_GetTicksNS();
          SDL_ShowWindow(window.get());
          focus.active = SDL_GetKeyboardFocus() == window.get();
          skin->move(0);
        }
      } else if (code == keys[Parent]) {
        problem.clear();
        skin->back();
      } else
        break;
    }
      [[fallthrough]];
    case SDL_EVENT_WINDOW_EXPOSED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
      if (!refresh())
        return fail("Refresh window surface");
      break;
    default:
      break;
    }
  }
  return fail("SDL_WaitEvent");
}
