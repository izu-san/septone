#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct Element;
namespace skin {
// Decoded once per sheet on the owning render thread. Keep straight alpha
// because multiply and inverse-destination blending need the original RGB.
struct Sheet {
  int width{}, height{};
  std::vector<uint32_t> pixels;
  explicit Sheet(uint32_t color) : width(1), height(1), pixels{color} {}
  explicit Sheet(const std::string &path);
};

// Borrow an opaque XRGB8888 surface only between renderer flushes.
struct Target {
  uint32_t *pixels;
  int width, height, stride;
  double scaleX, scaleY;
  void draw(const Sheet &, const Element &, bool glyph = false) const;
};
} // namespace skin
