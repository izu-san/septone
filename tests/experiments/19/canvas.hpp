// Canvas through present() from Septone 4ea6e68, retained for the isolated #19 control.
#pragma once
#include <SDL3/SDL.h>
#include <cairo-xcb.h>
#include <memory>
#include <stdexcept>
#include <cstdlib>

using Surface = std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)>;
using Context = std::unique_ptr<cairo_t, decltype(&cairo_destroy)>;

struct Canvas {
    std::unique_ptr<xcb_connection_t, decltype(&xcb_disconnect)> connection{nullptr,
                                                                            xcb_disconnect};
    Surface output{nullptr, cairo_surface_destroy};
    Surface buffer;
    Context ctx{cairo_create(buffer.get()), cairo_destroy};
    cairo_t *c = ctx.get();

    Canvas(uint32_t window, SDL_Point size)
        : buffer(cairo_image_surface_create(CAIRO_FORMAT_RGB24, size.x, size.y),
                 cairo_surface_destroy) {
        if (cairo_status(c)) {
            throw std::runtime_error("cannot create frame buffer");
        }

        cairo_scale(c, size.x / 1920., size.y / 1080.);
        if (!window) {
            return;
        }

        connection.reset(xcb_connect(nullptr, nullptr));
        auto x = connection.get();
        if (!x || xcb_connection_has_error(x)) {
            throw std::runtime_error("X11 unavailable");
        }

        std::unique_ptr<xcb_get_window_attributes_reply_t, decltype(&free)> attr(
            xcb_get_window_attributes_reply(x, xcb_get_window_attributes(x, window), nullptr),
            free);
        if (!attr) {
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
        throw std::runtime_error("missing X11 visual");
    }

    ~Canvas() {
        // Finish Cairo's cached device before closing this stage's XCB connection.
        if (output) {
            if (auto *device = cairo_surface_get_device(output.get())) {
                cairo_device_finish(device);
            }
        }
    }

    void present() {
        Context dst(cairo_create(output.get()), cairo_destroy);
        cairo_set_source_surface(dst.get(), buffer.get(), 0, 0);
        cairo_paint(dst.get());
        cairo_surface_flush(output.get());
        if (cairo_status(c) || cairo_status(dst.get()) || xcb_flush(connection.get()) <= 0) {
            throw std::runtime_error("display failed");
        }
    }
};
