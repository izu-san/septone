#pragma once
#include <cstddef>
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

    explicit Sheet(uint32_t color) : width(1), height(1), pixels{color} {
    }

    explicit Sheet(const std::string &path, size_t maxPixels = 8192u * 8192u);
};

// Borrow an opaque XRGB8888 surface only between renderer flushes.
class Gpu;

struct Target {
    uint32_t *pixels;
    int width, height, stride;
    double scaleX, scaleY;
    // Opt in per composition after cross-engine verification. Keep the
    // existing single rounding step for scenes using native overlays.
    bool byteBlend{};
    Gpu *gpu{};
    void draw(const Sheet &, const Element &, bool glyph = false,
              const Sheet *fontPage = nullptr) const;
};
} // namespace skin
