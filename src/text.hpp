#pragma once
#include <SDL3/SDL.h>
#include <memory>
#include <string>

struct TextStyle {
  std::string font;
  int size = 0, align = 0, overflow = 0;
  SDL_Color color{255, 255, 255, 255};
  SDL_FRect box{}; // Bottom-left skin coordinates.
  bool contrastPanel = false;
};

struct TextMetrics {
  float left, width;
  size_t glyphs, boxes;
};

// Main thread only. The borrowed renderer must outlive all cached textures.
class TextRenderer {
public:
  explicit TextRenderer(SDL_Renderer *renderer);
  ~TextRenderer();
  TextMetrics draw(const std::string &text, const TextStyle &style,
                   float xScale, float yScale, float outputHeight);
  size_t cachedGlyphs() const;

private:
  struct Cache;
  std::unique_ptr<Cache> cache;
};
