#include "selection.hpp"
#include "window.hpp"
#include <SDL3/SDL.h>
#include <cstdio>
#include <string_view>

namespace {
struct SdlLifetime {
  ~SdlLifetime() { SDL_Quit(); }
};
} // namespace

int main(int argc, char **argv) {
  SdlLifetime sdl;
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
    return 1;
  }
  if (argc == 1)
    return run_window();
  if (argc != 3 || std::string_view(argv[1]) != "--skin") {
    std::fprintf(stderr, "Usage: septone [--skin ENTRY]\n");
    return 1;
  }
  try {
    Selection skin(argv[2]);
    return run_window(&skin);
  } catch (const std::exception &error) {
    std::fprintf(stderr, "%s: %s\n", argv[2], error.what());
    return 1;
  }
}
