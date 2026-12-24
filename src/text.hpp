#pragma once
#include "sprite.hpp"
#include <SDL3/SDL.h>
#include <memory>
#include <string>

struct TextStyle {
    std::string font;
    int size = 0, align = 0, overflow = 0;
    SDL_Color color{255, 255, 255, 255};
    SDL_FRect box{}; // Bottom-left skin coordinates.
    bool filter{};
};

struct TextMetrics {
    float left, width;
    size_t glyphs, boxes;
};

// The owning render thread keeps one glyph cache per renderer.
class TextRenderer {
public:
    TextRenderer();
    ~TextRenderer();
    TextMetrics draw(const std::string &text, const TextStyle &style, skin::Target target,
                     SDL_FRect clip = {});
    size_t cachedGlyphs() const;

private:
    struct Cache;
    std::unique_ptr<Cache> cache;
};
