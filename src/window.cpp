#include "window.hpp"
#include <SDL3/SDL.h>
#include <cstdio>
#include <memory>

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

int run_window() {
  std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
      SDL_CreateWindow("Septone", 960, 540, 0), SDL_DestroyWindow);
  if (!window)
    return fail("SDL_CreateWindow");
  if (!present(window.get()))
    return fail("Present initial window surface");

  SDL_Event event;
  while (SDL_WaitEvent(&event)) {
    switch (event.type) {
    case SDL_EVENT_QUIT:
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
      return 0;
    case SDL_EVENT_WINDOW_EXPOSED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
      if (!present(window.get()))
        return fail("Refresh window surface");
      break;
    default:
      break;
    }
  }
  return fail("SDL_WaitEvent");
}
