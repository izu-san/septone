#pragma once
#include <cairo.h>
#include <memory>
#include <cstdint>
#include <string>
#include <vector>

namespace prism {
enum class Severity { Error, Warning, Info };
enum class Region { Selection, Result, CourseResult, Play, Settings };

struct Notice {
    Severity level;
    std::string message;
    bool operator==(const Notice &) const = default;
};

// A snapshot of current conditions. Producers own recovery and expiry.
class Notices {
    std::vector<Notice> rows;

public:
    void add(Severity, std::string);
    void draw(cairo_t *, Region) const;

    const auto &items() const {
        return rows;
    }

    bool operator==(const Notices &) const = default;
};

// Keep the raster on its renderer's thread. Rebuild only on content or size changes.
class NoticeLayer {
    Notices last;
    Region location{};
    int targetWidth{}, targetHeight{};
    std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> image{nullptr,
                                                                             cairo_surface_destroy};

public:
    bool paint(cairo_t *, Region, const Notices &);
};

void displayTrial(cairo_t *, std::uint64_t deadlineMs, std::uint64_t nowMs);
void inlineStatus(cairo_t *, const std::string &, const std::string &, bool);
void confirmation(cairo_t *, const std::string &question, const std::string &cancel,
                  const std::string &accept);
} // namespace prism
