#include "preview_renderer.hpp"
#include "settings.hpp"
#include <algorithm>
#include <cairo.h>
#include <cmath>
#include <format>
#include <numbers>

namespace settings {
namespace {
using Color = unsigned;
constexpr Color ink = 0x10101d, panel = 0x191927, edge = 0x313144,
                bright = 0xf5f4ff, muted = 0xaaaac3, lavender = 0xa998ff,
                dark = 0x19132d, tint = 0x282344, cap = 0x222233,
                white = 0xd9d7ee, black = 0x403f57;
constexpr Color spectrum[] = {0x65ecda, 0x5edcff, 0x629bff, 0x9989ff,
                              0xc586ff, 0xf08dca, 0xffab97};
constexpr double pi = std::numbers::pi;
enum Align { Left, Center, Right };

// Borrow the context and open editor only during a main-thread redraw.
struct Prism {
  cairo_t *c;
  const Editor &editor;
  const Options &draft;
  int item;
  void color(Color value) {
    cairo_set_source_rgb(c, (value >> 16) / 255., ((value >> 8) & 255) / 255.,
                         (value & 255) / 255.);
  }
  void stroke(Color value, double width) {
    color(value);
    cairo_set_line_width(c, width);
    cairo_stroke(c);
  }
  void line(double x, double y, double dx, double dy, Color value,
            double width) {
    cairo_move_to(c, x, y);
    cairo_rel_line_to(c, dx, dy);
    stroke(value, width);
  }
  void box(double x, double y, double w, double h, Color fill, double r = 0,
           Color border = 0) {
    if (!r)
      cairo_rectangle(c, x, y, w, h);
    else {
      cairo_new_sub_path(c);
      cairo_arc(c, x + w - r, y + r, r, -pi / 2, 0);
      cairo_arc(c, x + w - r, y + h - r, r, 0, pi / 2);
      cairo_arc(c, x + r, y + h - r, r, pi / 2, pi);
      cairo_arc(c, x + r, y + r, r, pi, 3 * pi / 2);
      cairo_close_path(c);
    }
    color(fill);
    cairo_fill_preserve(c);
    if (border)
      stroke(border, 1);
    else
      cairo_new_path(c);
  }
  void disk(double x, double y, double r, Color fill, Color border) {
    cairo_arc(c, x, y, r, 0, 2 * pi);
    color(fill);
    cairo_fill_preserve(c);
    stroke(border, 1.5);
  }
  void label(double x, double baseline, double width, double size,
             const std::string &s, Color value = bright, bool bold = false,
             Align align = Left) {
    if (s.empty())
      return;
    cairo_save(c);
    cairo_select_font_face(c, "Adwaita Sans", CAIRO_FONT_SLANT_NORMAL,
                           bold ? CAIRO_FONT_WEIGHT_BOLD
                                : CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(c, size);
    cairo_text_extents_t ext;
    cairo_text_extents(c, s.c_str(), &ext);
    double advance = std::max(1., ext.x_advance);
    cairo_translate(c, x, baseline);
    cairo_scale(c, std::min(1., width / advance), 1);
    cairo_move_to(c,
                  align == Right    ? -advance
                  : align == Center ? -advance / 2
                                    : 0,
                  0);
    color(value);
    cairo_show_text(c, s.c_str());
    cairo_new_path(c); // Do not connect the text cursor to the next arc.
    cairo_restore(c);
  }
  void header() {
    box(0, 0, 960, 540, ink);
    box(0, 0, 960, 66, panel);
    box(0, 66, 960, 1, edge);
    constexpr int heights[] = {11, 19, 30, 24, 14, 22, 10};
    for (int i = 0; i < 7; ++i) {
      double h = heights[i];
      line(29 + i * 5.4, 33 + h / 2, h * .22, -h, spectrum[i], 3.5);
    }
    for (int i = 0; i < 7; ++i)
      label(84 + i * 16, 40, 16, 20, std::string(1, "SEPTONE"[i]), bright, true,
            Center);
    box(204, 22, 1, 23, edge);
    label(228, 40, 92, 19, "Settings", bright, true);
    bool dirty = editor.active != draft;
    label(928, 39, 158, 15, dirty ? "Unsaved changes" : "Keyboard   /   US",
          dirty ? lavender : muted, false, Right);
    auto conflict = draft.error();
    auto &status = editor.status();
    label(544, status.empty() ? 39 : 26, 428, 14, conflict, spectrum[6], true,
          Center);
    label(544, conflict.empty() ? 39 : 48, 428, 14, status, spectrum[6], false,
          Center);
  }
  void navigation() {
    box(0, 67, 210, 413, panel);
    box(210, 67, 1, 413, edge);
    label(27, 106, 162, 12, "CATEGORIES", muted, true);
    int y = 145;
    size_t index = 0;
    for (auto category : categories()) {
      bool current = index == editor.category();
      if (current) {
        box(14, y - 23, 182, 44, tint, 6);
        box(14, y - 13, 3, 24, lavender, 1.5);
      }
      label(28, y + 4, 24, 13, std::format("{:02}", ++index),
            current ? lavender : muted, true);
      label(60, y + 5, 132, 16, category.name, current ? bright : muted,
            current);
      y += 48;
    }
  }
  std::string value(int id) const {
    if (id == Volume)
      return std::to_string(draft.volume) + "%";
    if (id == ShowBga)
      return draft.visible ? "On" : "Off";
    if (id == item && editor.capturing())
      return "...";
    return draft.label(id);
  }
  void list() {
    auto group = categories()[editor.category()];
    label(239, 115, 208, 28, group.name, bright, true);
    box(544, 94, 1, 360, edge);
    for (size_t i = 0; i < group.items.size(); ++i) {
      int id = group.items[i], y = 155 + 40 * int(i);
      bool current = id == item;
      if (current) {
        label(519, 113, 72, 13,
              std::format("{:02}   /   {:02}", i + 1, group.items.size()),
              muted, false, Right);
        box(230, y - 19, 295, 38, lavender, 5);
        line(243, y - 4, 4, 4, dark, 2);
        line(247, y, -4, 4, dark, 2);
      } else if (i + 1 < group.items.size() && group.items[i + 1] != item)
        box(240, y + 19, 276, 1, edge);
      auto key = value(id);
      double w = key.size() > 2 ? 68 : 40;
      label(259, y + 6, 240 - w, 17, caption(id), current ? dark : bright,
            current);
      box(509 - w, y - 13, w, 26, current ? dark : cap, 4, current ? 0 : edge);
      label(509 - w / 2, y + 5, w - 8, 16, key, current ? lavender : bright,
            true, Center);
    }
  }
  void controller() {
    label(568, 111, 270, 12, "CONTROLLER LAYOUT", muted, true);
    label(923, 111, 35, 13, "1P", muted, true, Right);
    for (int x : {578, 915})
      for (int y : {148, 307})
        disk(x, y, 1.5, edge, edge);
    disk(641, 223, 56, ink, item == Scratch ? lavender : edge);
    for (int i = 0; i < 52; ++i) {
      double angle = i * pi / 26;
      double x = std::cos(angle), y = std::sin(angle);
      line(641 + 51 * x, 223 + 51 * y, -3 * x, -3 * y, muted, 1);
    }
    for (int r = 43; r >= 31; r -= 3) {
      cairo_arc(c, 641, 223, r, 0, 2 * pi);
      stroke(edge, 1);
    }
    line(641, 183, 0, 9, muted, 2);
    disk(641, 223, 23, item == Scratch ? lavender : cap, edge);
    label(641, 229, 40, 17, value(Scratch), item == Scratch ? dark : bright,
          true, Center);
    for (int i = 0; i < 7; ++i) {
      double x = 715 + i * 21.5, y = i % 2 ? 174 : 225;
      bool selected = item == Key1 + i;
      if (selected)
        box(x - 4, y - 4, 43, 52, panel, 6, lavender);
      box(x, y + 3, 35, 44, edge, 4);
      box(x, y, 35, 43, selected ? lavender : i % 2 ? black : white, 4);
      label(x + 17.5, y + 27, 32, 16, value(Key1 + i),
            selected ? dark
            : i % 2  ? bright
                     : ink,
            true, Center);
    }
  }
  void preview() {
    box(567, 137, 359, 181, panel, 10, edge);
    if (item >= Key1 && item <= Scratch)
      controller();
    else if (item == Volume || item == ShowBga) {
      label(568, 111, 310, 12, "PLAYBACK DEFAULTS", muted, true);
      label(746, 222, 290, 42, value(item), bright, true, Center);
      if (item == Volume) {
        for (int i = 0; i < 10; ++i)
          box(610 + i * 28, 252, 21, 14,
              i < draft.volume / 10 ? lavender : edge, 3);
      } else {
        box(712, 246, 68, 32, draft.visible ? lavender : edge, 16);
        disk(draft.visible ? 764 : 728, 262, 11, draft.visible ? dark : bright,
             draft.visible ? dark : bright);
      }
    } else {
      label(568, 111, 320, 12, "PHYSICAL KEYBOARD   /   US", muted, true);
      box(671, 177, 150, 108, edge, 12);
      box(671, 170, 150, 108, tint, 12, lavender);
      label(746, 236, 126, 34, value(item), lavender, true, Center);
    }
    label(568, 353, 354, 20, caption(item), bright, true);
    std::string help = "Press Enter to assign a different key.";
    if (editor.capturing())
      help = "Press a key to bind it, or F2 to cancel.";
    if (item == Volume)
      help = "Enter lowers volume by 10%. Zero wraps to 100%.";
    if (item == ShowBga)
      help = "Enter toggles background animation on start.";
    label(568, 379, 358, 15, help, muted);
    for (int i = 0; i < 7; ++i) {
      cairo_move_to(c, 569, 432 + i * 2);
      cairo_curve_to(c, 630, 432 + i * 2, 654, 389 + 7 * i, 714, 421 + 4 * i);
      cairo_curve_to(c, 774, 453 + i, 810, 471 - i * 12, 856, 432 - 2 * i);
      cairo_curve_to(c, 878, 419 + 3 * i, 901, 417 + 5 * i, 925, 427 + 2 * i);
      stroke(spectrum[i], 1.4);
    }
  }
  void hint(int x, int w, const std::string &key, const std::string &action) {
    box(x, 497, w, 26, cap, 4, edge);
    label(x + w / 2., 515, w - 6, 14, key, bright, true, Center);
    label(x + w + 10, 516, 104, 15, action);
  }
  void arrow(double x, double y, double angle) {
    cairo_save(c);
    cairo_translate(c, x, y);
    cairo_rotate(c, angle);
    line(-6, 0, 12, 0, bright, 1.6);
    line(6, 0, -4, 4, bright, 1.6);
    line(6, 0, -4, -4, bright, 1.6);
    cairo_restore(c);
  }
  void footer() {
    box(0, 480, 960, 60, panel);
    box(0, 480, 960, 1, edge);
    if (editor.capturing()) {
      hint(23, 42, "F2", "Cancel");
      label(927, 516, 740, 15,
            "A-Z, 0-9, arrows, Enter, Esc, Space or Backspace", muted, false,
            Right);
      return;
    }
    hint(23, 59, "", "Category");
    arrow(41, 510, pi);
    arrow(64, 510, 0);
    hint(190, 53, "", "Move");
    arrow(207, 510, -pi / 2);
    arrow(226, 510, pi / 2);
    hint(318, 58, "Enter", item >= Count ? "Edit" : "Rebind");
    hint(488, 38, "F5", "Reset all");
    hint(686, 45, "Esc", "Cancel");
    hint(824, 46, "F10",
         editor.warning.empty() && draft.error().empty() ? "Apply" : "Blocked");
  }
};
} // namespace

Frame render(const Editor &editor, double scale) {
  // Bound the transient bitmap to 4K and downsample for smaller windows.
  if (!std::isfinite(scale) || scale <= 0) {
    SDL_SetError("Invalid settings scale");
    return Frame(nullptr, SDL_DestroySurface);
  }
  scale = std::clamp(scale, 1., 4.);
  Frame frame(SDL_CreateSurface(int(std::ceil(960 * scale)),
                                int(std::ceil(540 * scale)),
                                SDL_PIXELFORMAT_ARGB8888),
              SDL_DestroySurface);
  if (!frame)
    return frame;
  std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> surface(
      cairo_image_surface_create_for_data(
          static_cast<unsigned char *>(frame->pixels), CAIRO_FORMAT_ARGB32,
          frame->w, frame->h, frame->pitch),
      cairo_surface_destroy);
  std::unique_ptr<cairo_t, decltype(&cairo_destroy)> context(
      cairo_create(surface.get()), cairo_destroy);
  cairo_scale(context.get(), frame->w / 960., frame->h / 540.);
  cairo_set_line_cap(context.get(), CAIRO_LINE_CAP_ROUND);
  Prism ui{context.get(), editor, editor.values(), editor.selected()};
  ui.header();
  ui.navigation();
  ui.list();
  ui.preview();
  ui.footer();
  cairo_surface_flush(surface.get());
  if (auto status = cairo_status(context.get());
      status != CAIRO_STATUS_SUCCESS) {
    SDL_SetError("%s", cairo_status_to_string(status));
    return Frame(nullptr, SDL_DestroySurface);
  }
  return frame;
}
} // namespace settings

bool PreviewRenderer::settingsScreen(const settings::Editor &editor) {
  auto *r = renderer.get();
  int w, h;
  if (!SDL_GetRenderOutputSize(r, &w, &h))
    return false;
  if (w <= 0 || h <= 0)
    return true;
  double factor = std::min(w / 960., h / 540.);
  auto frame = settings::render(editor, factor);
  if (!frame)
    return false;
  Texture texture(SDL_CreateTextureFromSurface(r, frame.get()),
                  SDL_DestroyTexture);
  if (!texture)
    return false;
  float scale = static_cast<float>(factor);
  SDL_FRect dst{(w - 960 * scale) / 2, (h - 540 * scale) / 2, 960 * scale,
                540 * scale};
  return SDL_SetRenderDrawColor(r, 16, 16, 29, 255) && SDL_RenderClear(r) &&
         SDL_RenderTexture(r, texture.get(), nullptr, &dst) &&
         SDL_RenderPresent(r);
}
