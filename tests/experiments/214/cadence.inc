#include "preview_renderer.hpp"
#include "frame.hpp"
#include <cinttypes>
#include "selection.hpp"
#include <chrono>
extern thread_local Uint64 submitted;

TEST(WindowGpu, Cadence) {
    using namespace play;
    ASSERT_TRUE(SDL_Init(SDL_INIT_VIDEO));
    const bool sync = !std::getenv("CADENCE_CAP");
    auto window = SDL_CreateWindow("Cadence", 2560, 1440, 0);
    ASSERT_TRUE(window);
    ASSERT_TRUE(SDL_SyncWindow(window));
    auto root = std::getenv("SEPTONE_PLAY_ROOT");
    auto path = std::getenv("SEPTONE_PLAY_CHART");
    ASSERT_TRUE(path && root);
    auto chart = bms::source(path).decode(0, true);
    Timeline timeline(chart);
    skins::Set daily{{"", "", root}};
    auto dir = std::filesystem::path(path).parent_path();
    Selection skin(std::filesystem::path(root) / "Luxe_Flat/music_select.luaskin");

    {
        PreviewRenderer preview(window);
#ifndef BASELINE
        preview.synchronize(sync);
#endif
        auto select = [&](int count) {
#ifndef BASELINE
            FramePacer pacer;
#endif
            for (int i = 0; i < count; i++) {
                auto start = SDL_GetTicksNS();
                if (i >= 30 && i % 6 == 0) {
                    skin.move(1);
                }
                skin.panel(0, {}, true);
                ASSERT_TRUE(preview.present(skin));
                auto end = SDL_GetTicksNS();
#ifdef BASELINE
                auto deadline = std::max<Uint64>(end, start + 16 * SDL_NS_PER_MS);
#else
                ASSERT_TRUE(preview.accelerated());
                auto deadline =
                    Uint64(pacer
                               .wake(std::chrono::nanoseconds(start), std::chrono::nanoseconds(end),
                                     143910, true, sync, sync ? 0 : 144, false)
                               .count());
#endif
                if (deadline > end) {
                    SDL_DelayNS(deadline - end);
                }
                std::printf("S %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 "\n", start, submitted,
                            end, SDL_GetTicksNS());
            }
        };
        select(100);
#ifndef BASELINE
        preview.release();
#endif
        auto xid = SDL_GetNumberProperty(SDL_GetWindowProperties(window),
                                         SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
        for (int i = 0; i < 4; ++i) {
            Stage stage;
            stage.configured = &daily;
            stage.decided.emplace(chart, false);
            stage.decided->loadStage(chart, dir);
            stage.refreshMilliHz = 143910;
            auto &s = stage.state;
            s.screen = i == 0 ? Screen::Decide : i == 3 ? Screen::Result : Screen::Game;
            s.hidden = i == 2;
            s.unsaved = i == 3;
            s.skin.us = 2000000;
            s.skin.inputStart = 701000;
            s.now = 2000000;
            s.options.display.sync = sync;
            s.options.display.cap = sync ? 0 : 144;
            std::jthread render([&](std::stop_token stop) {
                stage.draw(stop, xid, root, dir, timeline, bms::layout(bms::Mode::Normal, 0), {},
                           {2560, 1440});
            });
            auto start = SDL_GetTicksNS();
            while (!stage.ready && !stage.failed && SDL_GetTicksNS() - start < 10000000000) {
                SDL_Delay(1);
            }
            ASSERT_TRUE(stage.ready);
            start = SDL_GetTicksNS();
            while (SDL_GetTicksNS() - start < (i == 1 || i == 2 ? 5000000000 : 2000000000)) {
                auto pump = SDL_GetTicksNS();
                {
                    std::lock_guard lock(stage.mutex);
                    s.now = s.skin.us = 2000000 + (pump - start) / 1000;
                    s.unsaved = i == 3 && pump - start < 1000000000;
#ifndef BASELINE
                    if (i == 1 || i == 2) {
                        stage.pumpNs = pump;
                    }
#endif
                }
                SDL_Delay(1);
            }
            render.request_stop();
            render.join();
            EXPECT_FALSE(stage.failed);
        }
        select(70);
    }
    SDL_DestroyWindow(window);
    SDL_Quit();
}
