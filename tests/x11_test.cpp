#include "preview_renderer.hpp"
#include "prism.hpp"
#include "selection.hpp"
#include <fstream>
#include <filesystem>
#include "glx_window.hpp"
#include "gpu.hpp"
#include "stage_display.hpp"
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <SDL3/SDL.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <gtest/gtest.h>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <xcb/xcb.h>

// Only run this executable on an isolated virtual X server.
int main(int argc, char **argv) {
    auto api = std::getenv("SEPTONE_TEST_API");
    if (!api || (std::string_view(api) != "EGL" && std::string_view(api) != "GLX")) {
        std::fprintf(stderr, "Use an isolated X server and set SEPTONE_TEST_API to EGL or GLX.\n");
        return 1;
    }

    skin::initializeX11();
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}

TEST(WindowGpu, Window) {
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
                auto api = eglGetCurrentContext() == EGL_NO_CONTEXT ? "GLX" : "EGL";
                EXPECT_STREQ(api, std::getenv("SEPTONE_TEST_API"));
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

TEST(WindowGpu, CompleteSoftwareFrames) {
    ASSERT_TRUE(SDL_Init(SDL_INIT_VIDEO));
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("Software presentation", 960, 540, 0), SDL_DestroyWindow);
    ASSERT_TRUE(window);
    ASSERT_TRUE(SDL_SetWindowPosition(window.get(), 0, 0));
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
        std::atomic<int> samples{};
        std::jthread observer([&](std::stop_token stop) {
            do {
                auto frame = column(reader.get(), xid);
                ASSERT_TRUE(frame);
                ASSERT_EQ(xcb_get_image_data_length(frame.get()), 540 * 4);
                auto top = pixel(frame, 0);
                ASSERT_TRUE(top == 0xff0000 || top == 0xff00);
                for (int row = 1; row < 540; row++) {
                    ASSERT_EQ(top, pixel(frame, row));
                }
                ++samples;
            } while (!stop.stop_requested());
        });
        for (int i = 0; i < 50; ++i) {
            auto expected = i % 2 ? 0xff0000u : 0xff00u;
            auto frame = paint(expected, full);
            ASSERT_TRUE(frame);
            ASSERT_EQ(pixel(frame, 270), expected);
        }
        int observed = samples.load();
        observer.request_stop();
        observer.join();
        EXPECT_GE(observed, 10);
        auto scaled = paint(0xff, {0, 100, 960, 340});
        ASSERT_TRUE(scaled);
        EXPECT_EQ(pixel(scaled, 0), 0u);
        EXPECT_EQ(pixel(scaled, 270), 0xffu);
        EXPECT_EQ(pixel(scaled, 539), 0u);
    }
    window.reset();
    SDL_Quit();
}

TEST(WindowGpu, InvalidWindowDoesNotTerminateClient) {
    EXPECT_THROW(skin::Gpu(0xffffffffu, 960, 540), std::runtime_error);
}

TEST(WindowGpu, DestroyedDrawableStopsPresentation) {
    ASSERT_TRUE(SDL_Init(SDL_INIT_VIDEO));
    auto window = SDL_CreateWindow("Lost drawable", 960, 540, 0);
    ASSERT_TRUE(window);
    ASSERT_TRUE(SDL_SetWindowPosition(window, 0, 0));
    auto renderer = SDL_CreateRenderer(window, nullptr);
    ASSERT_TRUE(renderer);
    auto parent = SDL_GetNumberProperty(SDL_GetWindowProperties(window),
                                        SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
    ASSERT_TRUE(parent);
    ASSERT_TRUE(SDL_SyncWindow(window));

    std::unique_ptr<xcb_connection_t, decltype(&xcb_disconnect)> owner(
        xcb_connect(nullptr, nullptr), xcb_disconnect);
    ASSERT_FALSE(xcb_connection_has_error(owner.get()));
    auto child = xcb_generate_id(owner.get());
    xcb_create_window(owner.get(), XCB_COPY_FROM_PARENT, child, parent, 0, 0, 960, 540, 0,
                      XCB_WINDOW_CLASS_INPUT_OUTPUT, XCB_COPY_FROM_PARENT, 0, nullptr);
    xcb_map_window(owner.get(), child);
    ASSERT_TRUE(column(owner.get(), child));
    std::jthread worker([&] {
        std::unique_ptr<skin::Gpu> gpu;
        ASSERT_NO_THROW(gpu = std::make_unique<skin::Gpu>(child, 960, 540));
        ASSERT_NO_THROW(gpu->begin());
        ASSERT_NO_THROW(gpu->present());
        auto request = xcb_destroy_window_checked(owner.get(), child);
        ASSERT_EQ(xcb_request_check(owner.get(), request), nullptr);
        EXPECT_THROW(
            {
                for (int i = 0; i < 8; i++) {
                    gpu->begin();
                    gpu->present();
                }
            },
            std::runtime_error);
    });
    worker.join();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
}

// Limit fault injection to calls from this test executable on the current worker.
// The dynamically linked SDL renderer continues to use the real entry points.
namespace {
thread_local bool rejectBinding{};
thread_local int rejectWidth{};
thread_local bool rejected{};
thread_local bool triedGlx{};
}

extern "C" void __real_glTexImage2D(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum,
                                    const void *);

extern "C" void __wrap_glTexImage2D(GLenum target, GLint level, GLint format, GLsizei width,
                                    GLsizei height, GLint border, GLenum type, GLenum dataType,
                                    const void *pixels) {
    __real_glTexImage2D(target, level, format,
                        (rejectWidth == width || rejectWidth == -1) ? -1 : width, height, border,
                        type, dataType, pixels);
}

extern "C" EGLBoolean __real_eglMakeCurrent(EGLDisplay, EGLSurface, EGLSurface, EGLContext);

extern "C" EGLBoolean __wrap_eglMakeCurrent(EGLDisplay d, EGLSurface draw, EGLSurface read,
                                            EGLContext context) {
    if (rejectBinding && context != EGL_NO_CONTEXT) {
        rejected = true;
        return EGL_FALSE;
    }
    return __real_eglMakeCurrent(d, draw, read, context);
}

extern "C" const char *__real_glXQueryExtensionsString(_XDisplay *, int);

extern "C" const char *__wrap_glXQueryExtensionsString(_XDisplay *display, int screen) {
    if (rejectBinding) {
        triedGlx = true;
        return "";
    }
    return __real_glXQueryExtensionsString(display, screen);
}

TEST(WindowGpu, FailedBindingReleasesWindowForRetry) {
    ASSERT_TRUE(SDL_Init(SDL_INIT_VIDEO));
    auto window = SDL_CreateWindow("Binding retry", 960, 540, 0);
    ASSERT_TRUE(window);
    auto renderer = SDL_CreateRenderer(window, nullptr);
    ASSERT_TRUE(renderer);
    auto id = SDL_GetNumberProperty(SDL_GetWindowProperties(window),
                                    SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
    ASSERT_TRUE(id);
    ASSERT_TRUE(SDL_SyncWindow(window));
    std::jthread worker([id] {
        rejectBinding = true;
        EXPECT_THROW(skin::Gpu(id, 960, 540), std::runtime_error);
        EXPECT_TRUE(rejected);
        EXPECT_TRUE(triedGlx);
        EXPECT_EQ(eglGetCurrentContext(), EGL_NO_CONTEXT);
        rejectBinding = false;
        EXPECT_NO_THROW({
            skin::Gpu retry(id, 960, 540);
            retry.begin();
            retry.present();
        });
    });
    worker.join();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
}

namespace {
std::filesystem::path selectionEntry(const char *directory) {
    auto entry = std::filesystem::path(directory) / "music_select.luaskin";
    std::ofstream(entry) << R"(
local row={dst={{x=0,y=0,w=40,h=10}}}
return {type=5,w=1920,h=1080,songlist={center=0,clickable={0},liston={row},listoff={row}},
 text={{id="title",ref=10}},destination={{id="title",dst=row.dst},
 {id="default_optionpanel_option_panel1",op={-21},timer=31,loop=300,
 dst={{time=0,x=0,y=0,w=1920,h=1080},{time=300,x=-1920}}}}}
)";
    return entry;
}
} // namespace

TEST(WindowGpu, SelectionRestoresPanelTimingAndHandlesFailedBinding) {
    ASSERT_TRUE(SDL_Init(SDL_INIT_VIDEO));
    char directory[] = "/tmp/selection-XXXXXX";
    ASSERT_TRUE(mkdtemp(directory));
    Selection skin(selectionEntry(directory), {});
    std::filesystem::remove_all(directory);
    auto window = SDL_CreateWindow("Selection", 960, 540, 0);
    ASSERT_TRUE(window);
    ASSERT_TRUE(SDL_SetWindowPosition(window, 0, 0));
    ASSERT_TRUE(SDL_SyncWindow(window));
    auto id = SDL_GetNumberProperty(SDL_GetWindowProperties(window),
                                    SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
    std::unique_ptr<xcb_connection_t, decltype(&xcb_disconnect)> reader(
        xcb_connect(nullptr, nullptr), xcb_disconnect);
    ASSERT_FALSE(xcb_connection_has_error(reader.get()));
    {
        PreviewRenderer renderer(window);
        prism::Notices notices;
        notices.add(prism::Severity::Error, "Pending");
        skin.sample({.us = 1000000}, 1);
        for (int elapsed : {0, 150000, 300000}) {
            skin.sample({.us = 1400000 + elapsed});
            for (int i = 0; i < 4; ++i) {
                ASSERT_TRUE(renderer.present(skin, {}, {}, notices)) << SDL_GetError();
            }
            ASSERT_TRUE(renderer.accelerated());
            auto frame = column(reader.get(), id);
            ASSERT_TRUE(frame);
            EXPECT_EQ(pixel(frame, 106) == prism::panel, elapsed == 300000);
            renderer.release();
        }

        settings::Editor editor({});
        editor.press(SDL_SCANCODE_F2, SDL_GetTicksNS());
        auto software = settings::render(editor);
        ASSERT_TRUE(software);
        for (int i = 0; i < 4; ++i) {
            ASSERT_TRUE(renderer.settingsScreen(editor));
        }
        auto settings = column(reader.get(), id);
        ASSERT_TRUE(settings);
        for (int i = 0; i < 540; ++i) {
            auto value = static_cast<const uint32_t *>(software->pixels)[i * 960 + 480];
            ASSERT_EQ(pixel(settings, i), value & 0xffffff) << i;
        }
        renderer.release();
        rejectBinding = true;
        auto ok = renderer.present(skin);
        rejectBinding = false;
        EXPECT_TRUE(ok) << SDL_GetError();
        EXPECT_FALSE(renderer.accelerated());
        for (int sync : {0, 1}) {
            renderer.synchronize(sync);
            int actual{};
            ASSERT_TRUE(SDL_GetRenderVSync(SDL_GetRenderer(window), &actual));
            EXPECT_EQ(actual, sync);
        }
    }
    SDL_DestroyWindow(window);
    SDL_Quit();
}

TEST(WindowGpu, DeferredUploadsRetryTheCompleteFrame) {
    ASSERT_TRUE(SDL_Init(SDL_INIT_VIDEO));
    char directory[] = "/tmp/selection-XXXXXX";
    ASSERT_TRUE(mkdtemp(directory));
    Selection skin(selectionEntry(directory), {});
    std::filesystem::remove_all(directory);
    skin.sample({.us = 2000000});
    settings::Editor editor({});
    editor.press(SDL_SCANCODE_F2, SDL_GetTicksNS());

    for (int attempt = 0; attempt < 4; ++attempt) {
        SCOPED_TRACE(attempt);
        std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
            SDL_CreateWindow("Upload recovery", 960, 540, 0), SDL_DestroyWindow);
        ASSERT_TRUE(window);
        ASSERT_TRUE(SDL_SyncWindow(window.get()));
        PreviewRenderer renderer(window.get());
        prism::Notices notices;
        notices.add(prism::Severity::Error, "Test");
        history::Lines lines{};
        if (attempt == 1) {
            lines.front() = "Panel";
        }
        // Reject any upload, the transient panel, the notice or the settings raster.
        rejectWidth = attempt == 0 ? -1 : attempt == 1 ? 1 : 960;
        bool shown = attempt == 3 ? renderer.settingsScreen(editor)
                                  : renderer.present(skin, lines, {}, notices);
        rejectWidth = 0;
        EXPECT_TRUE(shown) << SDL_GetError();
        EXPECT_FALSE(renderer.accelerated());
        EXPECT_TRUE(renderer.present(skin));
    }
    SDL_Quit();
}
