#pragma once
#include "element.hpp"
#include "sprite.hpp"
#include <SDL3/SDL_rect.h>
#include <cstddef>
#include <memory>
#include <string>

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
