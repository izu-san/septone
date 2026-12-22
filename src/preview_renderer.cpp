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
      !SDL_SetRenderDrawColor(r, 24, 26, 32, 255) || !SDL_RenderClear(r))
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
    if (dst.w <= 0 || dst.h <= 0 || dst.x >= width || dst.x + dst.w <= 0 ||
        dst.y >= height || dst.y + dst.h <= 0 || item.path.empty())
      return true;
    if (auto *tex = texture(item.path)) {
      SDL_FRect src{item.sx, item.sy, item.sw < 0 ? float(tex->w) : item.sw,
                    item.sh < 0 ? float(tex->h) : item.sh};
      auto color = item.style.color;
      if (!SDL_SetTextureAlphaMod(tex, color.a) ||
          !SDL_SetTextureColorMod(tex, color.r, color.g, color.b) ||
          !SDL_RenderTexture(r, tex, &src, &dst))
        return false;
    }
    return true;
  };
  const auto &items = skin.items();
  auto overlay = std::ranges::find(items, "-110", &Element::id);
  for (auto it = items.begin(); it != overlay; ++it)
    if (!layer(*it))
      return false;
  for (const auto &item : items) {
    if (item.text.empty())
      continue;
    try {
      text.draw(item.text, item.style, xScale, yScale, height);
    } catch (const std::runtime_error &error) {
      return SDL_SetError("%s", error.what());
    }
  }
  for (auto it = overlay; it != items.end(); ++it)
    if (!layer(*it))
      return false;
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
