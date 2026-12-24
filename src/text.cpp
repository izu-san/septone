#include "gpu.hpp"
#include "text.hpp"
#include "bitmap_font.hpp"
#include "selection.hpp"
#include <algorithm>
#include <cmath>
#include <fontconfig/fontconfig.h>
#include <hb-ft.h>
#include <limits>
#include <map>
#include <stdexcept>
#include <vector>

namespace {
template <auto Release, class T> auto own(T *p) {
    return std::unique_ptr<T, decltype(Release)>(p, Release);
}

using Source = std::pair<std::string, int>;

Source systemFont() {
    auto config = own<FcConfigDestroy>(FcInitLoadConfigAndFonts());
    auto request = own<FcPatternDestroy>(FcNameParse(
        reinterpret_cast<const FcChar8 *>("Noto Sans CJK JP,sans:lang=ja")));
    if (!config || !request)
        return {};
    FcConfigSubstitute(config.get(), request.get(), FcMatchPattern);
    FcDefaultSubstitute(request.get());
    FcResult result;
    auto match = own<FcPatternDestroy>(
        FcFontMatch(config.get(), request.get(), &result));
    FcChar8 *path;
    int index = 0;
    if (!match ||
        FcPatternGetString(match.get(), FC_FILE, 0, &path) != FcResultMatch)
        return {};
    FcPatternGetInteger(match.get(), FC_INDEX, 0, &index);
    return {reinterpret_cast<char *>(path), index};
}

struct Face {
    std::unique_ptr<FT_FaceRec, decltype(&FT_Done_Face)> face{nullptr,
                                                              FT_Done_Face};
    std::unique_ptr<hb_font_t, decltype(&hb_font_destroy)> font{
        nullptr, hb_font_destroy};
    int capHeight{};

    Face(FT_Library library, const Source &source, int size) {
        FT_Face raw = nullptr;
        if (source.first.empty() ||
            FT_New_Face(library, source.first.c_str(), source.second, &raw))
            return;
        face.reset(raw);
        if (!FT_IS_SCALABLE(raw) ||
            FT_Select_Charmap(raw, FT_ENCODING_UNICODE) ||
            FT_Set_Pixel_Sizes(raw, 0, size))
            return;
        font.reset(hb_ft_font_create_referenced(raw));
        hb_ft_font_set_load_flags(font.get(), FT_LOAD_FORCE_AUTOHINT);
        capHeight = size;
        if (FT_Get_Char_Index(raw, 'M') &&
            !FT_Load_Char(raw, 'M', FT_LOAD_RENDER | FT_LOAD_FORCE_AUTOHINT))
            capHeight = raw->glyph->bitmap.rows;
    }

    bool covers(Uint32 cp) const {
        return font && FT_Get_Char_Index(face.get(), cp);
    }
};

struct Glyph {
    Face *face;
    unsigned id, cluster;
    float advance, x, y;
};

std::vector<Glyph> shape(const std::string &text, Face &primary, Face &fallback,
                         int size) {
    std::vector<Glyph> line;
    auto buffer = own<hb_buffer_destroy>(hb_buffer_create());
    auto *b = buffer.get();
    Face *run = nullptr;
    hb_script_t script = HB_SCRIPT_UNKNOWN;
    auto flush = [&] {
        if (!run)
            return;
        hb_buffer_set_content_type(b, HB_BUFFER_CONTENT_TYPE_UNICODE);
        hb_buffer_set_direction(b, HB_DIRECTION_LTR);
        hb_buffer_set_language(b, hb_language_from_string("ja", -1));
        hb_buffer_set_script(b, script);
        hb_shape(run->font.get(), b, nullptr, 0);
        unsigned count;
        auto *infos = hb_buffer_get_glyph_infos(b, &count);
        auto *positions = hb_buffer_get_glyph_positions(b, nullptr);
        for (unsigned i = 0; i < count; ++i) {
            auto pos = positions[i];
            auto id = infos[i].codepoint;
            line.push_back({run, id, infos[i].cluster,
                            id ? pos.x_advance / 64.f : float(size),
                            pos.x_offset / 64.f, pos.y_offset / 64.f});
        }
        hb_buffer_clear_contents(b);
    };
    if (text.size() > std::numeric_limits<int>::max())
        throw std::length_error("Skin text exceeds HarfBuzz input length");
    auto decoded = own<hb_buffer_destroy>(hb_buffer_create());
    int bytes = static_cast<int>(text.size());
    hb_buffer_add_utf8(decoded.get(), text.data(), bytes, 0, bytes);
    if (!hb_buffer_allocation_successful(decoded.get()))
        throw std::bad_alloc();
    unsigned length = 0;
    auto *scalars = hb_buffer_get_glyph_infos(decoded.get(), &length);
    unsigned cluster = 0;
    for (unsigned i = 0; i < length; ++i) {
        auto cp = scalars[i].codepoint;
        // Keep selectors and invisible formatting controls with their base.
        // HarfBuzz can apply variants even without a standalone cmap entry.
        if (hb_unicode_general_category(hb_unicode_funcs_get_default(), cp) ==
                HB_UNICODE_GENERAL_CATEGORY_FORMAT ||
            (cp >= 0xfe00 && cp <= 0xfe0f) ||
            (cp >= 0xe0100 && cp <= 0xe01ef)) {
            if (run)
                hb_buffer_add(b, cp, cluster - 1);
            continue;
        }
        Face *face = primary.covers(cp)    ? &primary
                     : fallback.covers(cp) ? &fallback
                                           : nullptr;
        auto next = hb_unicode_script(hb_unicode_funcs_get_default(), cp);
        if (next == HB_SCRIPT_COMMON || next == HB_SCRIPT_INHERITED)
            next = script;
        if (run != face || script != next) {
            flush();
            run = face;
            script = next;
        }
        if (run)
            hb_buffer_add(b, cp, cluster);
        else
            line.push_back({nullptr, 0, cluster, float(size), 0, 0});
        ++cluster;
    }
    flush();
    return line;
}

struct Bitmap {
    skin::Sheet mask{0};
    int left = 0, top = 0;
    bool missing = false;

    Bitmap(Face *face, unsigned id) {
        mask.pixels.clear();
        auto raw = face->face.get();
        if (FT_Load_Glyph(raw, id, FT_LOAD_RENDER | FT_LOAD_FORCE_AUTOHINT)) {
            missing = true;
            return;
        }
        auto slot = raw->glyph;
        auto &bits = slot->bitmap;
        if (!bits.width || !bits.rows)
            return;
        if (bits.pixel_mode != FT_PIXEL_MODE_GRAY || bits.width > 2048 ||
            bits.rows > 2048 || bits.pitch < int(bits.width)) {
            missing = true;
            return;
        }
        left = slot->bitmap_left;
        top = slot->bitmap_top;
        mask.width = bits.width;
        mask.height = bits.rows;
        mask.pixels.resize(size_t(bits.width) * bits.rows);
        for (unsigned y = 0; y < bits.rows; ++y) {
            for (unsigned x = 0; x < bits.width; ++x) {
                auto coverage = bits.buffer[size_t(y) * bits.pitch + x] / 255.;
                double opacity = std::pow(coverage, 1.8);
                mask.pixels[y * bits.width + x] =
                    0xffffffu |
                    (uint32_t(std::round(255 * opacity * (2 - opacity))) << 24);
            }
        }
    }
};
} // namespace

struct TextRenderer::Cache {
    std::unique_ptr<FT_LibraryRec_, decltype(&FT_Done_FreeType)> library{
        nullptr, FT_Done_FreeType};
    Source fallback = systemFont();
    std::map<std::string, skin::BitmapFont> bitmaps;
    std::map<std::pair<Source, int>, Face> faces;
    std::map<std::pair<Face *, unsigned>, Bitmap> glyphs;

    Cache() {
        FT_Library raw = nullptr;
        if (FT_Init_FreeType(&raw))
            throw std::runtime_error("Cannot initialize FreeType");
        library.reset(raw);
    }

    Face &get(const Source &source, int size) {
        return faces.try_emplace({source, size}, library.get(), source, size)
            .first->second;
    }
};

TextRenderer::TextRenderer() : cache(std::make_unique<Cache>()) {}

TextRenderer::~TextRenderer() = default;

size_t TextRenderer::cachedGlyphs() const { return cache->glyphs.size(); }

TextMetrics TextRenderer::draw(const std::string &text, const TextStyle &style,
                               skin::Target target, SDL_FRect clip) {
    float xs = target.scaleX, ys = target.scaleY, height = target.height;
    auto [x, y, w, h] = style.box;
    auto color = style.color;
    if (w <= 0 || h <= 0 || !color.a || text.empty())
        return {};
    if (style.font.ends_with(".fnt")) {
        auto &font =
            cache->bitmaps.try_emplace(style.font, style.font).first->second;
        if (auto result = font.draw(text, style, target, clip))
            return *result;
    }
    int size = style.size > 0 ? std::min(style.size, 256)
                              : int(std::round(std::clamp(h, 1.f, 256.f)));
    auto &primary = cache->get({style.font, 0}, size);
    auto &fallback = cache->get(cache->fallback, size);
    auto line = shape(text, primary, fallback, size);
    float sy = h / size, sx = sy, width = 0;
    auto raster = [&](const Glyph &g) -> Bitmap * {
        if (!g.id)
            return nullptr;
        return &cache->glyphs.try_emplace({g.face, g.id}, g.face, g.id)
                    .first->second;
    };
    // The first bearing and the final ink edge determine the layout width.
    // Advance only between glyphs and truncate only at cluster boundaries.
    float bearing = 0, cursor = 0;
    for (size_t i = 0; i < line.size();) {
        auto start = i;
        float extent = width;
        do {
            auto &g = line[i++];
            auto *bitmap = raster(g);
            float end = cursor + g.advance;
            if (bitmap && !bitmap->mask.pixels.empty()) {
                if (i == 1)
                    bearing = bitmap->left;
                end = cursor + g.x + bitmap->left + bitmap->mask.width;
            }
            extent = std::max(extent, (end - bearing) * sy);
            cursor += g.advance;
        } while (i < line.size() && line[start].cluster == line[i].cluster);
        if (style.overflow == 2 && extent > w) {
            line.resize(start);
            break;
        }
        width = extent;
    }
    if (style.overflow == 1 && width > w) {
        sx *= w / width;
        width = w;
    }
    float pen = x - (style.align == 2   ? width
                     : style.align == 1 ? width / 2
                                        : 0);
    TextMetrics result{pen, width, line.size(), 0};
    auto &base = primary.font ? primary : fallback;
    float baseline = height - (y + h) * ys + base.capHeight * sy * ys;
    // Keep the system fallback centered when a requested face is missing.
    if (!primary.font && fallback.font) {
        auto metrics = fallback.face->size->metrics;
        baseline = height - (y + h / 2) * ys +
                   (metrics.ascender + metrics.descender) / 128.f * sy * ys;
    }
    pen -= bearing * sx;
    Element quad{};
    quad.tint = color;
    quad.filter = style.filter;
    quad.sw = quad.sh = -1;
    quad.clip = {float(clip.x * xs), float(clip.y * ys), float(clip.w * xs),
                 float(clip.h * ys)};
    target.scaleX = target.scaleY = 1;
    auto paint = [&](const skin::Sheet &sheet, float left, float bottom,
                     float width, float height) {
        quad.x = std::round(left);
        quad.y = std::round(bottom);
        quad.w = std::round(width);
        quad.h = std::round(height);
        if (target.gpu)
            target.gpu->retain(sheet);
        target.draw(sheet, quad, true);
    };
    for (const auto &glyph : line) {
        auto *bitmap = raster(glyph);
        if (!bitmap || bitmap->missing) {
            ++result.boxes;
            static const skin::Sheet white(0xffffffffu);
            float l = (pen + size * sx * .1f) * xs, b = (y + h * .1f) * ys;
            float bw = size * sx * .8f * xs, bh = h * .8f * ys;
            paint(white, l, b, bw, 1);
            paint(white, l, b + bh - 1, bw, 1);
            paint(white, l, b, 1, bh);
            paint(white, l + bw - 1, b, 1, bh);
        } else if (!bitmap->mask.pixels.empty()) {
            auto &mask = bitmap->mask;
            float bottom =
                baseline + (mask.height - glyph.y - bitmap->top) * sy * ys;
            paint(mask, (pen + (glyph.x + bitmap->left) * sx) * xs,
                  height - bottom, mask.width * sx * xs, mask.height * sy * ys);
        }
        pen += glyph.advance * sx;
    }
    return result;
}
