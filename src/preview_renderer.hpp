#pragma once
#include "history.hpp"
#include "notices.hpp"
#include "sprite.hpp"
#include "text.hpp"
#include <SDL3/SDL.h>
#include <memory>
#include <string>
#include <unordered_map>

class Selection;
struct TempoGraph;

namespace settings {
class Editor;
using Frame = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
// Render the open editor to an opaque frame at the requested design scale.
Frame render(const Editor &, double scale = 1);
} // namespace settings

// Borrows a main-thread window which must outlive the renderer.
class PreviewRenderer {
public:
    explicit PreviewRenderer(SDL_Window *window);
    // Offscreen target must outlive the renderer.
    explicit PreviewRenderer(SDL_Surface &target);
    bool settingsScreen(const settings::Editor &);
    bool present(const Selection &skin, const history::Lines &lines = {},
                 const std::string &heading = {}, const prism::Notices & = {});

private:
    using Texture = std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>;
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer;
    settings::Frame surface{nullptr, SDL_DestroySurface};
    std::unique_ptr<cairo_t, decltype(&cairo_destroy)> overlay{nullptr, cairo_destroy};
    prism::NoticeLayer messages;
    TextRenderer text;
    std::shared_ptr<const TempoGraph> tempo;
    skin::Sheet graph{0u};
    Texture frame{nullptr, SDL_DestroyTexture};
    std::unordered_map<std::string, skin::Sheet> sheets;
};
