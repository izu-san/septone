#include "gpu.hpp"
#include "selection.hpp"
#include <SDL3/SDL.h>
#include <gtest/gtest.h>
#include <thread>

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
    for (int blend : {0, 2, 3, 4, 9})
        for (bool filter : {false, true})
            for (unsigned alpha : {0, 1, 127, 128, 254, 255}) {
                src.pixels = {alpha << 24 | 0xff7711, 0x00abcdef, 0x89aa2255,
                              0xff555555};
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
                for (size_t i = 0; i < 64; i++)
                    for (int bit : {0, 8, 16})
                        ASSERT_NEAR((actual[i] >> bit) & 255,
                                    (expected[i] >> bit) & 255, 1)
                            << blend << " " << filter << " " << alpha << " "
                            << i;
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
    if (!std::getenv("SEPTONE_TEST_X11"))
        GTEST_SKIP();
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
                skin::Gpu gpu(xid, 960, 540);
                for (int j = 0; j < 4; j++) {
                    gpu.begin();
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
    skin::Target target{nullptr,    16,         15,   16,
                        16. / 1920, 15. / 1080, true, &gpu};
    skin::Sheet red(0xffff0000);
    Element q{};
    q.w = 1920;
    q.h = 1080;
    q.sw = q.sh = 1;
    gpu.viewport(0, 3, 16, 9);
    gpu.begin();
    target.draw(red, q, false, nullptr);
    auto pixels = gpu.read();
    for (int y = 0; y < 15; ++y)
        for (int x = 0; x < 16; ++x)
            EXPECT_EQ(pixels[y * 16 + x] & 0xffffff,
                      y < 3 || y >= 12 ? 0 : 0xff0000);
}
