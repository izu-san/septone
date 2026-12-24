// Opt-in, isolated display control for #19. See README.md for canvas.inc.
#include <SDL3/SDL.h>
#include <cairo-xcb.h>
#include <cstdio>
#include <fstream>
#include <memory>
#include <sanitizer/allocator_interface.h>
#include <stdexcept>
#include <string_view>
#include <thread>

#include "canvas.inc"

namespace {
struct SDLRuntime {
    ~SDLRuntime() { SDL_Quit(); }
};

int measure(bool stages) {
    SDLRuntime runtime;
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK))
        return 1;
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("Control", 960, 540, 0), SDL_DestroyWindow);
    if (!window)
        return 1;
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer(
        SDL_CreateRenderer(window.get(), nullptr), SDL_DestroyRenderer);
    if (!renderer)
        return 1;
    auto id = SDL_GetNumberProperty(SDL_GetWindowProperties(window.get()),
                                    SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
    std::fprintf(stderr, "%s %s\n", SDL_GetCurrentVideoDriver(),
                 SDL_GetRendererName(renderer.get()));
    if (stages && !id)
        return 1;
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> texture(
        SDL_CreateTexture(renderer.get(), SDL_PIXELFORMAT_XRGB8888,
                          SDL_TEXTUREACCESS_STREAMING, 960, 540),
        SDL_DestroyTexture);
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface(
        SDL_CreateSurface(960, 540, SDL_PIXELFORMAT_XRGB8888),
        SDL_DestroySurface);
    if (!texture || !surface)
        return 1;
    for (int i = 0; i <= 100; i++) {
        if (i && stages) {
            for (int j = 0; j < 3; j++) {
                bool presented = false;
                std::jthread stage([&] {
                    try {
                        Canvas canvas(id, {960, 540});
                        canvas.present();
                        presented = true;
                    } catch (const std::exception &e) {
                        std::fprintf(stderr, "%s\n", e.what());
                    }
                });
                stage.join();
                if (!presented)
                    return 1;
            }
        }
        for (int j = 0; j < 20; j++) {
            SDL_Event event;
            while (SDL_PollEvent(&event)) {
            }
            if (!SDL_UpdateTexture(texture.get(), nullptr, surface->pixels,
                                   surface->pitch) ||
                !SDL_RenderTexture(renderer.get(), texture.get(), nullptr,
                                   nullptr) ||
                !SDL_RenderPresent(renderer.get()))
                return 1;
        }
        long pages, rss;
        if (!(std::ifstream("/proc/self/statm") >> pages >> rss))
            return 1;
        std::fprintf(stderr, "SELECT %d %zu %ld\n", i,
                     __sanitizer_get_current_allocated_bytes() / 1024, rss * 4);
    }
    return 0;
}
} // namespace

int main(int argc, char **argv) {
    if (argc != 2 || (std::string_view(argv[1]) != "sdl" &&
                      std::string_view(argv[1]) != "canvas"))
        return 2;
    return measure(std::string_view(argv[1]) == "canvas");
}
