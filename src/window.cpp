#include "window.hpp"
#include "play.hpp"
#include "preview_renderer.hpp"
#include "selection.hpp"
#include "settings.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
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
  unsigned modifiers[2]{};
  auto panel = [&] { return modifiers[0] | modifiers[1]; };
  auto showPanel = [&] {
    auto &v = editor.active.view;
    skin->panel(panel(), v.mode, v.duration, v.sudden, v.lifted,
                editor.active.visible);
  };
  Turntable wheel;
  std::string problem;
  auto refresh = [&] {
    if (!skin)
      return present(window.get());
    history::Lines lines{};
    std::string heading;
    if (editor.open())
      return preview->settingsScreen(editor);
    if (panel())
      return preview->present(*skin);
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
    int action = -1;
    bool down = event.type == SDL_EVENT_KEY_DOWN;
    auto oldPanel = panel();
    if (joystick) {
      bool accepted = focus.accepts(event, returnedAt);
      auto before = editor.current();
      int edge = editor.joystick(event, accepted);
      if (before != editor.current()) {
        modifiers[1] = 0;
        wheel = {};
      }
      if (editor.open() && editor.controller)
        monitorDirty = true;
      if (!skin || editor.open())
        continue;
      if (event.type == SDL_EVENT_JOYSTICK_AXIS_MOTION &&
          editor.acceptsAxis(event.jaxis, accepted)) {
        auto time = event.jaxis.timestamp / 1000;
        wheel.expire(time);
        int direction =
            wheel.sample(editor.active.calibration(), event.jaxis.value, time);
        wheel.direction = 0;
        if (direction) {
          action = direction > 0 ? Scratch : SecondScratch;
          down = true;
        }
      } else if (edge) {
        action = editor.active.pad.action(std::abs(edge));
        down = edge > 0;
      }
    } else if (skin && !editor.open() &&
               (event.type == SDL_EVENT_KEY_DOWN ||
                event.type == SDL_EVENT_KEY_UP) &&
               (!event.key.windowID || event.key.windowID == focus.window) &&
               !event.key.repeat) {
      auto code = normalize(event.key.scancode);
      if (code == keys[Start])
        action = Start;
      else if (code == keys[Select])
        action = Select;
      else if (int lane = editor.active.lane(code); lane >= 0)
        action = Key1 + lane;
    }
    if (action == Start || action == Select) {
      unsigned bit = action == Start ? 1 : 2;
      if (down)
        modifiers[joystick] |= bit;
      else
        modifiers[joystick] &= ~bit;
    }
    if (panel() != oldPanel) {
      movement = SDL_SCANCODE_UNKNOWN;
      showPanel();
      if (!refresh())
        return fail("Options");
      continue;
    }
    if (panel() && (joystick || event.type == SDL_EVENT_KEY_DOWN ||
                    event.type == SDL_EVENT_KEY_UP ||
                    event.type == SDL_EVENT_MOUSE_BUTTON_DOWN)) {
      auto v = editor.active.view;
      bool bga = editor.active.visible;
      if (down && panel() == 1 && (action == Key1 || action == Key2))
        v.mode = (v.mode + (action == Key1 ? 2 : 1)) % 3;
      if (panel() == 3) {
        if (down && action == Key1)
          bga = !bga;
        if (down && (action == Key4 || action == Key6))
          v.duration =
              std::clamp(v.duration + (action == Key4 ? -1 : 1), 1, 10000);
        if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
            event.button.button == SDL_BUTTON_LEFT) {
          int w, h;
          SDL_GetWindowSize(window.get(), &w, &h);
          if (w <= 0 || h <= 0)
            continue;
          float x = event.button.x * skin->width() / w,
                y = (1 - event.button.y / h) * skin->height();
          for (auto &item : skin->items())
            if (x >= item.x && x < item.x + item.w && y >= item.y &&
                y < item.y + item.h) {
              if (item.id == "default_lanecover_button")
                v.sudden = !v.sudden;
              if (item.id == "default_liftcover_button")
                v.lifted = !v.lifted;
            }
        }
      }
      if (v != editor.active.view || bga != editor.active.visible) {
        editor.remember(v, bga);
        showPanel();
        if (!refresh())
          return fail("Options");
      }
      continue;
    }
    if (joystick || (down && action >= Key1 &&
                     std::find(keys.begin(), keys.begin() + History + 1,
                               normalize(event.key.scancode)) ==
                         keys.begin() + History + 1)) {
      if (!down)
        continue;
      int menu = -1;
      if (action == Key1)
        menu = Open;
      if (action == Key2 || action == Key4)
        menu = Parent;
      if (action == Scratch)
        menu = Up;
      if (action == SecondScratch)
        menu = Down;
      if (menu < 0) {
        if (joystick)
          continue;
      } else {
        event = {};
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.scancode = keys[menu];
      }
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
      wheel = {};
      if (panel()) {
        modifiers[0] = modifiers[1] = 0;
        showPanel();
      }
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
          wheel = {};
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
