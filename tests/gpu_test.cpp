#include "bitmap_font.hpp"
#include "glx_window.hpp"
#include "gpu.hpp"
#include "selection.hpp"
#include "stage_display.hpp"
#include <GLES3/gl3.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

TEST(Gpu, OrderedBlendingAndClipping) {
    skin::Gpu gpu(0, 8, 8);
    skin::Target target{nullptr, 8, 8, 8, 8. / 1920, 8. / 1080, true, &gpu};
    skin::Sheet red(0xffff0000), blue(0x800000ff);
    Element q{};
    q.w = 1920;
    q.h = 1080;
    q.sw = q.sh = 1;
    gpu.begin();
    target.draw(red, q, false, nullptr);
    q.clip = {0, 0, 960, 540};
    target.draw(blue, q, false, nullptr);
    auto pixels = gpu.read();
    EXPECT_EQ(pixels[0] & 0xffffff, 0xff0000);
    EXPECT_EQ(pixels[56] & 0xffffff, 0x7f0080);
    EXPECT_EQ(pixels[63] & 0xffffff, 0xff0000);
}

TEST(Gpu, SkinCompositing) {
    skin::Gpu gpu(0, 8, 8);
    skin::Sheet bg(0xff465c93), src(0);
    src.width = src.height = 2;
    std::array<uint32_t, 64> expected;
    skin::Target cpu{expected.data(), 8, 8, 8, 8. / 1920, 8. / 1080, true};
    auto target = cpu;
    target.gpu = &gpu;
    for (int blend : {0, 2, 3, 4, 9}) {
        for (bool filter : {false, true}) {
            for (unsigned alpha : {0, 1, 127, 128, 254, 255}) {
                src.pixels = {alpha << 24 | 0xff7711, 0x00abcdef, 0x89aa2255, 0xff555555};
                gpu.begin();
                expected.fill(0);
                for (auto t : {cpu, target}) {
                    Element e{};
                    e.w = 1920;
                    e.h = 1080;
                    e.sw = e.sh = 1;
                    t.draw(bg, e);
                    e.sw = e.sh = 2;
                    e.filter = filter;
                    e.blend = blend;
                    e.tint = {155, 210, 176, 183};
                    t.draw(src, e);
                }
                auto actual = gpu.read();
                for (size_t i = 0; i < 64; i++) {
                    for (int bit : {0, 8, 16}) {
                        ASSERT_NEAR((actual[i] >> bit) & 255, (expected[i] >> bit) & 255, 1)
                            << blend << " " << filter << " " << alpha << " " << i;
                    }
                }
            }
        }
    }
}

TEST(Gpu, PremultipliedVideo) {
    skin::Gpu gpu(0, 8, 8);
    gpu.begin();
    Element e{};
    e.w = 1920;
    e.h = 1080;
    uint32_t pixel = 0x80800000;
    gpu.picture(&pixel, 1, 1, e, 0);
    EXPECT_EQ(gpu.read()[0] & 0xffffff, 0x800000);
}

// Run only under a private X server. Default CI exercises pbuffers.
TEST(Gpu, Window) {
    if (!std::getenv("SEPTONE_TEST_X11")) {
        GTEST_SKIP();
    }
    skin::initializeX11();
    ASSERT_TRUE(SDL_Init(SDL_INIT_VIDEO)) << SDL_GetError();
    auto window = SDL_CreateWindow("GPU lifecycle", 960, 540, 0);
    ASSERT_NE(window, nullptr);
    auto renderer = SDL_CreateRenderer(window, nullptr);
    ASSERT_NE(renderer, nullptr);
    auto xid = SDL_GetNumberProperty(SDL_GetWindowProperties(window),
                                     SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
    ASSERT_TRUE(xid);
    for (int i = 0; i < 3; ++i) {
        ASSERT_TRUE(SDL_RenderClear(renderer));
        ASSERT_TRUE(SDL_RenderPresent(renderer));
        ASSERT_TRUE(SDL_SyncWindow(window));
        std::jthread worker([=] {
            try {
                skin::Gpu gpu(xid, 960, 540, i != 1);
                if (auto expected = std::getenv("SEPTONE_TEST_RENDERER")) {
                    auto name = reinterpret_cast<const char *>(glGetString(GL_RENDERER));
                    ASSERT_TRUE(name);
                    EXPECT_TRUE(std::string_view(name).contains(expected)) << name;
                }
                skin::Target target{nullptr, 960, 540, 960, .5, .5, true, &gpu};
                skin::Sheet gray(0xff808080);
                Element quad{};
                quad.w = 1920;
                quad.h = 1080;
                quad.sw = quad.sh = 1;
                for (int j = 0; j < 4; j++) {
                    gpu.begin();
                    target.draw(gray, quad);
                    ASSERT_EQ(gpu.read().at(0) & 0xffffff, 0x808080u);
                    gpu.present();
                }
            } catch (const std::exception &error) {
                ADD_FAILURE() << error.what();
            }
        });
    }
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
}

TEST(Gpu, ResizedViewport) {
    skin::Gpu gpu(0, 16, 15);
    skin::Target target{nullptr, 16, 15, 16, 16. / 1920, 15. / 1080, true, &gpu};
    skin::Sheet red(0xffff0000);
    Element q{};
    q.w = 1920;
    q.h = 1080;
    q.sw = q.sh = 1;
    gpu.viewport(0, 3, 16, 9);
    gpu.begin();
    target.draw(red, q, false, nullptr);
    auto pixels = gpu.read();
    for (int y = 0; y < 15; ++y) {
        for (int x = 0; x < 16; ++x) {
            EXPECT_EQ(pixels[y * 16 + x] & 0xffffff, y < 3 || y >= 12 ? 0 : 0xff0000);
        }
    }
}

namespace {
using Bytes = std::vector<unsigned char>;

Bytes tga() {
    // Uncompressed BGRA, bottom row first. Preserve alpha and hidden RGB.
    return {
        0,   0, 2,   0,   0, 0,   0, 0,  0, 0, 0, 0, 2, 0, 2, 0, 32, 8, // Header
        255, 0, 0,   128, 1, 2,   3, 0,                                 // Bottom
        0,   0, 255, 255, 0, 255, 0, 255                                // Top
    };
}

class BitmapAssets : public testing::Test {
protected:
    std::filesystem::path root;
    const TextStyle style{.size = 240, .box = {240, 240, 900, 240}};

    void SetUp() override {
        auto path = (std::filesystem::temp_directory_path() / "bitmap-XXXXXX").string();
        ASSERT_NE(mkdtemp(path.data()), nullptr);
        root = path;
        write(tga());
    }

    void TearDown() override {
        if (!root.empty()) {
            std::filesystem::remove_all(root);
        }
    }

    void write(const Bytes &bytes) const {
        std::ofstream out(root / "page.tga", std::ios::binary);
        out.write(reinterpret_cast<const char *>(bytes.data()), bytes.size());
        out.close();
        ASSERT_TRUE(out);
    }

    std::string descriptor(std::string second = "x=1 y=0 width=1 height=1 page=0") const {
        return std::string(R"(info size=1
common base=1 pages=1
page id=0 file="page.tga"
char id=65 x=0 y=0 width=1 height=1 page=0 xoffset=0 yoffset=0 xadvance=1
char id=66 )") +
               second + " xoffset=1 yoffset=0 xadvance=1\n";
    }

    std::filesystem::path font(const std::string &contents) const {
        const auto file = root / "test.fnt";
        std::ofstream(file) << contents;
        return file;
    }
};

TEST_F(BitmapAssets, BottomUpBgraWithOptionalId) {
    for (int id : {0, 3}) {
        auto bytes = tga();
        bytes[0] = id;
        bytes.insert(bytes.begin() + 18, id, 42);
        write(bytes);
        skin::Sheet page((root / "page.tga").string(), 4);
        EXPECT_EQ(page.width, 2);
        EXPECT_EQ(page.height, 2);
        EXPECT_EQ(page.pixels,
                  (std::vector<uint32_t>{0xffff0000, 0xff00ff00, 0x800000ff, 0x00030201}));
    }
}

TEST_F(BitmapAssets, RejectsIncompleteOversizedAndUnsupportedTga) {
    auto reject = [&](const Bytes &bytes, size_t budget = 8192u * 8192u) {
        write(bytes);
        skin::Sheet page((root / "page.tga").string(), budget);
        EXPECT_TRUE(page.pixels.empty());
        EXPECT_EQ(page.width, 0);
        EXPECT_EQ(page.height, 0);
    };
    for (size_t length : {17, 18, 25, 33}) {
        SCOPED_TRACE(length);
        auto bytes = tga();
        bytes.resize(length);
        reject(bytes);
    }
    reject(tga(), 3);

    // ID past EOF, color map, RLE, zero dimensions, 24-bit and top-down.
    constexpr std::pair<int, int> invalid[] = {{0, 20}, {1, 1},   {2, 10}, {12, 0},
                                               {14, 0}, {16, 24}, {17, 40}};
    for (auto [offset, value] : invalid) {
        SCOPED_TRACE(offset);
        auto bytes = tga();
        bytes[offset] = value;
        reject(bytes);
    }

    // Provide complete rows so a missing dimension check cannot hide behind EOF.
    for (int offset : {13, 15}) {
        auto bytes = tga();
        bytes[offset] = 32;
        bytes.resize(18 + 8194 * 2 * 4);
        reject(bytes);
    }
}

TEST_F(BitmapAssets, RejectsMalformedFontMetadata) {
    const auto valid = descriptor();
    std::array<uint32_t, 32 * 18> pixels{};
    skin::Target target{pixels.data(), 32, 18, 32, 1. / 60, 1. / 60, true};
    auto reject = [&](const std::string &record) {
        SCOPED_TRACE(record.substr(0, 40));
        skin::BitmapFont face(font(valid + record + "\n"));
        EXPECT_FALSE(face.draw("A", style, target, {}));
    };
    reject("info size=1 padding=1,2,3");
    reject("info size=1 face=\"open");
    reject("common base=1 pages=2");
    reject("common base=1 pages=1 packed=1");
    reject("page id=0 file=\"page.tga\"");
    reject("kerning first=65 second=66 amount=abc");
    reject("info size=1 " + std::string(8192, ' '));

    auto nested = valid;
    nested.insert(nested.find("page.tga"), "./");
    skin::BitmapFont face(font(nested));
    EXPECT_FALSE(face.draw("A", style, target, {}));
}

TEST_F(BitmapAssets, InvalidFieldsOrBoundsRejectWholeLine) {
    for (auto fields :
         {"x=0 y=0 height=1 page=0", "x=0 y=0 width=1x height=1 page=0",
          "x=-1 y=0 width=1 height=1 page=0", "x=2147483648 y=0 width=1 height=1 page=0",
          "x=0 y=0 width=1 height=1 page=1", "x=1 y=0 width=2 height=1 page=0",
          "x=0 y=1 width=1 height=2 page=0"}) {
        SCOPED_TRACE(fields);
        skin::BitmapFont face(font(descriptor(fields)));
        std::array<uint32_t, 32 * 18> pixels{};
        skin::Target target{pixels.data(), 32, 18, 32, 1. / 60, 1. / 60, true};
        EXPECT_FALSE(face.draw("AB", style, target, {}));
        EXPECT_TRUE(std::ranges::all_of(pixels, [](auto p) { return p == 0; }));
    }
}

// Compare every RGB channel including edges. Allow one byte step for RGBA8
// blending and shader rounding. No displaced or excluded pixels.
auto compareFrames(auto draw) {
    std::array<uint32_t, 32 * 18> pixels{};
    skin::Target target{pixels.data(), 32, 18, 32, 1. / 60, 1. / 60, true};
    draw(target);
    skin::Gpu gpu(0, 32, 18);
    gpu.begin();
    target.pixels = nullptr;
    target.gpu = &gpu;
    draw(target);
    const auto actual = gpu.read();
    for (size_t i = 0; i < pixels.size(); ++i) {
        for (int bit : {0, 8, 16}) {
            EXPECT_NEAR((actual[i] >> bit) & 255, (pixels[i] >> bit) & 255, 1) << i << " " << bit;
        }
    }
    return pixels;
}

TEST_F(BitmapAssets, FilteredGlyphsMatchAcrossRenderers) {
    skin::BitmapFont face(font(descriptor()));
    const auto pixels = compareFrames([&](skin::Target target) {
        const auto metrics = face.draw("AB", style, target, {});
        ASSERT_TRUE(metrics);
        EXPECT_EQ(metrics->glyphs, 2u);
        EXPECT_EQ(metrics->width, 720);
    });
    EXPECT_GT((pixels[11 * 32 + 5] >> 16) & 255, 200u);
    EXPECT_EQ(pixels[11 * 32 + 9], 0u);
    EXPECT_GT((pixels[11 * 32 + 14] >> 8) & 255, 200u);
}

TEST(Gpu, RotatedAtlasCells) {
    skin::Sheet atlas(0);
    atlas.width = 4;
    atlas.height = 3;
    atlas.pixels.assign(12, 0xff0000ff);
    atlas.pixels[5] = 0xffff0000;
    atlas.pixels[6] = 0xff00ff00;
    for (int angle : {0, 90, 31}) {
        SCOPED_TRACE(angle);
        Element e{.x = 600,
                  .y = 420,
                  .w = 720,
                  .h = 240,
                  .sx = 1,
                  .sy = 1,
                  .sw = 2,
                  .sh = 1,
                  .angle = angle};
        const auto pixels = compareFrames([&](skin::Target target) { target.draw(atlas, e); });
        if (angle == 31) {
            EXPECT_EQ(pixels[11 * 32 + 12], 0xffff0000u);
        }
        EXPECT_EQ(std::ranges::count(pixels, 0xff0000ffu), 0);
        EXPECT_EQ(pixels[angle == 90 ? 12 * 32 + 16 : 9 * 32 + 14], 0xffff0000u);
        EXPECT_EQ(pixels[angle == 90 ? 5 * 32 + 16 : 8 * 32 + 17], 0xff00ff00u);
    }
}
} // namespace

namespace {
using Reply = std::unique_ptr<xcb_get_image_reply_t, decltype(&std::free)>;

Reply column(xcb_connection_t *reader, uint32_t window) {
    auto cookie = xcb_get_image(reader, XCB_IMAGE_FORMAT_Z_PIXMAP, window, 480, 0, 1, 540, ~0u);
    return {xcb_get_image_reply(reader, cookie, nullptr), std::free};
}

uint32_t pixel(const Reply &reply, int row) {
    uint32_t value{};
    std::memcpy(&value, xcb_get_image_data(reply.get()) + 4 * row, sizeof(value));
    return value & 0xffffff;
}
} // namespace

TEST(Gpu, CompleteSoftwareFrames) {
    if (!std::getenv("SEPTONE_TEST_X11")) {
        GTEST_SKIP();
    }
    skin::initializeX11();
    ASSERT_TRUE(SDL_Init(SDL_INIT_VIDEO));
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("Software presentation", 960, 540, 0), SDL_DestroyWindow);
    ASSERT_TRUE(window);
    ASSERT_TRUE(SDL_SyncWindow(window.get()));
    auto xid = SDL_GetNumberProperty(SDL_GetWindowProperties(window.get()),
                                     SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
    ASSERT_TRUE(xid);
    std::unique_ptr<xcb_connection_t, decltype(&xcb_disconnect)> reader(
        xcb_connect(nullptr, nullptr), xcb_disconnect);
    ASSERT_FALSE(xcb_connection_has_error(reader.get()));
    {
        play::detail::Canvas canvas(xid, {960, 540}, false);
        auto paint = [&](unsigned color, SDL_Rect view) {
            canvas.box(0, 0, 1920, 1080, color);
            canvas.present({960, 540}, view, {960, 540});
            return column(canvas.connection.get(), xid);
        };
        const SDL_Rect full{0, 0, 960, 540};
        auto first = paint(0xff0000, full);
        ASSERT_TRUE(first);
        ASSERT_EQ(xcb_get_image_data_length(first.get()), 540 * 4);
        ASSERT_EQ(pixel(first, 0), 0xff0000u);
        int samples = 0;
        std::jthread observer([&](std::stop_token stop) {
            do {
                auto frame = column(reader.get(), xid);
                ASSERT_TRUE(frame);
                ASSERT_EQ(xcb_get_image_data_length(frame.get()), 540 * 4);
                auto top = pixel(frame, 0);
                ASSERT_TRUE(top == 0xff0000 || top == 0xff00);
                ASSERT_EQ(top, pixel(frame, 539));
                ++samples;
            } while (!stop.stop_requested());
        });
        for (int i = 0; i < 50; ++i) {
            auto expected = i % 2 ? 0xff0000u : 0xff00u;
            auto frame = paint(expected, full);
            ASSERT_TRUE(frame);
            ASSERT_EQ(pixel(frame, 270), expected);
        }
        observer.request_stop();
        observer.join();
        EXPECT_GT(samples, 0);
        auto scaled = paint(0xff, {0, 100, 960, 340});
        ASSERT_TRUE(scaled);
        EXPECT_EQ(pixel(scaled, 0), 0u);
        EXPECT_EQ(pixel(scaled, 270), 0xffu);
        EXPECT_EQ(pixel(scaled, 539), 0u);
    }
    window.reset();
    SDL_Quit();
}

TEST(Gpu, InvalidWindowDoesNotTerminateClient) {
    if (!std::getenv("SEPTONE_TEST_X11")) {
        GTEST_SKIP();
    }

    skin::initializeX11();
    EXPECT_THROW(skin::Gpu(0xffffffffu, 960, 540), std::runtime_error);
}
