#include "diagnostics.hpp"
#include "preview_renderer.hpp"
#include "presentation.hpp"
#include "prism.hpp"
#include "selection.hpp"
#include "settings.hpp"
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

PreviewRenderer::PreviewRenderer(SDL_Window *window) : window(window) {
    // Creating an SDL renderer can enqueue focus changes. Do this before accepting input.
    if (!SDL_GetNumberProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_X11_WINDOW_NUMBER,
                               0)) {
        renderer.reset(SDL_CreateRenderer(window, nullptr));
        if (!renderer) {
            throw std::runtime_error(SDL_GetError());
        }
    }
}

void PreviewRenderer::release() {
    if (gpu) {
        overlay.reset();
        surface.reset();
        uploaded = {};
        gpu.reset();
    }
}

void PreviewRenderer::synchronize(bool enabled) {
    if (sync != enabled) {
        release();
        sync = enabled;
        if (window && renderer) {
            SDL_SetRenderVSync(renderer.get(), sync);
        }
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
    try {
        try {
            return output(skin, lines, heading, notices);
        } catch (const skin::Gpu::UploadError &error) {
            // Selection loads sheets lazily. Retry the whole frame before any swap.
            diagnostics::record("warn video selection_gpu_failed_using_software");
            std::fprintf(stderr, "Selection upload failed: %s\n", error.what());
            return software() && output(skin, lines, heading, notices);
        }
    } catch (const std::exception &error) {
        return SDL_SetError("Selection rendering failed: %s", error.what());
    }
}

bool PreviewRenderer::software() {
    release();
    renderer.reset(SDL_CreateRenderer(window, nullptr));
    if (!renderer) {
        return false;
    }

    SDL_SetRenderVSync(renderer.get(), sync);
    return true;
}

bool PreviewRenderer::bind(uint32_t id, SDL_Rect view, int height) {
    if (!gpu || viewport.w != view.w || viewport.h != view.h) {
        release();
        try {
            gpu = std::make_unique<skin::Gpu>(id, view.w, view.h, sync);
        } catch (const std::exception &error) {
            diagnostics::record("warn video selection_gpu_failed_using_software");
            std::fprintf(stderr, "Selection GPU unavailable: %s\n", error.what());
            return false;
        }
    }

    viewport = view;
    gpu->viewport(view.x, height - view.y - view.h, view.w, view.h);
    return true;
}

bool PreviewRenderer::prepare(int &width, int &height, int designWidth, int designHeight) {
    if (window && !renderer) {
        if (!SDL_GetWindowSizeInPixels(window, &width, &height)) {
            return false;
        }
        auto view = presentation::fit(width, height, designWidth, designHeight);
        if (!view.w || !view.h) {
            viewport = {};
            return true;
        }
        auto id = SDL_GetNumberProperty(SDL_GetWindowProperties(window),
                                        SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
        if (id && designWidth == 1920 && designHeight == 1080 && bind(id, view, height)) {
            return true;
        }
        if (!software()) {
            return false;
        }
    }

    if (!SDL_GetRenderOutputSize(renderer.get(), &width, &height)) {
        return false;
    }
    viewport = presentation::fit(width, height, designWidth, designHeight);
    return true;
}

bool PreviewRenderer::buffer(int width, int height) {
    if (!surface || surface->w != width || surface->h != height) {
        overlay.reset();
        frame.reset();
        surface.reset(SDL_CreateSurface(width, height, SDL_PIXELFORMAT_ARGB8888));
        if (!surface) {
            return false;
        }
        auto *image = cairo_image_surface_create_for_data(
            static_cast<unsigned char *>(surface->pixels),
            gpu ? CAIRO_FORMAT_ARGB32 : CAIRO_FORMAT_RGB24, width, height, surface->pitch);
        overlay.reset(cairo_create(image));
        cairo_surface_destroy(image);
    }
    return SDL_FillSurfaceRect(surface.get(), nullptr, gpu ? 0 : 0xff000000);
}

bool PreviewRenderer::output(const Selection &skin, const history::Lines &lines,
                             const std::string &heading, const prism::Notices &notices) {
    int w, h;
    if (!prepare(w, h, skin.width(), skin.height())) {
        return false;
    }
    auto [x, y, width, height] = viewport;
    if (!width || !height) {
        return true;
    }
    auto *r = renderer.get();
    const bool notify = !notices.items().empty() && !panelInView(skin);
    if ((!gpu || (notify && uploaded != notices)) && !buffer(width, height)) {
        return false;
    }
    if (gpu) {
        gpu->begin();
    } else if (!SDL_SetRenderDrawColor(r, 0, 0, 0, 255) || !SDL_RenderClear(r) ||
               !SDL_SetRenderViewport(r, &viewport)) {
        return false;
    }

    skin::Target target{gpu ? nullptr : static_cast<uint32_t *>(surface->pixels),
                        width,
                        height,
                        gpu ? width : surface->pitch / 4,
                        double(width) / skin.width(),
                        double(height) / skin.height(),
                        false,
                        gpu.get()};
    compose(skin, target);
    historyPanel(lines, heading, target);
    if (notify) {
        paint(notices);
    }
    if (gpu) {
        gpu->present();
        return true;
    }
    if (!frame) {
        frame.reset(SDL_CreateTexture(r, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING,
                                      width, height));
    }
    return frame && SDL_UpdateTexture(frame.get(), nullptr, surface->pixels, surface->pitch) &&
           SDL_RenderTexture(r, frame.get(), nullptr, nullptr) && SDL_RenderPresent(r);
}

void PreviewRenderer::paint(const prism::Notices &notices) {
    if (gpu && notices == uploaded) {
        gpu->picture(nullptr, surface->w, surface->h, Element{.w = 1920, .h = 1080}, 3);
        return;
    }
    auto *image = cairo_get_target(overlay.get());
    cairo_surface_mark_dirty(image);
    messages.paint(overlay.get(), prism::Region::Selection, notices);
    cairo_surface_flush(image);
    if (gpu) {
        gpu->picture(static_cast<uint32_t *>(surface->pixels), surface->w, surface->h,
                     Element{.w = 1920, .h = 1080}, 3);
        uploaded = notices;
    }
}

void PreviewRenderer::drawImage(const skin::Sheet &sheet, const Element &item,
                                skin::Target target) {
    auto xs = target.scaleX, ys = target.scaleY;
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
    if (!viewport.w || !viewport.h) {
        return;
    }

    auto scale = std::min(item.w * xs / w, item.h * ys / h);
    fitted.w = w * scale / xs;
    fitted.h = h * scale / ys;
    fitted.x += (item.w - fitted.w) / 2;
    fitted.y += (item.h - fitted.h) / 2;
    target.draw(sheet, fitted);
}

void PreviewRenderer::drawNotes(const Selection &skin, skin::Target target) {
    for (auto &cell : skin.items()) {
        if (cell.kind != ElementKind::LaneCell || !cell.id.starts_with("@lane:note") ||
            cell.path.empty()) {
            continue;
        }

        auto lane =
            std::ranges::find(skin.items(), "@lane:lane" + cell.id.substr(10), &Element::id);
        if (lane == skin.items().end()) {
            continue;
        }

        auto note = cell;
        note.y += lane->h * (.12f + .09f * (cell.id.back() - '0'));
        auto &sheet = sheets.try_emplace(cell.path, cell.path).first->second;
        if (gpu) {
            gpu->retain(sheet);
        }
        drawImage(sheet, note, target);
    }
}

void PreviewRenderer::compose(const Selection &skin, skin::Target target) {
    auto xs = target.scaleX, ys = target.scaleY;
    for (const auto &item : skin.items()) {
        // Stage commands carry graph colors and sprite cells, not labels.
        if (item.kind == ElementKind::Timing || item.kind == ElementKind::Distribution ||
            item.kind == ElementKind::GaugeGraph || item.kind == ElementKind::Lane ||
            item.kind == ElementKind::LaneCell) {
            continue;
        }

        if (item.kind == ElementKind::Notes) {
            drawNotes(skin, target);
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
            drawImage(*skin.media()->stage, item, target);
        } else if (item.id == "-110") {
            static const skin::Sheet black(0xff000000u);
            target.draw(black, item);
        } else if (!item.path.empty()) {
            auto [it, added] = sheets.try_emplace(item.path, item.path);
            if (added && it->second.pixels.empty()) {
                diagnostics::record("warn assets skin_png_load_failed");
                std::fprintf(stderr, "Cannot load skin PNG: %s\n", item.path.c_str());
            }
            if (gpu) {
                gpu->retain(it->second);
            }
            drawImage(it->second, item, target);
        }

        if (item.text.empty()) {
            continue;
        }

        text.draw(item.text, item.style, target, item.clip);
    }
}

void PreviewRenderer::historyPanel(const history::Lines &lines, const std::string &heading,
                                   skin::Target target) {
    auto width = target.width, height = target.height;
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
}

bool PreviewRenderer::settingsScreen(const settings::Editor &editor) try {
    int w, h;
    if (!prepare(w, h, 1920, 1080)) {
        return false;
    }

    if (!viewport.w || !viewport.h) {
        return true;
    }

    double factor = std::min(w / 960., h / 540.);
    auto frame = settings::render(editor, factor);
    if (!frame) {
        return false;
    }

    if (gpu) {
        // Settings and notices share the overlay texture.
        uploaded = {};
        try {
            gpu->begin(prism::background);
            const bool resize = frame->w != viewport.w || frame->h != viewport.h;
            gpu->picture(static_cast<uint32_t *>(frame->pixels), frame->w, frame->h,
                         Element{.w = 1920, .h = 1080, .filter = resize}, 3);
            gpu->present();
            return true;
        } catch (const skin::Gpu::UploadError &error) {
            diagnostics::record("warn video selection_gpu_failed_using_software");
            std::fprintf(stderr, "Settings upload failed: %s\n", error.what());
            if (!software()) {
                return false;
            }
        }
    }

    auto *r = renderer.get();
    if (!SDL_SetRenderViewport(r, nullptr)) {
        return false;
    }
    Texture texture(SDL_CreateTextureFromSurface(r, frame.get()), SDL_DestroyTexture);
    if (!texture) {
        return false;
    }

    float scale = static_cast<float>(factor);
    SDL_FRect dst{(w - 960 * scale) / 2, (h - 540 * scale) / 2, 960 * scale, 540 * scale};
    constexpr auto rgb = prism::background;
    return SDL_SetRenderDrawColor(r, rgb >> 16, (rgb >> 8) & 255, rgb & 255, 255) &&
           SDL_RenderClear(r) && SDL_RenderTexture(r, texture.get(), nullptr, &dst) &&
           SDL_RenderPresent(r);
} catch (const std::exception &error) {
    return SDL_SetError("Settings rendering failed: %s", error.what());
}
