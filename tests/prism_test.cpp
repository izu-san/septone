#include "prism.hpp"
#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>

namespace {
// Relative luminance of opaque sRGB. Overlays need a separate composite check.
double luminance(prism::Color rgb) {
    auto linear = [](unsigned byte) {
        double value = (byte & 255) / 255.0;
        return value <= 0.04045 ? value / 12.92
                                : std::pow((value + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linear(rgb >> 16) + 0.7152 * linear(rgb >> 8) +
           0.0722 * linear(rgb);
}

TEST(Prism, TextContrast) {
    using namespace prism;
    auto check = [](Color foreground, Color surface) {
        double a = luminance(foreground), b = luminance(surface);
        EXPECT_GE((std::max(a, b) + 0.05) / (std::min(a, b) + 0.05), 4.5)
            << std::hex << foreground << " on " << surface;
    };
    for (auto surface : {background, panel}) {
        for (auto foreground : {text, secondary, focus, warning})
            check(foreground, surface);
    }
    check(onFocus, focus); // Also covers the inverted keycap and chevron.
    check(text, section);
    check(focus, section); // Section number and leading bar.
    check(text, keycap);
    check(text, darkKey);
    check(background, lightKey);
}
} // namespace
