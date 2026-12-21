#include "text.hpp"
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
  auto match =
      own<FcPatternDestroy>(FcFontMatch(config.get(), request.get(), &result));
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
  std::unique_ptr<hb_font_t, decltype(&hb_font_destroy)> font{nullptr,
                                                              hb_font_destroy};
  Face(FT_Library library, const Source &source, int size) {
    FT_Face raw = nullptr;
    if (source.first.empty() ||
        FT_New_Face(library, source.first.c_str(), source.second, &raw))
      return;
    face.reset(raw);
    if (!FT_IS_SCALABLE(raw) || FT_Select_Charmap(raw, FT_ENCODING_UNICODE) ||
        FT_Set_Pixel_Sizes(raw, 0, size))
      return;
    font.reset(hb_ft_font_create_referenced(raw));
    hb_ft_font_set_load_flags(font.get(), FT_LOAD_DEFAULT);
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
        (cp >= 0xfe00 && cp <= 0xfe0f) || (cp >= 0xe0100 && cp <= 0xe01ef)) {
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

void check(bool success) {
  if (!success)
    throw std::runtime_error(SDL_GetError());
}
struct Bitmap {
  std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> texture{
      nullptr, SDL_DestroyTexture};
  int left = 0, top = 0;
  bool missing = false;
  Bitmap(SDL_Renderer *renderer, Face *face, unsigned id) {
    auto raw = face->face.get();
    if (FT_Load_Glyph(raw, id, FT_LOAD_RENDER)) {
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
    auto surface = own<SDL_DestroySurface>(
        SDL_CreateSurface(bits.width, bits.rows, SDL_PIXELFORMAT_RGBA32));
    check(bool(surface));
    for (unsigned y = 0; y < bits.rows; ++y) {
      auto *row = static_cast<Uint8 *>(surface->pixels) + y * surface->pitch;
      for (unsigned x = 0; x < bits.width; ++x) {
        row[4 * x] = row[4 * x + 1] = row[4 * x + 2] = 255;
        row[4 * x + 3] = bits.buffer[size_t(y) * bits.pitch + x];
      }
    }
    texture.reset(SDL_CreateTextureFromSurface(renderer, surface.get()));
    check(bool(texture));
  }
};
} // namespace

struct TextRenderer::Cache {
  SDL_Renderer *renderer;
  std::unique_ptr<FT_LibraryRec_, decltype(&FT_Done_FreeType)> library{
      nullptr, FT_Done_FreeType};
  Source fallback = systemFont();
  std::map<std::pair<Source, int>, Face> faces;
  std::map<std::pair<Face *, unsigned>, Bitmap> glyphs;
  explicit Cache(SDL_Renderer *r) : renderer(r) {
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

TextRenderer::TextRenderer(SDL_Renderer *renderer) {
  check(renderer != nullptr);
  cache = std::make_unique<Cache>(renderer);
}
TextRenderer::~TextRenderer() = default;
size_t TextRenderer::cachedGlyphs() const { return cache->glyphs.size(); }

TextMetrics TextRenderer::draw(const std::string &text, const TextStyle &style,
                               float xs, float ys, float height) {
  auto [x, y, w, h] = style.box;
  auto color = style.color;
  if (w <= 0 || h <= 0 || !color.a || text.empty())
    return {};
  int size = style.size > 0 ? std::min(style.size, 256)
                            : int(std::round(std::clamp(h, 1.f, 256.f)));
  auto &primary = cache->get({style.font, 0}, size);
  auto &fallback = cache->get(cache->fallback, size);
  auto line = shape(text, primary, fallback, size);
  float sy = h / size, sx = sy, width = 0;
  for (size_t i = 0; i < line.size();) {
    auto start = i;
    float advance = 0;
    do {
      advance += line[i++].advance * sy;
    } while (i < line.size() && line[start].cluster == line[i].cluster);
    if (style.overflow == 2 && width + advance > w) {
      line.resize(start);
      break;
    }
    width += advance;
  }
  if (style.overflow == 1 && width > w) {
    sx *= w / width;
    width = w;
  }
  float pen = x - (style.align == 2 ? width : style.align == 1 ? width / 2 : 0);
  TextMetrics result{pen, width, line.size(), 0};
  auto &base = primary.font ? primary : fallback;
  float baseline = height - (y + h / 2) * ys;
  if (base.font) {
    auto metrics = base.face->size->metrics;
    baseline += (metrics.ascender + metrics.descender) / 128.f * sy * ys;
  }
  auto *renderer = cache->renderer;
  if (style.background.a && width > 0) {
    auto bg = style.background;
    SDL_FRect panel{(pen - h * .1f) * xs, height - (y + h * 1.1f) * ys,
                    (width + h * .2f) * xs, h * 1.2f * ys};
    check(SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND));
    check(SDL_SetRenderDrawColor(renderer, bg.r, bg.g, bg.b, bg.a));
    check(SDL_RenderFillRect(renderer, &panel));
  }
  for (auto glyph : line) {
    auto *bitmap = glyph.id ? &cache->glyphs
                                   .try_emplace({glyph.face, glyph.id},
                                                renderer, glyph.face, glyph.id)
                                   .first->second
                            : nullptr;
    if (!bitmap || bitmap->missing) {
      ++result.boxes;
      SDL_FRect box{(pen + size * sx * .1f) * xs, height - (y + .9f * h) * ys,
                    size * sx * .8f * xs, h * .8f * ys};
      check(SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND));
      check(
          SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a));
      check(SDL_RenderRect(renderer, &box));
    } else if (auto *texture = bitmap->texture.get()) {
      SDL_FRect dst{(pen + (glyph.x + bitmap->left) * sx) * xs,
                    baseline - (glyph.y + bitmap->top) * sy * ys,
                    texture->w * sx * xs, texture->h * sy * ys};
      check(SDL_SetTextureColorMod(texture, color.r, color.g, color.b));
      check(SDL_SetTextureAlphaMod(texture, color.a));
      check(SDL_RenderTexture(renderer, texture, nullptr, &dst));
    }
    pen += glyph.advance * sx;
  }
  return result;
}
