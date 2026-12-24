#include "sprite.hpp"
#include "gpu.hpp"
#include "selection.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <numbers>
#include <png.h>

namespace skin {
namespace {
struct Reader {
    png_image image{};

    Reader() { image.version = PNG_IMAGE_VERSION; }

    ~Reader() { png_image_free(&image); }
};

// A SpriteBatch quad is split on the ascending diagonal. When both ends
// are clipped by the vertical viewport edges, the clipped polygons have
// thin fan triangles along that diagonal. Their single-precision texture
// gradients can cross a nearest-texel boundary inside a column.
struct ClippedQuad {
    float bottomLeft{}, bottomRight{}, leftU{}, rightU{}, lowerStep{},
        upperStep{};
    int width{}, height{};

    static float gradient(float du, float dx, float dy1, float dy2) {
        float area = dx * dy2 - dx * dy1;
        if (std::abs(area) < 1.f)
            return du / dx;
        float reciprocal = 1.f / area;
        return du * (dy2 * reciprocal) - du * (dy1 * reciprocal);
    }

    void prepare(float x, float y, float right, float top, int w, int h) {
        if (!(x < 0 && right > w && y < 0 && top > h))
            return;
        leftU = -x / (right - x);
        rightU = (w - x) / (right - x);
        bottomLeft = y + leftU * (top - y);
        bottomRight = y + rightU * (top - y);
        if (!(bottomLeft > 0 && bottomRight < h))
            return;
        lowerStep = gradient(leftU - rightU, -w, -bottomRight,
                             bottomLeft - bottomRight);
        upperStep = gradient(rightU - leftU, w, h - bottomLeft,
                             bottomRight - bottomLeft);
        width = w;
        height = h;
    }

    struct Band {
        int column, low, high, texel;
    };

    // Only columns that change texel across a fan edge need per-row work.
    void bands(std::vector<Band> &out, int i, float x, double sx, double sw,
               int texels, int normal) const {
        auto t = x / width;
        auto diagonal = bottomLeft + t * (bottomRight - bottomLeft);
        auto add = [&](float low, float high, float u) {
            int col = int(std::clamp(sx + u * sw, 0., double(texels - 1)));
            if (col != normal)
                out.push_back({i, int(std::ceil(low - .5f)),
                               int(std::ceil(high - .5f)), col});
        };
        add(t * bottomRight, diagonal, rightU + (x - width) * lowerStep);
        add(diagonal, bottomLeft + t * (height - bottomLeft),
            leftU + x * upperStep);
    }
};

struct Color {
    double r, g, b, a;

    explicit Color(uint32_t p)
        : r((p >> 16) & 255), g((p >> 8) & 255), b(p & 255), a(p >> 24) {}

    void add(uint32_t pixel, double weight) {
        Color c(pixel);
        double k = weight * c.a / a;
        r += k * c.r;
        g += k * c.g;
        b += k * c.b;
    }
};

uint32_t composite(uint32_t dst, Color src, SDL_Color tint, int blend,
                   bool filtered, bool byteBlend) {
    // SpriteBatch packs alpha into seven bits. Its default shader restores
    // the range to 1.0, while the skin filter uses the packed value directly.
    const double alpha = src.a * (tint.a & 254) / (filtered ? 255. : 254.);
    auto mix = [&](double channel, int mod, int shift) {
        const unsigned d = (dst >> shift) & 255;
        double s = std::min(255., channel * mod / 255.);
        double value;
        switch (blend) {
        case 2:
        case 3:
            value = d + (byteBlend ? std::round(s) * std::round(alpha)
                                   : s * alpha) /
                            255.;
            break;
        case 4:
            value = d * s / 255.;
            break;
        case 9:
            value = (255 - d) * s / 255.;
            break;
        default:
            if (!byteBlend) {
                value = d + (s - d) * alpha / 255.;
                break;
            }
            // RGBA8 blending rounds the source and destination products separately.
            const auto a = std::round(alpha);
            value = std::round(std::round(s) * a / 255.) +
                    std::round(d * (255 - a) / 255.);
        }
        return unsigned(std::min(255., value) + .5) << shift;
    };
    return 0xff000000u | mix(src.r, tint.r, 16) | mix(src.g, tint.g, 8) |
           mix(src.b, tint.b, 0);
}
} // namespace

Sheet::Sheet(const std::string &path, size_t maxPixels) {
    if (path.ends_with(".tga")) {
        // WMII BMFont pages use uncompressed, bottom-up BGRA.
        std::ifstream file(path, std::ios::binary);
        unsigned char header[18];
        if (!file.read(reinterpret_cast<char *>(header), 18) || header[1] ||
            header[2] != 2 || header[16] != 32 || header[17] != 8)
            return;
        int w = header[12] + 256 * header[13],
            h = header[14] + 256 * header[15];
        if (!w || !h || w > 8192 || h > 8192 || size_t(w) * h > maxPixels)
            return;
        file.ignore(header[0]);
        pixels.resize(w * h);
        for (int y = h - 1; y >= 0; --y) {
            if (!file.read(reinterpret_cast<char *>(pixels.data() + y * w),
                           4 * w)) {
                pixels.clear();
                return;
            }
        }
        for (auto &p : pixels)
            p = SDL_Swap32LE(p);
        width = w;
        height = h;
        return;
    }
    Reader reader;
    auto &image = reader.image;
    if (!png_image_begin_read_from_file(&image, path.c_str()) ||
        image.width > 8192 || image.height > 8192 ||
        size_t(image.width) * image.height > maxPixels)
        return;
    image.format =
        SDL_BYTEORDER == SDL_LIL_ENDIAN ? PNG_FORMAT_BGRA : PNG_FORMAT_ARGB;
    pixels.resize(size_t(image.width) * image.height);
    if (!png_image_finish_read(&image, nullptr, pixels.data(), 0, nullptr)) {
        pixels.clear();
        return;
    }
    width = image.width;
    height = image.height;
}

void Target::draw(const Sheet &sheet, const Element &e, bool glyph,
                  const Sheet *fontPage) const {
    if (sheet.pixels.empty() || !e.w || !e.h)
        return;
    const double sw = e.sw < 0 ? sheet.width : e.sw,
                 sh = e.sh < 0 ? sheet.height : e.sh;
    if (!sw || !sh)
        return;
    const double w = e.w * scaleX, h = e.h * scaleY;
    auto pivot = e.pivot();
    const double ox = w * pivot.x, oy = h * pivot.y;
    // Match the reference's subpixel bias and bottom-left design origin.
    double bias = glyph || fontPage ? 0 : .01;
    const double cx = e.x * scaleX + bias + ox,
                 cy = height - (e.y + double(e.h)) * scaleY - bias + oy;
    // SpriteBatch uses the centers of 16384 angular bins, with exact
    // cardinal directions. Raster coverage is on a 1/256 pixel grid.
    auto sine = [](int degrees) {
        if (degrees % 90 == 0)
            return double((degrees / 90) % 2) *
                   (std::abs(degrees % 360) == 270 ? -1 : 1);
        double bin = std::trunc(degrees * (16384.f / 360.f));
        return std::sin((bin + .5) * std::numbers::pi / 8192.);
    };
    const double c = sine(e.angle + 90), s = sine(e.angle);
    const double norm = c * c + s * s;
    auto snap = [](double x) { return std::round(x * 256) / 256; };
    double xStart = cx - c * ox - s * oy, yStart = cy + s * ox - c * oy;

    struct Point {
        double x, y;
    };

    auto corner = [&](double x, double y) {
        return Point{snap(xStart + c * x + s * y),
                     snap(yStart - s * x + c * y)};
    };
    // Round each vertex independently. Opposite edges of a snapped
    // rectangle need not stay parallel.
    std::array corners{corner(0, 0), corner(w, 0), corner(w, h), corner(0, h)};
    if (gpu) {
        std::array<std::array<float, 2>, 4> positions;
        for (size_t i = 0; i < corners.size(); ++i)
            positions[i] = {float(corners[i].x), float(corners[i].y)};
        gpu->quad(sheet, e, glyph, fontPage, positions);
        return;
    }
    auto inside = [&](double x, double y) {
        auto p = corners.back();
        for (auto q : corners) {
            double cross = (q.x - p.x) * (y - p.y) - (q.y - p.y) * (x - p.x);
            if ((w * h > 0 ? cross : -cross) < 0)
                return false;
            p = q;
        }
        return true;
    };
    const double mx = cx + c * (w * .5 - ox) + s * (h * .5 - oy),
                 my = cy - s * (w * .5 - ox) + c * (h * .5 - oy);
    const double rx = (std::abs(c * w) + std::abs(s * h)) * .5,
                 ry = (std::abs(s * w) + std::abs(c * h)) * .5;
    double left = mx - rx, right = mx + rx, top = my - ry, bottom = my + ry;
    if (e.clip.w > 0 && e.clip.h > 0) {
        double x = std::floor(e.clip.x * scaleX + .5),
               y = height - std::floor(e.clip.y * scaleY + .5);
        left = std::max(left, x);
        right = std::min(right, x + std::round(e.clip.w * scaleX));
        bottom = std::min(bottom, y);
        top = std::max(top, y - std::round(e.clip.h * scaleY));
    }
    auto edge = [](double v, int bound) {
        return int(std::clamp(std::ceil(v - .5), 0., double(bound)));
    };
    int x0 = edge(left, width), x1 = edge(right, width), y0 = edge(top, height),
        y1 = edge(bottom, height);
    if (x0 >= x1 || y0 >= y1)
        return;
    auto tint = e.vertex.value_or(e.tint);
    const bool filter = fontPage || (e.filter && (w != sw || h != sh));
    // The bitmap font shader receives the final page dimensions even
    // when a glyph is sampled from an earlier, larger atlas.
    double dxTex = fontPage ? double(sheet.width) / fontPage->width : 1;
    double dyTex = fontPage ? double(sheet.height) / fontPage->height : 1;
    // Most screen-sized layers use nearest sampling. A column map keeps
    // coordinate conversion outside the hot loop even during a tint ramp.
    if (!filter && !e.angle && !glyph && e.blend <= 2 && x1 - x0 >= 64) {
        ClippedQuad quad;
        quad.prepare(float(e.x * scaleX) + .01f, float(e.y * scaleY) + .01f,
                     float((e.x + e.w) * scaleX) + .01f,
                     float((e.y + e.h) * scaleY) + .01f, width, height);
        std::vector<ClippedQuad::Band> bands;
        std::vector<int> columns(x1 - x0);
        for (int x = x0; x < x1; ++x) {
            double u = e.sx + (x + .5 - xStart) * sw / w;
            columns[x - x0] = int(std::clamp(u, 0., double(sheet.width - 1)));
            if (quad.width)
                quad.bands(bands, x - x0, x + .5f, e.sx, sw, sheet.width,
                           columns[x - x0]);
        }

        auto baseColumns = bands.empty() ? std::vector<int>{} : columns;
        if (tint.a < 2)
            return;
        bool copy = tint.r == 255 && tint.g == 255 && tint.b == 255;
        for (int y = y0; y < y1; ++y) {
            for (auto &band : bands)
                columns[band.column] = baseColumns[band.column];
            for (auto &band : bands) {
                int row = height - 1 - y;
                if (row >= band.low && row < band.high)
                    columns[band.column] = band.texel;
            }
            double v = e.sy + (y + .5 - yStart) * sh / h;
            int j = int(std::clamp(v, 0., double(sheet.height - 1)));
            auto src = sheet.pixels.data() + j * sheet.width;
            auto dst = pixels + size_t(y) * stride + x0;
            for (size_t i = 0; i < columns.size(); ++i) {
                uint32_t p = src[columns[i]];
                if (!(p >> 24))
                    continue;
                // Expand packed vertex alpha before rounding to framebuffer bytes.
                constexpr unsigned full = 255 * 127;
                unsigned alpha = (p >> 24) * (tint.a >> 1);
                if (copy && alpha == full && e.blend != 2) {
                    dst[i] = p;
                    continue;
                }
                unsigned a = (alpha + 63) / 127;
                unsigned keep = e.blend == 2 ? 255 : 255 - a;
                uint32_t background = dst[i];
                auto mix = [&](int bit, unsigned scale) {
                    if (!byteBlend) {
                        constexpr unsigned denominator = full * 255;
                        unsigned remaining = e.blend == 2 ? full : full - alpha;
                        unsigned sum =
                            (p >> bit & 255) * scale * alpha +
                            (background >> bit & 255) * remaining * 255;
                        return std::min(255u,
                                        (sum + denominator / 2) / denominator)
                               << bit;
                    }
                    unsigned src = ((p >> bit & 255) * scale + 127) / 255;
                    unsigned value =
                        (src * a + 127) / 255 +
                        ((background >> bit & 255) * keep + 127) / 255;
                    return std::min(255u, value) << bit;
                };
                dst[i] = 0xff000000u | mix(16, tint.r) | mix(8, tint.g) |
                         mix(0, tint.b);
            }
        }
        return;
    }
    auto sample = [&](double u, double v) {
        int x = int(std::clamp(u, 0., double(sheet.width - 1)));
        int y = int(std::clamp(v, 0., double(sheet.height - 1)));
        return sheet.pixels[y * sheet.width + x];
    };
    for (int y = y0; y < y1; ++y) {
        auto row = pixels + size_t(y) * stride;
        for (int x = x0; x < x1; ++x) {
            double dx = x + .5 - cx, dy = y + .5 - cy;
            double a = (ox + (c * dx - s * dy) / norm) / w,
                   b = (oy + (s * dx + c * dy) / norm) / h;
            if (e.angle % 90 && !inside(x + .5, y + .5))
                continue;
            double u = e.sx + a * sw, v = e.sy + b * sh;
            auto pixel = sample(u, v);
            if (!filter && (pixel >> 24) == 255 && e.blend <= 1 &&
                tint.a == 255 && tint.r == 255 && tint.g == 255 &&
                tint.b == 255) {
                row[x] = pixel;
                continue;
            }
            Color src(pixel);
            if (filter && glyph) {
                // Font atlases use ordinary linear alpha sampling.
                double l = std::floor(u - .5), t = std::floor(v - .5);
                double fx = u - .5 - l, fy = v - .5 - t;
                auto coverage = [&](double x, double y) {
                    return x < 0 || y < 0 || x >= sw || y >= sh
                               ? 0u
                               : sample(x, y) >> 24;
                };
                src.a = std::lerp(
                    std::lerp(coverage(l, t), coverage(l + 1, t), fx),
                    std::lerp(coverage(l, t + 1), coverage(l + 1, t + 1), fx),
                    fy);
            } else if (filter) {
                // The skin filter retains center coverage and interpolates
                // premultiplied neighbours, including across atlas cell boundaries.
                src.r = src.g = src.b = 0;
                if (src.a) {
                    double l = u - .5 * dxTex, t = v - .5 * dyTex;
                    double fx = l / dxTex - std::floor(l / dxTex),
                           fy = t / dyTex - std::floor(t / dyTex);
                    src.add(sample(l, t), (1 - fx) * (1 - fy));
                    src.add(sample(l + dxTex, t), fx * (1 - fy));
                    src.add(sample(l, t + dyTex), (1 - fx) * fy);
                    src.add(sample(l + dxTex, t + dyTex), fx * fy);
                }
            }
            row[x] = composite(row[x], src, tint, e.blend, filter && !glyph,
                               byteBlend);
        }
    }
}
} // namespace skin
