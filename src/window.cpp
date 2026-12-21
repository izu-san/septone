#include "window.hpp"
#include "play.hpp"
#include "preview_renderer.hpp"
#include "selection.hpp"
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

int run_window(Selection *skin, const char *root) {
  std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
      SDL_CreateWindow("Septone", 960, 540, 0), SDL_DestroyWindow);
  if (!window)
    return fail("SDL_CreateWindow");
  std::optional<PreviewRenderer> preview;
  if (skin)
    preview.emplace(window.get());
  bool historyVisible = false;
  std::string problem;
  history::Browser browser;
  auto refresh = [&](int step = 0) {
    if (!skin)
      return present(window.get());
    history::Lines lines{};
    std::string heading;
    if (!problem.empty()) {
      heading = "Unable to play";
      lines = {problem};
    } else if (historyVisible) {
      heading = "H  SCORE HISTORY";
      lines = {"History unavailable. Select a local chart."};
      if (auto &row = skin->highlighted(); row) {
        bool verified = false;
        try {
          auto id =
              history::identity(bms::source(row->path).bytes, row->digest);
          verified = true;
          auto summary = browser.read(history::database(), id, step);
          heading = summary.heading();
          lines = summary.lines();
        } catch (const std::exception &e) {
          std::fprintf(stderr, "History: %s\n", e.what());
          lines = {"History unavailable. Check chart and database."};
        }
        if (verified)
          heading += browser.hint();
      }
    }
    return SDL_SetWindowTitle(window.get(),
                              ("Septone - " + skin->title()).c_str()) &&
           preview->present(*skin, lines, heading);
  };
  if (!refresh())
    return fail("Present initial window surface");

  SDL_Event event;
  while (SDL_WaitEvent(&event)) {
    switch (event.type) {
    case SDL_EVENT_QUIT:
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
      if (skin)
        skin->save();
      return 0;
    case SDL_EVENT_KEY_DOWN:
      if (!skin)
        break;
      problem.clear();
      if (historyVisible &&
          (event.key.key == SDLK_LEFT || event.key.key == SDLK_RIGHT)) {
        if (!event.key.repeat && !refresh(event.key.key == SDLK_RIGHT ? 1 : -1))
          return fail("Browse score history");
        break;
      }
      if (!event.key.repeat && event.key.key == SDLK_H)
        historyVisible = !historyVisible;
      else if (event.key.key == SDLK_UP || event.key.key == SDLK_DOWN)
        skin->move(event.key.key == SDLK_DOWN ? 1 : -1);
      else if (!event.key.repeat && (event.key.key == SDLK_RETURN ||
                                     event.key.key == SDLK_KP_ENTER)) {
        skin->open();
        if (root && skin->confirmed()) {
          problem = "Chart unavailable or changed. Rescan tables.";
          try {
            auto &row = *skin->confirmed();
            auto source = bms::source(row.path);
            auto id = history::identity(source.bytes, row.digest);
            problem.clear();
            play::run(window.get(), row.path, root, source, id);
          } catch (const play::UnsupportedRules &ex) {
            problem = ex.what();
          } catch (const std::exception &ex) {
            if (problem.empty())
              problem = "Check chart, skin and audio. See log for details.";
            std::fprintf(stderr, "Play: %s\n", ex.what());
          }
          SDL_ShowWindow(window.get());
          skin->move(0);
        }
      } else if (!event.key.repeat && event.key.key == SDLK_BACKSPACE)
        skin->back();
      else
        break;
      browser = {};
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
