#include "diagnostics.hpp"
#include "preview_renderer.hpp"
#include "presentation.hpp"
#include "prism.hpp"
#include "selection.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace {
// Luxe_Flat keeps drawing the outgoing modifier panel on timers 31–33 after release.
bool panelInView(const Selection &skin) {
    return std::ranges::any_of(skin.items(), [&](const Element &item) {
        return item.id.starts_with("default_optionpanel_option_panel") && item.tint.a &&
               item.x < skin.width() && item.x + item.w > 0;
    });
}
} // namespace

PreviewRenderer::PreviewRenderer(SDL_Window *window)
    : renderer(SDL_CreateRenderer(window, nullptr), SDL_DestroyRenderer) {
    if (!renderer) {
        throw std::runtime_error(SDL_GetError());
    }
}

PreviewRenderer::PreviewRenderer(SDL_Surface &target)
    : renderer(SDL_CreateSoftwareRenderer(&target), SDL_DestroyRenderer) {
    if (!renderer) {
        throw std::runtime_error(SDL_GetError());
    }
}

bool PreviewRenderer::present(const Selection &skin, const history::Lines &lines,
                              const std::string &heading, const prism::Notices &notices) {
    auto *r = renderer.get();
    int width, height;
    if (!SDL_GetRenderOutputSize(r, &width, &height)) {
        return false;
    }

    if (width <= 0 || height <= 0) {
        return true;
    }

    auto view = presentation::fit(width, height, skin.width(), skin.height());
    if (!SDL_SetRenderDrawColor(r, 0, 0, 0, 255) || !SDL_RenderClear(r) ||
        !SDL_SetRenderViewport(r, &view)) {
        return false;
    }

    width = view.w;
    height = view.h;
    if (!frame || frame->w != width || frame->h != height) {
        overlay.reset();
        frame.reset();
        surface.reset(SDL_CreateSurface(width, height, SDL_PIXELFORMAT_XRGB8888));
        if (!surface) {
            return false;
        }

        auto *buffer =
            cairo_image_surface_create_for_data(static_cast<unsigned char *>(surface->pixels),
                                                CAIRO_FORMAT_RGB24, width, height, surface->pitch);
        overlay.reset(cairo_create(buffer));
        cairo_surface_destroy(buffer);

        frame.reset(SDL_CreateTexture(r, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING,
                                      width, height));
        if (!frame) {
            return false;
        }
    }

    if (!SDL_FillSurfaceRect(surface.get(), nullptr, 0xff000000)) {
        return false;
    }

    double xs = double(width) / skin.width(), ys = double(height) / skin.height();
    skin::Target target{
        static_cast<uint32_t *>(surface->pixels), width, height, surface->pitch / 4, xs, ys};
    auto image = [&](const skin::Sheet &sheet, const Element &item) {
        if (item.sliderRange) {
            // Slider travel is quantized in viewport pixels before interpolation.
            auto cursor = item;
            cursor.y -= std::trunc(item.sliderRange * ys) * item.sliderPosition / ys;
            return target.draw(sheet, cursor);
        }

        if (!item.fit || !sheet.width || !sheet.height || item.w <= 0 || item.h <= 0) {
            return target.draw(sheet, item);
        }

        auto fitted = item;
        double w = item.sw < 0 ? sheet.width : item.sw, h = item.sh < 0 ? sheet.height : item.sh;
        if (w <= 0 || h <= 0) {
            return;
        }

        auto scale = std::min(item.w * xs / w, item.h * ys / h);
        fitted.w = w * scale / xs;
        fitted.h = h * scale / ys;
        fitted.x += (item.w - fitted.w) / 2;
        fitted.y += (item.h - fitted.h) / 2;
        target.draw(sheet, fitted);
    };
    for (const auto &item : skin.items()) {
        // Stage commands carry graph colors and sprite cells, not labels.
        if (item.kind == ElementKind::Timing || item.kind == ElementKind::Distribution ||
            item.kind == ElementKind::GaugeGraph || item.kind == ElementKind::Lane ||
            item.kind == ElementKind::LaneCell) {
            continue;
        }

        if (item.kind == ElementKind::Notes) {
            for (auto &cell : skin.items()) {
                if (cell.kind != ElementKind::LaneCell || !cell.id.starts_with("@lane:note") ||
                    cell.path.empty()) {
                    continue;
                }

                auto lane = std::ranges::find(skin.items(), "@lane:lane" + cell.id.substr(10),
                                              &Element::id);
                if (lane == skin.items().end()) {
                    continue;
                }

                auto note = cell;
                note.y += lane->h * (.12f + .09f * (cell.id.back() - '0'));
                image(sheets.try_emplace(cell.path, cell.path).first->second, note);
            }
            continue;
        }

        if (item.kind == ElementKind::EmptyDensity) {
            static const skin::Sheet empty(0xff000000u);
            target.draw(empty, item);
        } else if ((item.kind == ElementKind::Density || item.kind == ElementKind::Tempo) &&
                   skin.media()) {
            const auto &media = *skin.media();
            if (item.kind == ElementKind::Density && media.distribution) {
                target.draw(*media.distribution, item);
            }

            if (item.kind == ElementKind::Tempo && media.tempo) {
                int w = std::clamp(std::abs(item.w * xs), 1., 4096.);
                int h = std::clamp(std::abs(item.h * ys), 2., 4096.);
                if (tempo != media.tempo || graph.width != w || graph.height != h) {
                    graph = media.tempo->raster(w, h);
                    tempo = media.tempo;
                }
                target.draw(graph, item);
            }
        } else if (item.id == "-100" && skin.media() && skin.media()->stage) {
            image(*skin.media()->stage, item);
        } else if (item.id == "-110") {
            static const skin::Sheet black(0xff000000u);
            target.draw(black, item);
        } else if (!item.path.empty()) {
            auto [it, added] = sheets.try_emplace(item.path, item.path);
            if (added && it->second.pixels.empty()) {
                diagnostics::record("warn assets skin_png_load_failed");
                std::fprintf(stderr, "Cannot load skin PNG: %s\n", item.path.c_str());
            }
            image(it->second, item);
        }

        if (item.text.empty()) {
            continue;
        }

        text.draw(item.text, item.style, target, item.clip);
    }

    if (!lines.front().empty()) {
        auto scale = std::min(width / 960., height / 540.);
        auto panel = target;
        panel.scaleX = panel.scaleY = scale;
        float top = height / scale;
        panel.draw(skin::Sheet(0xff000000 | prism::panel),
                   Element{.x = 0, .y = top - 110, .w = 578, .h = 110, .sw = 1, .sh = 1});
        auto label = [&](const std::string &value, float y, prism::Color c) {
            text.draw(value,
                      {.size = 32,
                       .overflow = 1,
                       .color = {Uint8(c >> 16), Uint8(c >> 8), Uint8(c), 255},
                       .box = {14, top - y, 550, 15},
                       .filter = true},
                      panel);
        };
        label(heading, 21, prism::focus);
        for (size_t i = 0; i < lines.size(); i++) {
            label(lines[i], 41 + 20 * i, prism::text);
        }
    }

    if (!notices.items().empty() && !panelInView(skin)) {
        auto *buffer = cairo_get_target(overlay.get());
        cairo_surface_mark_dirty(buffer);
        messages.paint(overlay.get(), prism::Region::Selection, notices);
        cairo_surface_flush(buffer);
    }

    if (!SDL_UpdateTexture(frame.get(), nullptr, surface->pixels, surface->pitch) ||
        !SDL_RenderTexture(r, frame.get(), nullptr, nullptr)) {
        return false;
    }

    return SDL_RenderPresent(r);
}
