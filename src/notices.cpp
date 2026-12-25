#include "notices.hpp"
#include "prism.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <format>

namespace prism {
namespace {
void ink(cairo_t *c, Color color) {
    cairo_set_source_rgb(c, (color >> 16) / 255., ((color >> 8) & 255) / 255.,
                         (color & 255) / 255.);
}

void fill(cairo_t *c, double x, double y, double w, double h, Color color) {
    ink(c, color);
    cairo_rectangle(c, x, y, w, h);
    cairo_fill(c);
}

double measure(cairo_t *c, const std::string &value) {
    cairo_text_extents_t extents{};
    cairo_text_extents(c, value.c_str(), &extents);
    return std::max(extents.x_advance, extents.x_bearing + extents.width);
}

void label(cairo_t *c, double x, double y, double width, const std::string &value, Color color) {
    cairo_save(c);
    ink(c, color);
    cairo_move_to(c, x, y);
    double length = measure(c, value);
    if (length > width) {
        cairo_scale(c, width / length, 1);
    }
    cairo_show_text(c, value.c_str());
    cairo_restore(c);
}

struct Area {
    int x, y, width, pitch;
};

Area area(Region region) {
    switch (region) {
    case Region::Result:
        return {315, 75, 330, 26};
    case Region::CourseResult:
        return {315, 200, 330, 26};
    case Region::Play:
        return {417, 452, 364, 22};
    case Region::Settings:
        return {322, 8, 444, 25};
    case Region::Selection:
        return {8, 104, 562, 24};
    }
    std::unreachable();
}

std::array<std::string, 2> wrap(cairo_t *c, const std::string &value, int width) {
    if (value.size() <= 512 && measure(c, value) <= width * 1.12) {
        return {value, {}};
    }

    if (value.size() > 512) {
        return {"Check the log for details.", {}};
    }
    auto split = value.find_last_of(' ');
    while (split != std::string::npos && measure(c, value.substr(0, split)) > width) {
        split = value.rfind(' ', split - 1);
    }
    if (split == std::string::npos || measure(c, value.substr(split + 1)) > width * 1.4) {
        return {"Check the log for details.", {}};
    }
    return {value.substr(0, split), value.substr(split + 1)};
}
} // namespace

void Notices::add(Severity level, std::string message) {
    if (message.empty() || std::ranges::find(rows, message, &Notice::message) != rows.end()) {
        return;
    }
    auto at = std::ranges::upper_bound(rows, level, {}, &Notice::level);
    rows.insert(at, {level, std::move(message)});
}

void Notices::draw(cairo_t *c, Region region) const {
    cairo_save(c);
    auto [x, y, w, pitch] = area(region);
    if (region == Region::Settings && rows.size() == 1) {
        y += 12;
    }
    // Keep the selected bar and the playback buttons clear even with concurrent failures.
    for (const auto &[level, message] : rows) {
        if (region == Region::Selection && x == 8 && y > 176) {
            x = 606;
            y = 56;
            w = 326;
        }
        if (region == Region::Selection && x == 606 && y > 198 && y < 322) {
            y = 322;
        }
        const auto accent = level == Severity::Info ? focus : warning;
        const char *title = level == Severity::Info      ? "Info"
                            : level == Severity::Warning ? "Warning"
                                                         : "Error";
        cairo_select_font_face(c, "Adwaita Sans", CAIRO_FONT_SLANT_NORMAL,
                               CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(c, 14);
        auto lines = region != Region::Selection ? std::array<std::string, 2>{message, {}}
                                                 : wrap(c, message, w - 92);
        const int height = pitch + (lines[1].empty() ? 0 : 18);
        fill(c, x, y, w, height - 1, panel);
        fill(c, x, y, 3, height - 1, accent);
        if (level == Severity::Error) {
            fill(c, x + 5, y, 2, height - 1, accent);
        }
        label(c, x + 82, y + 17, w - 92, lines[0], text);
        if (!lines[1].empty()) {
            label(c, x + 82, y + 35, w - 92, lines[1], text);
        }
        cairo_select_font_face(c, "Adwaita Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
        label(c, x + 11, y + 17, 64, title, accent);
        y += height;
    }
    cairo_restore(c);
}

bool NoticeLayer::paint(cairo_t *c, Region region, const Notices &notices) {
    if (notices.items().empty()) {
        return false;
    }
    auto *target = cairo_get_target(c);
    const int w = cairo_image_surface_get_width(target), h = cairo_image_surface_get_height(target);
    auto [x, y, width, pitch] = area(region);
    int height = 150;
    if (region == Region::Selection) {
        y = 56;
        width = 926;
        height = 430;
    }
    double sx = w / 960., sy = h / 540.;
    int pixels = std::ceil(width * sx), lines = std::ceil(height * sy);
    if (!image || last != notices || targetWidth != w || targetHeight != h || location != region) {
        location = region;
        targetWidth = w;
        targetHeight = h;
        image.reset(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, pixels, lines));
        std::unique_ptr<cairo_t, decltype(&cairo_destroy)> pen(cairo_create(image.get()),
                                                               cairo_destroy);
        cairo_scale(pen.get(), sx, sy);
        cairo_translate(pen.get(), -x, -y);
        notices.draw(pen.get(), region);
        last = notices;
    }
    cairo_save(c);
    cairo_identity_matrix(c);
    cairo_set_source_surface(c, image.get(), std::round(x * sx), std::round(y * sy));
    cairo_rectangle(c, std::round(x * sx), std::round(y * sy), pixels, lines);
    cairo_fill(c);
    cairo_restore(c);
    return true;
}

void displayTrial(cairo_t *c, std::uint64_t deadlineMs, std::uint64_t nowMs) {
    auto remaining = (deadlineMs - std::min(deadlineMs, nowMs) + 999) / 1000;
    confirmation(c, std::format("Keep display settings? Reverting in {} s.", remaining),
                 "Esc   Revert", "F10   Keep");
}

void inlineStatus(cairo_t *c, const std::string &conflict, const std::string &status,
                  bool guidance) {
    Notices notices;
    notices.add(Severity::Error, conflict);
    notices.add(guidance ? Severity::Info : Severity::Warning, status);
    notices.draw(c, Region::Settings);
}

void confirmation(cairo_t *c, const std::string &question, const std::string &cancel,
                  const std::string &accept) {
    cairo_save(c);
    fill(c, 0, 480, 960, 60, panel);
    fill(c, 0, 480, 960, 3, focus);
    cairo_select_font_face(c, "Adwaita Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(c, 16);
    label(c, 24, 516, 575, question, text);
    auto action = [&](int x, const std::string &hint) {
        fill(c, x, 493, 145, 35, keycap);
        label(c, x + 14, 516, 117, hint, focus);
    };
    action(620, cancel);
    action(785, accept);
    cairo_restore(c);
}
} // namespace prism
