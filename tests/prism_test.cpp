#include "stage.hpp"
#include "selection.hpp"
#include "preview_renderer.hpp"
#include <filesystem>
#include <fstream>
#include <cstdlib>
#include "prism.hpp"
#include "notices.hpp"
#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>

namespace {
// Relative luminance of opaque sRGB. Overlays need a separate composite check.
double luminance(prism::Color rgb) {
    auto linear = [](unsigned byte) {
        double value = (byte & 255) / 255.0;
        return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linear(rgb >> 16) + 0.7152 * linear(rgb >> 8) + 0.0722 * linear(rgb);
}

TEST(Prism, TextContrast) {
    using namespace prism;
    auto check = [](Color foreground, Color surface) {
        double a = luminance(foreground), b = luminance(surface);
        EXPECT_GE((std::max(a, b) + 0.05) / (std::min(a, b) + 0.05), 4.5)
            << std::hex << foreground << " on " << surface;
    };
    for (auto surface : {background, panel}) {
        for (auto foreground : {text, secondary, focus, warning}) {
            check(foreground, surface);
        }
    }
    check(onFocus, focus); // Also covers the inverted keycap and chevron.
    check(text, section);
    check(focus, section); // Section number and leading bar.
    check(text, keycap);
    check(text, darkKey);
    check(background, lightKey);
}
} // namespace

TEST(Prism, CurrentConditions) {
    using enum prism::Severity;
    prism::Notices notices;
    notices.add(Info, "Early exit");
    notices.add(Error, "Score not saved");
    notices.add(Warning, "Late input");
    notices.add(Error, "Replay failed");
    notices.add(Error, "Score not saved");
    notices.add(Info, "");
    ASSERT_EQ(notices.items().size(), 4u);
    EXPECT_EQ(notices.items()[0].message, "Score not saved");
    EXPECT_EQ(notices.items()[1].message, "Replay failed");
    EXPECT_EQ(notices.items()[2].level, Warning);
    EXPECT_EQ(notices.items()[3].level, Info);
}

TEST(Prism, StackedSelectionAndInterruption) {
    using enum prism::Severity;
    prism::Notices notices;
    for (int i = 0; i < 9; ++i) {
        notices.add(Error, std::to_string(i) +
                               " Unsaved matches lost on quit. F9 retries and may save edits.");
    }
    prism::NoticeLayer layer;
    for (int scale : {1, 2}) {
        const int width = 960 * scale;
        std::vector<uint32_t> pixels(width * 540 * scale);
        std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> buffer(
            cairo_image_surface_create_for_data(reinterpret_cast<unsigned char *>(pixels.data()),
                                                CAIRO_FORMAT_RGB24, width, 540 * scale, width * 4),
            cairo_surface_destroy);
        std::unique_ptr<cairo_t, decltype(&cairo_destroy)> c(cairo_create(buffer.get()),
                                                             cairo_destroy);
        auto paint = [&](const prism::Notices &current, uint32_t background) {
            std::ranges::fill(pixels, background);
            cairo_surface_mark_dirty(buffer.get());
            layer.paint(c.get(), prism::Region::Selection, current);
            cairo_surface_flush(buffer.get());
        };
        for (uint32_t background : {0u, 0xffffffu}) {
            paint(notices, background);
            const auto first = pixels;
            paint(notices, background);
            EXPECT_EQ(first, pixels);
            auto sample = [&](int x, int y) { return pixels[(y * width + x) * scale] & 0xffffff; };
            EXPECT_EQ(sample(14, 106), prism::warning);
            EXPECT_EQ(sample(615, 58), prism::panel);
            EXPECT_EQ(sample(615, 324), prism::panel);
            EXPECT_EQ(sample(80, 240), background);
            EXPECT_EQ(sample(680, 270), background);
            paint({}, background);
            EXPECT_TRUE(std::ranges::all_of(pixels, [&](auto p) { return p == background; }));
        }
    }
}

TEST(Prism, DisplayTrialCountdown) {
    std::vector<uint32_t> pixels(960 * 540);
    std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> buffer(
        cairo_image_surface_create_for_data(reinterpret_cast<unsigned char *>(pixels.data()),
                                            CAIRO_FORMAT_RGB24, 960, 540, 960 * 4),
        cairo_surface_destroy);
    std::unique_ptr<cairo_t, decltype(&cairo_destroy)> c(cairo_create(buffer.get()), cairo_destroy);
    auto draw = [&](int now) {
        prism::displayTrial(c.get(), 15000, now);
        cairo_surface_flush(buffer.get());
        return pixels;
    };
    const auto first = draw(0);
    EXPECT_TRUE(first == draw(999));
    EXPECT_FALSE(first == draw(1000));
    const auto expired = draw(15000);
    EXPECT_TRUE(expired == draw(15001));
    EXPECT_EQ(first[480 * 960 + 3] & 0xffffff, prism::focus);
    EXPECT_EQ(first[495 * 960 + 630] & 0xffffff, prism::keycap);
}

TEST(Prism, SelectionWaitsForPanelDismissal) {
    char path[] = "/tmp/panel-XXXXXX";
    ASSERT_TRUE(mkdtemp(path));
    const std::filesystem::path root = path;
    auto entry = root / "music_select.luaskin";
    std::ofstream(entry) << R"(
local row={dst={{x=0,y=0,w=40,h=10}}}
return {type=5,w=960,h=540,songlist={center=0,clickable={0},liston={row},listoff={row}},
 text={{id="title",ref=10}},destination={{id="title",dst=row.dst},
 {id="default_optionpanel_option_panel1",op={-21},timer=31,loop=300,
 dst={{time=0,x=0,y=0,w=960,h=540},{time=300,x=-960}}}}}
)";
    Selection skin(entry, {});
    settings::Frame frame(SDL_CreateSurface(960, 540, SDL_PIXELFORMAT_XRGB8888),
                          SDL_DestroySurface);
    ASSERT_TRUE(frame);
    PreviewRenderer renderer(*frame);
    prism::Notices notices;
    notices.add(prism::Severity::Error, "Pending");
    skin.sample({.us = 1000000}, 1);
    for (int elapsed : {0, 150000, 300000}) {
        skin.sample({.us = 1400000 + elapsed});
        ASSERT_TRUE(renderer.present(skin, {}, {}, notices));
        auto pixel = static_cast<uint32_t *>(frame->pixels)[106 * 960 + 17] & 0xffffff;
        EXPECT_EQ(pixel == prism::panel, elapsed == 300000);
    }
    std::filesystem::remove_all(root);
}

TEST(Prism, CourseNoticeClearsPassBanner) {
    char path[] = "/tmp/course-result-XXXXXX";
    ASSERT_TRUE(mkdtemp(path));
    const std::filesystem::path root = path, dir = root / "WMII_FHD/result";
    std::filesystem::create_directories(dir);
    std::ofstream(dir / "courseResult.luaskin") << "return {w=1920,h=1080,destination={}}";
    play::Timeline timeline(bms::parse("#BPM 120\n#00019:01\n", 0, true));
    play::Stage stage;
    stage.state.screen = play::Screen::Result;
    stage.state.course = stage.state.unsaved = true;
    std::stop_source stop;
    stage.draw(stop.get_token(), 0, root, dir, timeline, bms::layout(bms::Mode::Normal, 0),
               [&](auto pixels, const Selection &) {
                   EXPECT_EQ(pixels[95 * 960 + 460] & 0xffffff, 0u);
                   EXPECT_EQ(pixels[202 * 960 + 324] & 0xffffff, prism::panel);
                   stop.request_stop();
               },
               {960, 540});
    EXPECT_FALSE(stage.failed);
    std::filesystem::remove_all(root);
}
