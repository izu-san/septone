#include "diagnostics.hpp"
#include "stage_display.hpp"
#include <cstdio>
#include <numbers>
#include <stdexcept>

namespace play::detail {

Canvas::Canvas(uint32_t window, SDL_Point size, bool overlay)
    : buffer(cairo_image_surface_create(overlay ? CAIRO_FORMAT_ARGB32 : CAIRO_FORMAT_RGB24, size.x,
                                        size.y),
             cairo_surface_destroy) {
    if (cairo_status(c)) {
        diagnostics::record("error video framebuffer_failed");
        throw std::runtime_error("cannot create frame buffer");
    }

    cairo_scale(c, size.x / 1920., size.y / 1080.);
    if (!window) {
        return;
    }

    connection.reset(xcb_connect(nullptr, nullptr));
    auto x = connection.get();
    if (!x || xcb_connection_has_error(x)) {
        diagnostics::record("error video x11_connect_failed");
        throw std::runtime_error("X11 unavailable");
    }

    std::unique_ptr<xcb_get_window_attributes_reply_t, decltype(&free)> attr(
        xcb_get_window_attributes_reply(x, xcb_get_window_attributes(x, window), nullptr), free);
    if (!attr) {
        diagnostics::record("error video x11_window_unavailable");
        throw std::runtime_error("window unavailable");
    }

    for (auto s = xcb_setup_roots_iterator(xcb_get_setup(x)); s.rem; xcb_screen_next(&s)) {
        for (auto d = xcb_screen_allowed_depths_iterator(s.data); d.rem; xcb_depth_next(&d)) {
            for (auto v = xcb_depth_visuals_iterator(d.data); v.rem; xcb_visualtype_next(&v)) {
                if (v.data->visual_id == attr->visual) {
                    output.reset(cairo_xcb_surface_create(x, window, v.data, size.x, size.y));

                    return;
                }
            }
        }
    }
    diagnostics::record("error video x11_visual_missing");
    throw std::runtime_error("missing X11 visual");
}

Canvas::~Canvas() {
    // Finish Cairo's cached device before closing this stage's XCB connection.
    if (output) {
        if (auto *device = cairo_surface_get_device(output.get())) {
            cairo_device_finish(device);
        }
    }
}

void Canvas::present(SDL_Point pixels, SDL_Rect view, SDL_Point size) {
    cairo_xcb_surface_set_size(output.get(), pixels.x, pixels.y);
    Context dst(cairo_create(output.get()), cairo_destroy);
    // Stage the letterbox and scaled frame together so X never exposes the clear.
    cairo_push_group_with_content(dst.get(), CAIRO_CONTENT_COLOR);
    cairo_set_source_rgb(dst.get(), 0, 0, 0);
    cairo_paint(dst.get());
    cairo_translate(dst.get(), view.x, view.y);
    cairo_scale(dst.get(), double(view.w) / size.x, double(view.h) / size.y);
    cairo_set_source_surface(dst.get(), buffer.get(), 0, 0);
    cairo_paint(dst.get());
    cairo_pop_group_to_source(dst.get());
    cairo_set_operator(dst.get(), CAIRO_OPERATOR_SOURCE);
    cairo_paint(dst.get());
    cairo_surface_flush(output.get());
    if (cairo_status(c) || cairo_status(dst.get()) || xcb_flush(connection.get()) <= 0) {
        diagnostics::record("error video x11_present_failed");
        throw std::runtime_error("display failed");
    }
}

void Canvas::box(double x, double y, double w, double h, unsigned color, double alpha) {
    dirty = true;
    cairo_set_source_rgba(c, (color >> 16) / 255., ((color >> 8) & 255) / 255.,
                          (color & 255) / 255., alpha);
    cairo_rectangle(c, x, y, w, h);
    cairo_fill(c);
}

void Canvas::label(int x, int y, int size, const std::string &text, unsigned color) {
    dirty = true;
    cairo_set_font_size(c, size);
    cairo_move_to(c, x, y);
    cairo_set_source_rgb(c, (color >> 16) / 255., ((color >> 8) & 255) / 255.,
                         (color & 255) / 255.);
    cairo_show_text(c, text.c_str());
}

void Canvas::paint(cairo_surface_t *src, const Element &e) {
    double w = e.sw > 0 ? e.sw : cairo_image_surface_get_width(src);
    double h = e.sh > 0 ? e.sh : cairo_image_surface_get_height(src);
    if (w <= 0 || h <= 0 || e.w <= 0 || e.h <= 0) {
        return;
    }

    cairo_save(c);
    if (e.clip.w > 0 && e.clip.h > 0) {
        cairo_rectangle(c, e.clip.x, 1080 - e.clip.y - e.clip.h, e.clip.w, e.clip.h);
        cairo_clip(c);
    }
    cairo_translate(c, e.x, 1080 - e.y - e.h);
    if (e.angle) {
        auto pivot = e.pivot();
        cairo_translate(c, pivot.x * e.w, pivot.y * e.h);
        cairo_rotate(c, -e.angle * std::numbers::pi / 180);
        cairo_translate(c, -pivot.x * e.w, -pivot.y * e.h);
    }
    cairo_scale(c, e.w / w, e.h / h);
    cairo_rectangle(c, 0, 0, w, h);
    cairo_clip(c);
    cairo_set_source_surface(c, src, -e.sx, -e.sy);
    auto filter = e.filter ? CAIRO_FILTER_BILINEAR : CAIRO_FILTER_NEAREST;
    cairo_pattern_set_filter(cairo_get_source(c), filter);
    if (e.blend == 2) {
        cairo_set_operator(c, CAIRO_OPERATOR_ADD);
    }

    if (e.blend == 4) {
        cairo_set_operator(c, CAIRO_OPERATOR_MULTIPLY);
    }
    cairo_paint_with_alpha(c, e.tint.a / 255.);
    cairo_restore(c);
}

void Canvas::picture(const Image &image, const Element &e) {
    if (!image) {
        return;
    }

    Surface src(cairo_image_surface_create_for_data(
                    reinterpret_cast<unsigned char *>(image->data.data()), CAIRO_FORMAT_ARGB32,
                    image->width, image->height, image->width * 4),
                cairo_surface_destroy);
    paint(src.get(), e);
}

skin::Sheet &Backend::loadSheet(const std::string &path) {
    auto [it, added] = sheets.try_emplace(path, path);
    if (added && gpu) {
        gpu->retain(it->second);
    }

    return it->second;
}

bool Backend::prepare(std::stop_token stop, uint32_t id, SDL_Point size, bool sync, bool sink,
                      const Selection &skin) {
    try {
        gpu = std::make_unique<skin::Gpu>(sink ? 0 : id, size.x, size.y, sync);
        // Preload declared sources before the session starts its song clock.
        for (const auto &path : skin.gameSheets()) {
            if (stop.stop_requested()) {
                return false;
            }

            loadSheet(path);
        }
        diagnostics::record("info video gpu");
    } catch (const std::exception &error) {
        gpu.reset();
        if (sink) {
            throw;
        }

        diagnostics::record("warn video gpu_failed_using_software");
        std::fprintf(stderr, "GPU unavailable, using software: %s\n", error.what());
    }
    return true;
}

StageDisplay::StageDisplay(Backend &backend, const Sink &sink, SDL_Point size, uint32_t id)
    : backend(backend), gpu(backend.gpu.get()), sink(sink), size(size),
      canvas(sink || gpu ? 0 : id, size, bool(gpu)) {
}

void StageDisplay::begin(SDL_Point pixels, SDL_Rect area) {
    if (gpu) {
        if (!sink) {
            gpu->viewport(area.x, pixels.y - area.y - area.h, area.w, area.h);
        }
        gpu->begin();
    } else {
        canvas.box(0, 0, 1920, 1080, 0);
    }
}

void StageDisplay::overlay() {
    if (!gpu || !canvas.dirty) {
        return;
    }

    cairo_surface_flush(canvas.buffer.get());
    Element full{};
    full.w = 1920;
    full.h = 1080;
    gpu->picture(reinterpret_cast<uint32_t *>(cairo_image_surface_get_data(canvas.buffer.get())),
                 size.x, size.y, full, 3);
    cairo_save(canvas.c);
    cairo_set_operator(canvas.c, CAIRO_OPERATOR_CLEAR);
    cairo_paint(canvas.c);
    cairo_restore(canvas.c);
    canvas.dirty = false;
}

void StageDisplay::box(double x, double y, double w, double h, unsigned color, double alpha) {
    canvas.box(x, y, w, h, color, alpha);
}

void StageDisplay::label(int x, int y, int size, const std::string &text) {
    canvas.label(x, y, size, text);
}

void StageDisplay::finishGuides() {
    cairo_surface_flush(canvas.buffer.get());
    overlay();
}

bool StageDisplay::drawTile(const Element &e) {
    auto &sheet = backend.loadSheet(e.path);
    if (sheet.pixels.empty()) {
        if (missing.insert(e.path).second) {
            diagnostics::record("warn assets lane_sheet_missing");
            std::fprintf(stderr, "Missing lane sheet for %s\n", e.id.c_str());
        }

        return false;
    }

    target.draw(sheet, e);
    return true;
}

void StageDisplay::drawMarker(const skin::Sheet &sheet, const Element &e) {
    target.draw(sheet, e);
}

void StageDisplay::sprite(const Element &e, Screen initial) {
    const auto &path = e.path;
    if (path.empty()) {
        return;
    }

    auto &sheet = backend.loadSheet(path);
    if (sheet.pixels.empty()) {
        if (e.id != "bg") {
            if (missing.insert(path).second) {
                diagnostics::record("warn assets skin_sheet_missing");
                std::fprintf(stderr, "Missing skin sheet for %s\n", e.id.c_str());
            }
            return;
        }

        diagnostics::record("error assets required_background_missing");
        throw std::runtime_error("missing skin image: " + e.id);
    }

    if (e.sliderRange && e.sliderPosition && initial == Screen::Game) {
        auto part = e;
        part.y -= int(e.sliderRange * target.scaleY) * e.sliderPosition / target.scaleY;
        target.draw(sheet, part);
        return;
    }

    target.draw(sheet, e);
}

void StageDisplay::present(SDL_Point pixels, SDL_Rect area, const Selection &skin) {
    overlay();
    if (gpu) {
        if (sink) {
            auto pixels = gpu->read();
            sink(pixels, skin);
        } else {
            gpu->present();
        }
    } else if (sink) {
        cairo_surface_flush(canvas.buffer.get());
        sink({reinterpret_cast<const uint32_t *>(cairo_image_surface_get_data(canvas.buffer.get())),
              size_t(size.x) * size.y},
             skin);
    } else {
        canvas.present(pixels, area, size);
    }
}
} // namespace play::detail
