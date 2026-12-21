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
    : renderer(SDL_CreateRenderer(window, nullptr), SDL_DestroyRenderer) {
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

bool PreviewRenderer::present(const Selection &skin) {
  auto *r = renderer.get();
  int width, height;
  if (!SDL_GetRenderOutputSize(r, &width, &height) ||
      !SDL_SetRenderDrawColor(r, 24, 26, 32, 255) || !SDL_RenderClear(r))
    return false;
  float xScale = width / skin.width(), yScale = height / skin.height();
  for (const auto &item : skin.items()) {
    SDL_FRect dst{item.x * xScale, height - (item.y + item.h) * yScale,
                  item.w * xScale, item.h * yScale};
    if (dst.w <= 0 || dst.h <= 0 || dst.x >= width || dst.x + dst.w <= 0 ||
        dst.y >= height || dst.y + dst.h <= 0 || item.path.empty())
      continue;
    if (auto *tex = texture(item.path)) {
      SDL_FRect src{item.sx, item.sy, item.sw < 0 ? float(tex->w) : item.sw,
                    item.sh < 0 ? float(tex->h) : item.sh};
      if (!SDL_RenderTexture(r, tex, &src, &dst))
        return false;
    }
  }
  for (const auto &item : skin.items()) {
    if (item.text.empty())
      continue;
    float scale = std::clamp(std::floor(item.h * yScale / 11), 1.f, 4.f);
    float x = item.x * xScale / scale;
    if (item.align == 2)
      x -= 8 * item.text.size();
    else
      x += 12;
    float y = (height - (item.y + item.h / 2) * yScale) / scale - 4;
    if (!SDL_SetRenderScale(r, scale, scale))
      return false;
    if (item.align == 2) {
      SDL_FRect label{x - 2, y - 2, 8.f * item.text.size() + 4, 12};
      if (!SDL_SetRenderDrawColor(r, 10, 14, 24, 255) ||
          !SDL_RenderFillRect(r, &label))
        return false;
    }
    if (!SDL_SetRenderDrawColor(r, 10, 14, 24, 255) ||
        !SDL_RenderDebugText(r, x + 1, y + 1, item.text.c_str()) ||
        !SDL_SetRenderDrawColor(r, 255, item.selected ? 210 : 255,
                                item.selected ? 65 : 255, 255) ||
        !SDL_RenderDebugText(r, x, y, item.text.c_str()))
      return false;
  }
  return SDL_SetRenderScale(r, 1, 1) && SDL_RenderPresent(r);
}
