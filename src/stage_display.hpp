#pragma once
#include "note_renderer.hpp"
#include "gpu.hpp"
#include "video.hpp"
#include <cairo-xcb.h>
#include <map>
#include <memory>
#include <stop_token>
#include <string>
#include <set>

namespace play::detail {
using Surface = std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)>;
using Context = std::unique_ptr<cairo_t, decltype(&cairo_destroy)>;

struct Canvas {
    std::unique_ptr<xcb_connection_t, decltype(&xcb_disconnect)> connection{nullptr,
                                                                            xcb_disconnect};
    Surface output{nullptr, cairo_surface_destroy};
    Surface buffer;
    Context ctx{cairo_create(buffer.get()), cairo_destroy};
    cairo_t *c = ctx.get();
    bool dirty{};

    Canvas(uint32_t window, SDL_Point size, bool overlay);

    ~Canvas();

    void present(SDL_Point pixels, SDL_Rect view, SDL_Point size);

    void box(double x, double y, double w, double h, unsigned color, double alpha = 1);

    void label(int x, int y, int size, const std::string &text, unsigned color = 0xffffff);

    void paint(cairo_surface_t *src, const Element &e);

    void picture(const Image &image, const Element &e);
};

// The worker destroys the GPU before its retained sheets.
struct Backend {
    std::map<std::string, skin::Sheet> sheets;
    std::unique_ptr<skin::Gpu> gpu;

    skin::Sheet &loadSheet(const std::string &path);

    bool prepare(std::stop_token stop, uint32_t id, SDL_Point size, bool sync, bool sink,
                 const Selection &skin);
};

struct StageDisplay final : NoteSurface {
    Backend &backend;
    skin::Gpu *gpu;
    const Sink &sink;
    SDL_Point size;
    Canvas canvas;
    std::set<std::string> missing;
    skin::Target target{
        reinterpret_cast<uint32_t *>(cairo_image_surface_get_data(canvas.buffer.get())),
        size.x,
        size.y,
        cairo_image_surface_get_stride(canvas.buffer.get()) / 4,
        size.x / 1920.,
        size.y / 1080.,
        true,
        gpu};

    StageDisplay(Backend &backend, const Sink &sink, SDL_Point size, uint32_t id);

    void begin(SDL_Point pixels, SDL_Rect area);

    void overlay();

    void box(double x, double y, double w, double h, unsigned color, double alpha) override;

    void label(int x, int y, int size, const std::string &text) override;

    void finishGuides() override;

    bool drawTile(const Element &e) override;

    void drawMarker(const skin::Sheet &sheet, const Element &e) override;

    void sprite(const Element &e, Screen initial);

    void present(SDL_Point pixels, SDL_Rect area, const Selection &skin);
};
} // namespace play::detail
