#include "preview_renderer.hpp"
#include "selection.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <png.h>
#include <stdexcept>

namespace {
struct Image {
  png_image data{};
  Image() { data.version = PNG_IMAGE_VERSION; }
  ~Image() { png_image_free(&data); }
};
SDL_Texture *decode(SDL_Renderer *renderer, const std::string &path) {
  Image image;
  auto &png = image.data;
  if (!png_image_begin_read_from_file(&png, path.c_str()) || png.width > 8192 ||
      png.height > 8192)
    return nullptr;
  png.format = PNG_FORMAT_RGBA;
  std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface(
      SDL_CreateSurface(png.width, png.height, SDL_PIXELFORMAT_RGBA32),
      SDL_DestroySurface);
  if (!surface || !png_image_finish_read(&png, nullptr, surface->pixels,
                                         surface->pitch, nullptr))
    return nullptr;
  return SDL_CreateTextureFromSurface(renderer, surface.get());
}
} // namespace

PreviewRenderer::PreviewRenderer(SDL_Window *window)
    : renderer(SDL_CreateRenderer(window, nullptr), SDL_DestroyRenderer),
      text(renderer.get()) {
  if (!renderer)
    throw std::runtime_error(SDL_GetError());
}

PreviewRenderer::PreviewRenderer(SDL_Surface &target)
    : renderer(SDL_CreateSoftwareRenderer(&target), SDL_DestroyRenderer),
      text(renderer.get()) {
  if (!renderer)
    throw std::runtime_error(SDL_GetError());
}

SDL_Texture *PreviewRenderer::texture(const std::string &path) {
  auto [it, created] = textures.try_emplace(path, nullptr, SDL_DestroyTexture);
  if (created) {
    it->second.reset(decode(renderer.get(), path));
    if (!it->second)
      std::fprintf(stderr, "Cannot load skin PNG: %s\n", path.c_str());
  }
  return it->second.get();
}

bool PreviewRenderer::present(const Selection &skin,
                              const history::Lines &lines,
                              const std::string &heading,
                              const std::string &footer) {
  auto *r = renderer.get();
  int width, height;
  if (!SDL_GetRenderOutputSize(r, &width, &height) ||
      !SDL_SetRenderDrawColor(r, 0, 0, 0, 255) || !SDL_RenderClear(r))
    return false;
  float xScale = width / skin.width(), yScale = height / skin.height();
  auto layer = [&](const Element &item) {
    SDL_FRect dst{item.x * xScale, height - (item.y + item.h) * yScale,
                  item.w * xScale, item.h * yScale};
    if (item.id == "-110") {
      return SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND) &&
             SDL_SetRenderDrawColor(r, 0, 0, 0, item.style.color.a) &&
             SDL_RenderFillRect(r, &dst);
    }
    if (dst.w <= 0 || dst.h <= 0 || item.path.empty())
      return true;
    if (auto *tex = texture(item.path)) {
      SDL_FRect src{item.sx, item.sy, item.sw < 0 ? float(tex->w) : item.sw,
                    item.sh < 0 ? float(tex->h) : item.sh};
      auto color = item.style.color;
      auto blend = item.blend == 2   ? SDL_BLENDMODE_ADD
                   : item.blend == 4 ? SDL_BLENDMODE_MOD
                                     : SDL_BLENDMODE_BLEND;
      auto mode = item.filter ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST;
      if (!SDL_SetTextureAlphaMod(tex, color.a) ||
          !SDL_SetTextureColorMod(tex, color.r, color.g, color.b) ||
          !SDL_SetTextureBlendMode(tex, blend) ||
          !SDL_SetTextureScaleMode(tex, mode))
        return false;
      if (!item.angle)
        return SDL_RenderTexture(r, tex, &src, &dst);
      auto pivot = item.pivot();
      SDL_FPoint origin{pivot.x * dst.w, pivot.y * dst.h};
      return SDL_RenderTextureRotated(r, tex, &src, &dst, -item.angle, &origin,
                                      SDL_FLIP_NONE);
    }
    return true;
  };
  for (const auto &item : skin.items()) {
    auto c = item.clip;
    bool clipped = c.w > 0 && c.h > 0;
    if (clipped) {
      auto pixel = [](float n) {
        return int(std::lround(std::clamp(n, -1.e8f, 1.e8f)));
      };
      SDL_Rect rect{pixel(c.x * xScale),
                    height - pixel(c.y * yScale) - pixel(c.h * yScale),
                    pixel(c.w * xScale), pixel(c.h * yScale)};
      if (rect.w <= 0 || rect.h <= 0)
        continue;
      if (!SDL_SetRenderClipRect(r, &rect))
        return false;
    }
    bool ok = layer(item);
    if (ok && !item.text.empty()) {
      try {
        text.draw(item.text, item.style, xScale, yScale, height);
      } catch (const std::runtime_error &error) {
        ok = SDL_SetError("%s", error.what());
      }
    }
    if ((clipped && !SDL_SetRenderClipRect(r, nullptr)) || !ok)
      return false;
  }
  if (!lines.front().empty()) {
    SDL_FRect panel{0, 0, float(width), 92};
    if (!SDL_SetRenderDrawColor(r, 10, 17, 34, 255) ||
        !SDL_RenderFillRect(r, &panel) ||
        !SDL_SetRenderDrawColor(r, 238, 244, 255, 255))
      return false;
    if (!SDL_RenderDebugText(r, 16, 10, heading.c_str()))
      return false;
    for (size_t i = 0; i < lines.size(); i++)
      if (!SDL_RenderDebugText(r, 16, 29 + i * 16, lines[i].c_str()))
        return false;
  }
  if (!footer.empty()) {
    SDL_FRect bar{0, float(height - 22), float(width), 22};
    if (!SDL_SetRenderDrawColor(r, 10, 17, 34, 255) ||
        !SDL_RenderFillRect(r, &bar) ||
        !SDL_SetRenderDrawColor(r, 238, 244, 255, 255) ||
        !SDL_RenderDebugText(r, 16, height - 15, footer.c_str()))
      return false;
  }
  return SDL_RenderPresent(r);
}
