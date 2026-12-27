#pragma once
#include "history.hpp"
#include "notices.hpp"
#include "gpu.hpp"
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
    void release();
    void synchronize(bool enabled);

    bool accelerated() const {
        return bool(gpu);
    }

    bool settingsScreen(const settings::Editor &);
    bool present(const Selection &skin, const history::Lines &lines = {},
                 const std::string &heading = {}, const prism::Notices & = {});

private:
    SDL_Window *window{};
    bool sync = true;
    SDL_Rect viewport{};
    bool software();
    bool bind(uint32_t, SDL_Rect, int height);
    void paint(const prism::Notices &);
    bool prepare(int &width, int &height, int designWidth, int designHeight);
    bool buffer(int width, int height);
    void compose(const Selection &, skin::Target);
    void historyPanel(const history::Lines &, const std::string &, skin::Target);
    void drawImage(const skin::Sheet &, const Element &, skin::Target);
    void drawNotes(const Selection &, skin::Target);
    bool output(const Selection &, const history::Lines &, const std::string &,
                const prism::Notices &);
    using Texture = std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>;
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer{nullptr,
                                                                           SDL_DestroyRenderer};
    settings::Frame surface{nullptr, SDL_DestroySurface};
    std::unique_ptr<cairo_t, decltype(&cairo_destroy)> overlay{nullptr, cairo_destroy};
    prism::NoticeLayer messages;
    prism::Notices uploaded;
    TextRenderer text;
    std::shared_ptr<const TempoGraph> tempo;
    skin::Sheet graph{0u};
    Texture frame{nullptr, SDL_DestroyTexture};
    std::unordered_map<std::string, skin::Sheet> sheets;
    std::unique_ptr<skin::Gpu> gpu;
};
