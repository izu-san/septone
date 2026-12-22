#include "preview_renderer.hpp"
#include "settings.hpp"
#include <stdexcept>

namespace {
constexpr SDL_Color ink{13, 19, 29, 255}, panel{20, 29, 43, 255},
    edge{44, 59, 78, 255}, bright{241, 247, 255, 255},
    muted{164, 182, 205, 255}, mint{84, 236, 203, 255},
    warning{255, 148, 120, 255}, focus{25, 65, 70, 255};

void check(bool ok) {
  if (!ok)
    throw std::runtime_error(SDL_GetError());
}

// Main-thread drawing in 960 by 540 design coordinates.
struct Canvas {
  SDL_Renderer *renderer;
  TextRenderer &text;
  float xs, ys;
  void box(float x, float y, float w, float h, SDL_Color c) {
    SDL_FRect rect{x * xs, y * ys, w * xs, h * ys};
    check(SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a));
    check(SDL_RenderFillRect(renderer, &rect));
  }
  void label(float x, float middle, float width, float size,
             const std::string &value, SDL_Color color, int align = 0) {
    TextStyle style;
    style.box = {x, 540 - middle - size / 2, width, size};
    style.color = color;
    style.align = align;
    style.overflow = 1;
    text.draw(value, style, xs, ys, 540 * ys);
  }
  void button(float x, float w, const std::string &key,
              const std::string &action, bool primary = false) {
    box(x, 495, w, 28, primary ? mint : edge);
    label(x + w / 2, 509, w - 8, 14, key, primary ? ink : bright, 1);
    label(x + w + 9, 509, 104, 15, action, primary ? mint : bright);
  }
  void header(const settings::Editor &editor) {
    box(0, 0, 960, 540, ink);
    box(0, 0, 960, 68, panel);
    box(0, 68, 960, 1, edge);
    constexpr int bars[] = {10, 22, 34, 18, 26, 14, 8};
    for (int i = 0; i < 7; ++i)
      box(29 + 5 * i, 34 - bars[i] / 2, 3, bars[i], mint);
    label(82, 33, 250, 27, "Settings", bright);
    bool dirty = editor.active != editor.values();
    label(928, 34, 280, 16, dirty ? "Unsaved changes" : "No changes",
          dirty ? mint : muted, 2);
  }
  void navigation(size_t selected) {
    box(0, 69, 244, 408, panel);
    box(243, 69, 1, 408, edge);
    label(28, 102, 180, 13, "CATEGORIES", muted);
    int y = 143;
    size_t index = 0;
    for (auto category : settings::categories()) {
      bool active = index == selected;
      if (active) {
        box(15, y - 22, 213, 44, focus);
        box(15, y - 22, 3, 44, mint);
      }
      label(30, y, 27, 14, "0" + std::to_string(++index),
            active ? mint : muted);
      label(67, y, 154, 18, category.name, active ? bright : muted);
      y += 51;
    }
  }
  void list(const settings::Editor &editor) {
    using namespace settings;
    const auto &values = editor.values();
    auto category = categories()[editor.category()];
    bool media = category.items.front() == Volume;
    label(274, 101, 330, 22, category.name, bright);
    label(920, 102, 260, 14,
          media ? "Playback defaults" : "Physical US keyboard", muted, 2);
    int y = 149;
    for (int item : category.items) {
      bool selected = item == editor.selected();
      bool capture = selected && editor.capturing();
      if (selected) {
        box(268, y - 18, 668, 36, focus);
        box(268, y - 18, 3, 36, mint);
      } else
        box(275, y + 18, 654, 1, edge);
      label(291, y, 320, 17, caption(item), selected ? mint : bright);
      std::string value;
      if (item == Volume) {
        for (int i = 0; i < 10; ++i)
          box(596 + i * 22, y - 5, 18, 10,
              i < values.volume / 10 ? mint : edge);
        value = std::to_string(values.volume) + "%";
      } else if (item == ShowBga)
        value = values.visible ? "On" : "Off";
      else
        value = capture ? "Press a key" : values.label(item);
      float w = capture ? 135 : 90;
      box(918 - w, y - 14, w, 28, selected ? mint : edge);
      label(918 - w / 2, y, w - 10, 16, value, selected ? ink : bright, 1);
      y += 38;
    }
  }
  void help(const settings::Editor &editor) {
    auto problem = editor.values().error();
    bool capture = editor.capturing();
    if (!editor.status().empty()) {
      label(274, 453, 660, 15, editor.status(), warning);
      if (!problem.empty())
        label(480, 34, 490, 15, problem, warning, 1);
    } else if (!problem.empty())
      label(274, 453, 660, 15, problem, warning);
    else if (capture)
      label(274, 453, 660, 15,
            "A-Z, 0-9, arrows, Enter, Esc, Space or Backspace", mint);
    else if (editor.selected() == settings::Volume)
      label(274, 453, 660, 15,
            "Enter lowers volume by 10%. From 0%, it returns to 100%.", muted);
    else if (editor.selected() == settings::ShowBga)
      label(274, 453, 660, 15,
            "Show background animation at the start of each attempt.", muted);
    else
      label(274, 453, 660, 15, "Press Enter to change the selected binding.",
            muted);
    box(0, 477, 960, 1, edge);
    box(0, 478, 960, 62, panel);
    if (capture) {
      button(28, 42, "F2", "Stop binding", true);
      label(928, 509, 500, 16, "Waiting for a key", mint, 2);
      return;
    }
    button(18, 80, "Left / Right", "Category");
    button(187, 87, "Up / Down", "Move");
    button(345, 60, "Enter", "Edit");
    button(483, 42, "F5", "Reset all");
    button(678, 45, "Esc", "Cancel");
    button(822, 51, "F10", "Apply", problem.empty() && editor.warning.empty());
  }
};
} // namespace

bool PreviewRenderer::settingsScreen(const settings::Editor &editor) {
  try {
    auto *r = renderer.get();
    int w, h;
    check(SDL_GetRenderOutputSize(r, &w, &h));
    Canvas canvas{r, text, w / 960.f, h / 540.f};
    canvas.header(editor);
    canvas.navigation(editor.category());
    canvas.list(editor);
    canvas.help(editor);
    return SDL_RenderPresent(r);
  } catch (const std::runtime_error &e) {
    return SDL_SetError("%s", e.what());
  }
}
