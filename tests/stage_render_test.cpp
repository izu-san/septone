#include "note_renderer.hpp"
#include "stage_projection.hpp"
#include "stage.hpp"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <unistd.h>

namespace play {
namespace {
TEST(StageRender, LocalStageBackends) {
    auto path = std::getenv("SEPTONE_PLAY_CHART"), root = std::getenv("SEPTONE_PLAY_ROOT");
    if (!path || !root) {
        GTEST_SKIP();
    }

    auto chart = bms::source(path).decode(0, true);
    auto dir = std::filesystem::path(path).parent_path();
    Timeline timeline(chart);
    skins::Set daily{{"", "", root}};
    for (int scene = 0; scene < 3; ++scene) {
        std::array<std::vector<uint32_t>, 2> reference;
        for (bool gpu : {false, true}) {
            Stage stage;
            stage.configured = &daily;
            stage.decided.emplace(chart, false);
            stage.decided->loadStage(chart, dir);
            auto &s = stage.state;
            s.screen = scene ? Screen::Result : Screen::Decide;
            s.course = scene == 2;
            s.unsaved = scene == 1;
            s.skin.us = 2000000;
            s.skin.inputStart = 701000;
            s.skin.counts = {50, 0, 0, 0, 5, 0};
            s.scores = {100, 5};
            s.courseNotes = s.course ? 55 : 0;
            s.lamp = scoring::Lamp::Hard;
            std::stop_source stop;
            int frame = 0;
            stage.draw(
                stop.get_token(), 0, root, dir, timeline, bms::layout(bms::Mode::Normal, 0),
                [&](auto pixels, const Selection &) {
                    EXPECT_TRUE(
                        std::ranges::any_of(pixels, [](auto p) { return (p & 0xffffff) != 0; }));
                    auto &expected = reference.at(frame);
                    if (!gpu) {
                        expected.assign(pixels.begin(), pixels.end());
                    } else {
                        uint64_t error = 0;
                        for (size_t i = 0; i < pixels.size(); i++) {
                            for (int shift : {0, 8, 16}) {
                                error += std::abs(int((pixels[i] >> shift) & 255) -
                                                  int((expected.at(i) >> shift) & 255));
                            }
                        }
                        // Allow per-layer rounding differences between Cairo and GLES.
                        EXPECT_LT(double(error) / (3 * pixels.size()), 3.) << scene << " " << frame;
                    }
                    s.unsaved = false;
                    if (++frame == 2) {
                        stop.request_stop();
                    }
                },
                {1280, 720}, 144000, gpu);
            ASSERT_FALSE(stage.failed);
            ASSERT_EQ(frame, 2);
        }
    }
}

TEST(StageRender, AdjustmentReadoutBelongsToSkin) {
    char name[] = "/tmp/septone-XXXXXX";
    ASSERT_TRUE(mkdtemp(name));
    const std::filesystem::path root = name, dir = root / "WMII_FHD/play";
    std::filesystem::create_directories(dir);
    std::ofstream(dir / "play7ac.luaskin") << R"(
local state=require("main_state")
local lanes={}
for i=1,8 do lanes[i]={x=i*50,y=200,w=50,h=800} end
local function readout()
    return os.clock()>=1.8 and state.option(270) and state.number(14)==202
        and state.number(314)==100 and state.number(313)==state.number(312)*3//5
        and state.number(312)>0
end
return {type=0,w=1920,h=1080,note={id="notes",dst=lanes},
 destination={{id="notes"},
 {id="enabled",draw=function() return state.option(270) end,dst={{x=0,y=0,w=1,h=1}}},
 {id="values",draw=readout,dst={{x=100,y=200,w=30,h=20}}}}}
)";
    Timeline t(bms::parse("#BPM 120\n#00019:01\n", 0, true));
    Stage stage;
    auto &s = stage.state;
    s.screen = Screen::Game;
    s.loss = true;
    s.options.view.lifted = true;
    Flow flow;
    flow.edge(s, settings::Start, true, true, 0);
    flow.edge(s, settings::Scratch, true, true, 1);
    flow.edge(s, settings::Scratch, false, true, 2);
    flow.advance(s, 3);
    ASSERT_EQ(s.options.view.cover, 201);

    int frame = 0;
    std::stop_source stop;
    stage.draw(stop.get_token(), 0, root, dir, t, bms::layout(bms::Mode::Normal, 0),
               [&](auto pixels, const Selection &skin) {
                   if (frame >= 2) {
                       EXPECT_EQ(pixels[460 * 960 + 440] & 0xffffff, 0);
                       EXPECT_EQ(pixels[12 * 960 + 440] & 0xffffff, 0);
                   }
                   // Sample the empty graph column inside the former native panel.
                   EXPECT_EQ(pixels[65 * 960 + 280] & 0xffffff, 0) << frame;
                   EXPECT_EQ(skin.visible("enabled"), frame == 2 || frame == 3) << frame;
                   EXPECT_EQ(skin.visible("values"), frame == 2 || frame == 3) << frame;
                   switch (++frame) {
                   case 1:
                       s.skin.us = 2000000;
                       break;
                   case 2:
                       flow.edge(s, settings::Start, false, true, 2000001);
                       flow.advance(s, 3500000);
                       EXPECT_TRUE(s.ready);
                       s.skin.ready = flow.ready;
                       flow.edge(s, settings::Start, true, true, 3600000);
                       flow.edge(s, settings::Scratch, true, true, 3600001);
                       flow.edge(s, settings::Scratch, false, true, 3600002);
                       flow.advance(s, 3600003);
                       s.skin.us = 3600000;
                       break;
                   case 3:
                       s.skin.play = 4700000;
                       s.skin.us = 5000000;
                       s.now = -200000;
                       break;
                   case 4:
                       flow.edge(s, settings::Start, false, true, 5000001);
                       flow.advance(s, 5000001);
                       s.skin.us = 5000001;
                       break;
                   default:
                       stop.request_stop();
                   }
               },
               {960, 540});
    EXPECT_EQ(frame, 5);
    EXPECT_FALSE(stage.failed);
    std::filesystem::remove_all(root);
}

void checkCapture(bool gpu) {
    char name[] = "/tmp/septone-XXXXXX";
    ASSERT_TRUE(mkdtemp(name));
    const std::filesystem::path root = name, dir = root / "WMII_FHD/play";
    std::filesystem::create_directories(dir);
    std::ofstream(dir / "play7ac.luaskin") << R"(
 local lanes={}
 for i=1,8 do lanes[i]={x=i*80,y=200,w=80,h=800} end
 return {type=0,w=1920,h=1080,note={id="notes",dst=lanes},
 destination={{id="notes"}}}
 )";
    Timeline t(bms::parse("#BPM 120\n#000D1:01\n#00019:01\n", 0, true));
    const auto mapping = bms::layout(bms::Mode::Normal, 0);
    {
        Stage stage;
        stage.state.screen = Screen::Game;
        stage.state.now = 0;
        std::stop_source stop;
        int count = 0;
        stage.draw(
            stop.get_token(), 0, root, dir, t, mapping,
            [&](auto pixels, const Selection &) {
                EXPECT_TRUE(stage.laneActive);
                EXPECT_EQ(stage.ready.load(), count != 0);
                EXPECT_EQ(pixels[435 * 960 + 60] & 0xffffff, count == 1 ? 0 : 0xff3030);
                stage.state.now = count == 0 ? 500000 : 0;
                if (++count == 3) {
                    stop.request_stop();
                }
            },
            {960, 540}, 144000, gpu);
        EXPECT_EQ(count, 3);
        EXPECT_TRUE(stage.ready);
        EXPECT_FALSE(stage.failed);
    }

    Stage failed;
    failed.state.screen = Screen::Game;
    testing::internal::CaptureStderr();
    failed.draw(
        {}, 0, root, dir, t, mapping,
        [](auto, const Selection &) { throw std::runtime_error("capture interrupted"); },
        {960, 540}, 144000, gpu);
    EXPECT_NE(testing::internal::GetCapturedStderr().find("Stage: capture interrupted"),
              std::string::npos);
    EXPECT_TRUE(failed.failed);
    EXPECT_FALSE(failed.ready);
    std::filesystem::remove_all(root);
}

TEST(StageRender, SoftwareCaptureOrderRewindAndFailure) {
    checkCapture(false);
}

TEST(StageRender, GpuCaptureOrderRewindAndFailure) {
    if (!std::getenv("SEPTONE_GPU_CAPTURE")) {
        GTEST_SKIP() << "Set SEPTONE_GPU_CAPTURE for offscreen EGL";
    }
    checkCapture(true);
}

TEST(StageRender, GameProjectionUsesPriorLaneAndDistinctClocks) {
    Timeline t(bms::parse("#BPM 120\n#00019:01\n", 0, true));
    t.finishUs = 1500000;
    Snapshot s{Screen::Game};
    s.songOrigin = 300000;
    s.now = 500000;
    s.skin.play = 0;
    s.skin.bombs[0] = 42;
    s.skin.presses[0] = 1;
    s.skin.holds[1] = 501;
    s.skin.releases[2] = 1001;
    s.manualSpeed = 2.125f;
    const bms::Mapping mapping{1, 0, 2, 3, 4, 5, 6, 7};
    s.options.view.offset = -12;
    const auto sampled = projectFrame(s, t, s.screen, mapping, {}, false, 501250);
    EXPECT_EQ(sampled.display, 489250);
    EXPECT_EQ(sampled.frame.progress, .5);
    EXPECT_EQ(s.now, 500000);
    s.options.view.offset = 0;
    const auto first = projectFrame(s, t, s.screen, mapping, {}, false);
    EXPECT_EQ(first.frame.bpm, 0);
    EXPECT_EQ(first.frame.laneDuration, 0);
    const auto next = projectFrame(s, t, s.screen, mapping, {150, 321}, false);
    const auto &f = next.frame;
    EXPECT_EQ(f.bpm, 150);
    EXPECT_EQ(f.laneDuration, 321);
    EXPECT_EQ(f.progress, .5);
    EXPECT_EQ(f.remaining, 2);
    EXPECT_EQ(f.speed, 212);
    EXPECT_EQ(f.layout[1], 1);
    EXPECT_EQ(f.bombs[1], 42);
    EXPECT_EQ(f.bombs[0], 0);
    EXPECT_EQ(f.presses[0], 300001);
    EXPECT_EQ(f.holds[1], 300501);
    EXPECT_EQ(f.releases[2], 301001);
    EXPECT_EQ(f.releases[0], 0);
    s.skin.playback = true;
    EXPECT_EQ(projectFrame(s, t, s.screen, mapping, {}, false).frame.holds[1], 501);
}

TEST(StageRender, ResultProjectionUsesDisplayedGraphAndCourseTotals) {
    Timeline t(bms::parse("#BPM 120\n#00019:01\n", 0, true));
    Snapshot s{Screen::Result};
    s.graph = 2;
    s.displayedGraph = 1;
    s.courseNotes = 37;
    s.courseGauge = 4;
    s.scores.ex = 51;
    s.last.emplace().combo = 6;
    s.gaugeTick.emplace().levels[1] = 27.5f;
    const auto result = projectFrame(s, t, s.screen, bms::layout(bms::Mode::Normal, 0), {}, true);
    EXPECT_EQ(result.graph, 1);
    EXPECT_EQ(s.graph, 2);
    EXPECT_EQ(result.frame.gauge, 27.5f);
    EXPECT_EQ(result.frame.gaugeType, 4);
    EXPECT_EQ(result.frame.notes, 37);
    EXPECT_EQ(result.frame.ex, 51);
    EXPECT_EQ(result.frame.combo, 6);
    EXPECT_TRUE(result.frame.unsaved);
}

TEST(StageRender, LaneReadingsFollowMarkersAndRewindRebuildsHolds) {
    struct Surface final : NoteSurface {
        int heads{};

        void box(double, double, double, double, unsigned, double) override {
        }

        void label(int, int, int, const std::string &) override {
        }

        void finishGuides() override {
        }

        bool drawTile(const Element &) override {
            ++heads;
            return true;
        }

        void drawMarker(const skin::Sheet &, const Element &) override {
        }
    } surface;

    Timeline t(bms::parse("#BPM 120\n#00019:01\n", 0, true));
    t.scroll = {{0, 120, 0, 120}, {500000, 240, .25, 240}};
    t.notes = {{0, 0, 600000}, {0, 700000, 900000}};
    NoteRenderer notes{t, bms::layout(bms::Mode::Normal, 0)};
    for (int i = 1; i <= 8; ++i) {
        notes.items["lane" + std::to_string(i)].h = 800;
    }
    notes.items["lnstart1"].path = "head";
    Snapshot s{Screen::Game};
    s.manualSpeed = 1;
    s.options.view.sudden = false;
    auto sample = [&](int64_t us, int bpm, int duration, int heads) {
        s.now = us;
        auto projection = projectFrame(s, t, s.screen, notes.mapping, notes.readings, false);
        EXPECT_EQ(projection.frame.bpm, bpm);
        EXPECT_EQ(projection.frame.laneDuration, duration);
        surface.heads = 0;
        notes.draw(surface, s, projection);
        EXPECT_EQ(surface.heads, heads);
    };
    sample(499999, 0, 0, 2);
    sample(500000, 120, 2000, 2);
    sample(800000, 240, 1000, 1);
    sample(0, 240, 1000, 2);
    sample(400000, 120, 2000, 2);
    sample(800000, 120, 2000, 1);
    sample(400000, 240, 1000, 2);
}
} // namespace
} // namespace play
