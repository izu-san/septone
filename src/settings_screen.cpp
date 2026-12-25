#include "time_units.hpp"
#include "preview_renderer.hpp"
#include "prism.hpp"
#include "settings.hpp"
#include <algorithm>
#include <cairo.h>
#include <cmath>
#include <format>
#include <numbers>

namespace settings {
namespace {
using namespace prism;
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

    void line(double x, double y, double dx, double dy, Color value, double width) {
        cairo_move_to(c, x, y);
        cairo_rel_line_to(c, dx, dy);
        stroke(value, width);
    }

    void box(double x, double y, double w, double h, Color fill, double r = 0, Color border = 0) {
        if (!r) {
            cairo_rectangle(c, x, y, w, h);
        } else {
            cairo_new_sub_path(c);
            cairo_arc(c, x + w - r, y + r, r, -pi / 2, 0);
            cairo_arc(c, x + w - r, y + h - r, r, 0, pi / 2);
            cairo_arc(c, x + r, y + h - r, r, pi / 2, pi);
            cairo_arc(c, x + r, y + r, r, pi, 3 * pi / 2);
            cairo_close_path(c);
        }
        color(fill);
        cairo_fill_preserve(c);
        if (border) {
            stroke(border, 1);
        } else {
            cairo_new_path(c);
        }
    }

    void disk(double x, double y, double r, Color fill, Color border) {
        cairo_arc(c, x, y, r, 0, 2 * pi);
        color(fill);
        cairo_fill_preserve(c);
        stroke(border, 1.5);
    }

    void label(double x, double baseline, double width, double size, const std::string &s,
               Color value = text, bool bold = false, Align align = Left) {
        if (s.empty()) {
            return;
        }

        cairo_save(c);
        cairo_select_font_face(c, "Adwaita Sans", CAIRO_FONT_SLANT_NORMAL,
                               bold ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(c, size);
        cairo_text_extents_t ext;
        cairo_text_extents(c, s.c_str(), &ext);
        double advance = std::max(1., ext.x_advance);
        cairo_translate(c, x, baseline);
        cairo_scale(c, std::min(1., width / advance), 1);
        cairo_move_to(c, align == Right ? -advance : align == Center ? -advance / 2 : 0, 0);
        color(value);
        cairo_show_text(c, s.c_str());
        cairo_new_path(c); // Do not connect the text cursor to the next arc.
        cairo_restore(c);
    }

    void header() {
        box(0, 0, 960, 540, background);
        box(0, 0, 960, 66, panel);
        box(0, 66, 960, 1, divider);
        constexpr int heights[] = {11, 19, 30, 24, 14, 22, 10};
        for (int i = 0; i < 7; ++i) {
            double h = heights[i];
            line(29 + i * 5.4, 33 + h / 2, h * .22, -h, spectrum[i], 3.5);
        }

        for (int i = 0; i < 7; ++i) {
            label(84 + i * 16, 40, 16, 20, std::string(1, "SEPTONE"[i]), text, true, Center);
        }
        box(204, 22, 1, 23, divider);
        label(228, 40, 92, 19, "Settings", text, true);
        bool dirty = editor.dirty();
        label(928, 39, 158, 15,
              dirty                     ? "Unsaved changes"
              : !editor.warning.empty() ? "Read only"
              : editor.displayPage      ? "F10 to test"
                                        : "Autosave on",
              dirty ? focus : secondary, false, Right);
        auto conflict = draft.error();
        auto status = editor.status();
        if (status.empty() && editor.resetting()) {
            status = "F10 resets all settings including play options. Esc cancels.";
        } else if (status.empty() && dirty && draft.pad.guid.empty() &&
                   !editor.active.pad.guid.empty()) {
            status = "F10 removes the controller map. Esc keeps it.";
        }
        label(544, status.empty() ? 39 : 26, 428, 14, conflict, warning, true, Center);
        label(544, conflict.empty() ? 39 : 48, 428, 14, status, warning, false, Center);
    }

    void navigation() {
        box(0, 67, 210, 413, panel);
        box(210, 67, 1, 413, divider);
        label(27, 106, 162, 12, "CATEGORIES", secondary, true);
        constexpr const char *tabs[] = {"Song selection",  "Keyboard keys", "Commands",
                                        "Playback",        "Audio",         "Controller system",
                                        "Controller keys", "Turntable",     "Display"};
        int y = 132;
        for (size_t index = 0; index < std::size(tabs); ++index, y += 39) {
            bool current = index == editor.tab();
            if (current) {
                box(14, y - 18, 182, 37, section, 6);
                box(14, y - 12, 3, 24, focus, 1.5);
            }
            label(27, y + 4, 22, 13, std::format("{:02}", index + 1), current ? focus : secondary,
                  true);
            label(53, y + 5, 139, 15, tabs[index], current ? text : secondary, current);
        }
    }

    static std::string shorten(const std::string &name, size_t limit) {
        if (SDL_utf8strlen(name.c_str()) <= limit) {
            return name;
        }

        const char *start = name.c_str(), *end = start + name.size();
        for (size_t i = 0; i < limit / 2; i++) {
            SDL_StepUTF8(&start, nullptr);
            SDL_StepBackUTF8(name.c_str(), &end);
        }

        return std::string(name.c_str(), start) + "…" + end;
    }

    std::string value(int id) const {
        if (id == Overlay) {
            return draft.overlay ? "On" : "Off";
        }
        if (id == Port) {
            return std::to_string(draft.port);
        }
        if (id >= Monitor) {
            return editor.screen.label(draft.display, id);
        }

        if (id == Sink) {
            return draft.sink.empty() ? "System default" : draft.sink;
        }

        if (id == Buffer) {
            return std::to_string(draft.bufferFrames) + " frames";
        }

        if (id == RetryAudio) {
            return "Retry";
        }

        if (id >= Axis) {
            auto c = draft.calibration();
            switch (id) {
            case Axis:
                return c.axis ? std::to_string(c.axis - 1) : "Off";
            case Direction:
                return c.inverted ? "Invert" : "Normal";
            case Travel:
                return std::to_string(c.travel);
            case Noise:
                return std::to_string(c.noise);
            case Stop:
                return std::to_string(c.stopMs);
            }
        }

        if (id == Normalize) {
            return draft.normalizeCharts ? "On" : "Off";
        }
        if (id >= Volume && id <= Effects) {
            return std::to_string(draft.level(id)) + "%";
        }

        if (id == item && editor.capturing()) {
            return "...";
        }

        if (editor.controller) {
            int b = draft.pad.buttons[id];
            if (!b && (id == Scratch || id == SecondScratch) && draft.calibration().axis) {
                return "Axis " + std::to_string(draft.calibration().axis - 1);
            }

            return b ? "B" + std::to_string(b - 1) : "—";
        }

        return draft.label(id);
    }

    void list() {
        auto group =
            categories(editor.controller, editor.audioPage, editor.displayPage)[editor.category()];
        label(239, 115, 208, 28, group.name, text, true);
        box(544, 94, 1, 360, divider);
        for (size_t i = 0; i < group.items.size(); ++i) {
            int id = group.items[i], y = 155 + (group.items.size() == 9 ? 38 : 40) * int(i);
            bool current = id == item;
            if (current) {
                label(519, 113, 72, 13, std::format("{:02}   /   {:02}", i + 1, group.items.size()),
                      secondary, false, Right);
                box(230, y - 19, 295, 38, focus, 5);
                line(243, y - 4, 4, 4, onFocus, 2);
                line(247, y, -4, 4, onFocus, 2);
            } else if (i + 1 < group.items.size() && group.items[i + 1] != item) {
                box(240, y + 19, 276, 1, divider);
            }

            auto key = id == Sink || id == Monitor ? shorten(value(id), 14) : value(id);
            double w = key != "—" && key.size() > 2 ? 68 : 40;
            if (id == Sink || id == Buffer || id >= Monitor) {
                w = 150;
            }
            label(259, y + 6, 240 - w, 17, caption(id), current ? onFocus : text, current);
            box(509 - w, y - 13, w, 26, current ? onFocus : keycap, 4, current ? 0 : divider);
            label(509 - w / 2, y + 5, w - 8, 16, key, current ? focus : text, true, Center);
        }
    }

    void controller() {
        label(568, 111, 270, 12, "CONTROLLER LAYOUT", secondary, true);
        label(923, 111, 35, 13, "1P", secondary, true, Right);
        for (int x : {578, 915}) {
            for (int y : {148, 307}) {
                disk(x, y, 1.5, divider, divider);
            }
        }
        disk(641, 223, 56, background, item == Scratch ? focus : divider);
        for (int i = 0; i < 52; ++i) {
            double angle = i * pi / 26;
            double x = std::cos(angle), y = std::sin(angle);
            line(641 + 51 * x, 223 + 51 * y, -3 * x, -3 * y, secondary, 1);
        }

        for (int r = 43; r >= 31; r -= 3) {
            cairo_arc(c, 641, 223, r, 0, 2 * pi);
            stroke(divider, 1);
        }
        line(641, 183, 0, 9, secondary, 2);
        disk(641, 223, 23, item == Scratch ? focus : keycap, divider);
        label(641, 229, 40, 17, value(Scratch), item == Scratch ? onFocus : text, true, Center);
        for (int i = 0; i < 7; ++i) {
            double x = 715 + i * 21.5, y = i % 2 ? 174 : 225;
            bool selected = item == Key1 + i;
            if (selected) {
                box(x - 4, y - 4, 43, 52, panel, 6, focus);
            }
            box(x, y + 3, 35, 44, divider, 4);
            box(x, y, 35, 43, selected ? focus : i % 2 ? darkKey : lightKey, 4);
            label(x + 17.5, y + 27, 32, 16, value(Key1 + i),
                  selected ? onFocus
                  : i % 2  ? text
                           : background,
                  true, Center);
        }
    }

    void preview() {
        box(567, 137, 359, 181, panel, 10, divider);
        if (editor.controller) {
            label(568, 111, 354, 13,
                  std::format("CONTROLLER   /   {} CONNECTED", editor.devices.connected.size()),
                  secondary, true);
            label(586, 179, 320, 19, editor.deviceName(), text, true);
            label(586, 221, 320, 15, "LIVE INPUT", secondary, true);
            label(586, 258, 320, 18, editor.monitor(), focus, true);
            if (item >= Axis) {
                auto c = draft.calibration();
                int d = editor.lastDirection();
                label(586, 293, 320, 14,
                      std::format("Last turn   {}     Min. {} counts/s",
                                  d > 0   ? "Positive"
                                  : d < 0 ? "Negative"
                                          : "—",
                                  c.travel * 1000 / c.stopMs),
                      secondary);
                label(568, 354, 358, 17, "Tab   Next device or Off", text, true);
                label(568, 383, 358, 15, "Enter   Cycle     Delete   Reset calibration", secondary);
                label(568, 422, 358, 14, "Use a full-range cyclic axis. Lower travel", secondary);
                label(568, 445, 358, 14, "increases sensitivity. Saved per device model.",
                      secondary);
                return;
            }

            auto held = editor.liveAction();
            auto axis = draft.calibration().axis;
            auto turn = editor.lastDirection();
            std::string feedback = axis ? std::format("Turntable   Axis {}   {}", axis - 1,
                                                      turn > 0   ? "Positive"
                                                      : turn < 0 ? "Negative"
                                                                 : "")
                                        : "Turntable not assigned";
            label(586, 293, 320, 14, held.empty() ? feedback : "Held   " + held,
                  held.empty() ? secondary : focus);
            bool scratch = item == Scratch || item == SecondScratch;
            if (editor.capturing()) {
                label(568, 354, 358, 19,
                      editor.learningTurn() ? "Turn the platter or press a button"
                                            : std::format("Press the button for {}", caption(item)),
                      text, true);
                label(568, 383, 358, 15,
                      scratch ? "Turning assigns both directions."
                              : "Release each button before the next.",
                      secondary);
                label(568, 422, 358, 15,
                      editor.guiding() ? "Each step saves automatically."
                                       : "F2 cancels this binding.",
                      secondary);
                label(568, 445, 358, 15,
                      editor.guiding() && draft.pad.buttons[Start]
                          ? "Press START again to finish early."
                          : "Esc returns to song selection.",
                      secondary);
            } else {
                label(568, 354, 358, 17,
                      editor.current() ? "Enter   Assign " + std::string(caption(item))
                                       : "Tab   Choose a controller",
                      text, true);
                label(568, 383, 358, 15,
                      scratch ? "Turn the platter or press a button." : "Tab   Next device or Off",
                      secondary);
                label(568, 422, 358, 14, "Delete clears a digital button.", secondary);
                label(568, 445, 358, 14, "Adjust the axis and sensitivity in Turntable.",
                      secondary);
            }

            return;
        }

        if (editor.displayPage) {
            label(568, 111, 350, 12, "DISPLAY   /   PREVIEW", secondary, true);
            label(584, 178, 326, 20, shorten(value(Monitor), 32), text, true);
            label(584, 222, 326, 17, value(WindowMode) + "   " + value(Resolution), text);
            label(584, 266, 326, 16,
                  value(Refresh) + "   /   VSync " + value(Sync) + "   /   " + value(FrameLimit) +
                      " FPS",
                  secondary);
            label(568, 348, 350, 15, "Enter cycles available choices.", text);
            label(568, 378, 350, 15, "Exclusive mode selects a refresh rate.", secondary);
            label(568, 408, 350, 15, "F10 tests changes for 15 seconds.", secondary);
            label(568, 438, 350, 15, "Alt + Enter toggles outside Settings.", secondary);
            return;
        }

        if (item == Overlay || item == Port) {
            label(568, 111, 350, 12, "OBS   /   BROWSER SOURCES", secondary, true);
            int y = 172;
            for (const auto &line : editor.overlayInfo()) {
                label(579, y, 338, 15, line, y == 172 ? focus : text, y == 172);
                y += 47;
            }
            return;
        }
        if (item >= Sink && item <= RetryAudio) {
            label(568, 111, 350, 12, "LIVE OUTPUT   /   PIPEWIRE", secondary, true);
            label(584, 169, 326, 18, editor.audioStatus,
                  editor.audioStatus == "Playing" ? text : warning, true);
            label(584, 208, 326, 15, editor.audioClock, text);
            label(584, 238, 326, 15, editor.audioDelay, text);
            label(584, 288, 326, 15,
                  "Request   " + std::to_string(audio::sampleRateHz) + " Hz / " + value(Buffer),
                  secondary);
            label(568, 352, 350, 16, shorten(value(Sink), 36), text, true);
            label(568, 395, 350, 15,
                  item == RetryAudio ? "Enter refreshes outputs and retries saved settings."
                                     : "Enter cycles and saves the selection.",
                  secondary);
            label(568, 432, 350, 15, "Choose System default to reset routing.", secondary);
            return;
        }

        if (item >= Key1 && item <= Scratch) {
            controller();
        } else if (item >= Volume && item <= Normalize) {
            label(568, 111, 310, 12, "PLAYBACK DEFAULTS", secondary, true);
            label(746, 222, 290, 42, value(item), text, true, Center);
            for (int i = 0; item != Normalize && i < 10; ++i) {
                box(610 + i * 28, 252, 21, 14, i < draft.level(item) / 10 ? focus : divider, 3);
            }
        } else {
            label(568, 111, 320, 12, "PHYSICAL KEYBOARD   /   US", secondary, true);
            box(671, 177, 150, 108, divider, 12);
            box(671, 170, 150, 108, section, 12, focus);
            label(746, 236, 126, 34, value(item), focus, true, Center);
        }
        label(568, 353, 354, 20, caption(item), text, true);
        std::string help = "Press Enter to assign a different key.";
        if (editor.capturing()) {
            help = "Press a key to bind it, or F2 to cancel.";
        }

        if (item == Normalize) {
            help = "Enter toggles automatic level adjustment per chart.";
        } else if (item >= Volume && item <= Effects) {
            help = "Enter lowers volume by 10%. Zero wraps to 100%.";
        }
        label(568, 379, 358, 15, help, secondary);
        for (int i = 0; i < 7; ++i) {
            cairo_move_to(c, 569, 432 + i * 2);
            cairo_curve_to(c, 630, 432 + i * 2, 654, 389 + 7 * i, 714, 421 + 4 * i);
            cairo_curve_to(c, 774, 453 + i, 810, 471 - i * 12, 856, 432 - 2 * i);
            cairo_curve_to(c, 878, 419 + 3 * i, 901, 417 + 5 * i, 925, 427 + 2 * i);
            stroke(spectrum[i], 1.4);
        }
    }

    void hint(int x, int w, const std::string &key, const std::string &action) {
        box(x, 497, w, 26, keycap, 4, divider);
        label(x + w / 2., 515, w - 6, 14, key, text, true, Center);
        label(x + w + 10, 516, 104, 15, action);
    }

    void arrow(double x, double y, double angle) {
        cairo_save(c);
        cairo_translate(c, x, y);
        cairo_rotate(c, angle);
        line(-6, 0, 12, 0, text, 1.6);
        line(6, 0, -4, 4, text, 1.6);
        line(6, 0, -4, -4, text, 1.6);
        cairo_restore(c);
    }

    void footer() {
        box(0, 480, 960, 60, panel);
        box(0, 480, 960, 1, divider);
        if (editor.deadline) {
            auto now = SDL_GetTicks();
            auto remaining = (editor.deadline - std::min(editor.deadline, now) + 999) / 1000;
            label(24, 517, 520, 17,
                  std::format("Keep display settings? Reverting in {} s.", remaining), text, true);
            hint(650, 45, "Esc", "Revert");
            hint(824, 46, "F10", "Keep");
            return;
        }

        if (editor.capturing()) {
            hint(23, 42, "F2", "Cancel");
            if (editor.controller) {
                hint(190, 53, "Esc", "Back");
            }
            label(927, 516, 570, 15,
                  editor.controller ? editor.learningTurn() ? "Turn the platter or press a button"
                                                            : "Press a controller button"
                                    : "A-Z, 0-9, arrows, Enter, Esc, Space or Backspace",
                  secondary, false, Right);
            return;
        }

        hint(23, 59, "", "Category");
        arrow(41, 510, pi);
        arrow(64, 510, 0);
        hint(190, 53, "", "Move");
        arrow(207, 510, -pi / 2);
        arrow(226, 510, pi / 2);
        hint(318, 58, "Enter", item >= Volume ? "Edit" : "Rebind");
        hint(488, 38, "F5", "Reset all");
        hint(686, 45, "Esc", editor.dirty() ? "Discard" : "Back");
        hint(824, 46, "F10",
             editor.warning.empty() && draft.error().empty() ? editor.dirty() ? "Apply" : "Done"
                                                             : "Blocked");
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
    Frame frame(SDL_CreateSurface(int(std::ceil(960 * scale)), int(std::ceil(540 * scale)),
                                  SDL_PIXELFORMAT_ARGB8888),
                SDL_DestroySurface);
    if (!frame) {
        return frame;
    }

    std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> surface(
        cairo_image_surface_create_for_data(static_cast<unsigned char *>(frame->pixels),
                                            CAIRO_FORMAT_ARGB32, frame->w, frame->h, frame->pitch),
        cairo_surface_destroy);
    std::unique_ptr<cairo_t, decltype(&cairo_destroy)> context(cairo_create(surface.get()),
                                                               cairo_destroy);
    cairo_scale(context.get(), frame->w / 960., frame->h / 540.);
    cairo_set_line_cap(context.get(), CAIRO_LINE_CAP_ROUND);
    Prism ui{context.get(), editor, editor.values(), editor.selected()};
    ui.header();
    ui.navigation();
    ui.list();
    ui.preview();
    ui.footer();
    cairo_surface_flush(surface.get());
    if (auto status = cairo_status(context.get()); status != CAIRO_STATUS_SUCCESS) {
        SDL_SetError("%s", cairo_status_to_string(status));
        return Frame(nullptr, SDL_DestroySurface);
    }

    return frame;
}
} // namespace settings

bool PreviewRenderer::settingsScreen(const settings::Editor &editor) {
    auto *r = renderer.get();
    int w, h;
    if (!SDL_SetRenderViewport(r, nullptr) || !SDL_GetRenderOutputSize(r, &w, &h)) {
        return false;
    }

    if (w <= 0 || h <= 0) {
        return true;
    }

    double factor = std::min(w / 960., h / 540.);
    auto frame = settings::render(editor, factor);
    if (!frame) {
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
}
