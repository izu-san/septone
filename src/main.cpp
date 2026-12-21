#include "window.hpp"
#include <SDL3/SDL.h>
#include <cstdio>

namespace {
struct SdlLifetime {
  ~SdlLifetime() { SDL_Quit(); }
};
} // namespace

int main() {
  SdlLifetime sdl;
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
    return 1;
  }
  return run_window();
}
