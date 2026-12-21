#include "audio.hpp"
#include "stage.hpp"
#include "video.hpp"
#include <algorithm>
#include <cairo.h>
#include <fontconfig/fontconfig.h>
#include <fstream>
#include <gtest/gtest.h>
#include <unistd.h>
using namespace play;
namespace fs = std::filesystem;
using namespace std::chrono_literals;
namespace {
Image waitFor(Video &video, Cue cue, const Timeline &t, const fs::path &dir,
              bool layer, int64_t delta = 0, Image previous = {}) {
  for (int i = 0; i < 300; i++) {
    auto im = video.sample(cue, cue.time + delta, t, dir, layer);
    if (im && im != previous && im->timeUs >= delta - 60000)
      return im;
    std::this_thread::sleep_for(5ms);
  }
  return {};
}
TEST(Stage, DecodeAndReset) {
  char name[] = "/tmp/septone-XXXXXX";
  ASSERT_TRUE(mkdtemp(name));
  fs::path dir = name;
  // Two pixels, black and red, uncompressed 24-bit BMP.
  unsigned char bmp[62] = {'B', 'M', 62};
  bmp[10] = 54;
  bmp[14] = 40;
  bmp[18] = 2;
  bmp[22] = 1;
  bmp[26] = 1;
  bmp[28] = 24;
  bmp[59] = 255;
  std::ofstream(dir / "test.bmp", std::ios::binary)
      .write(reinterpret_cast<char *>(bmp), sizeof bmp);
  std::ofstream(dir / "bad.bmp") << "broken";
  Timeline t(bms::parse(
      "#BPM 120\n#BMP01 test.bmp\n#BMP02 bad.bmp\n#00019:01\n", 0, true));
  Video video;
  fs::create_directory_symlink(dir, dir / "alias");
  auto im =
      waitFor(video, {0, 1}, t,
              (dir / "alias").lexically_relative(fs::current_path()), true);
  ASSERT_TRUE(im);
  EXPECT_EQ(im->data[0], 0u);
  EXPECT_EQ(im->data[1], 0xffff0000);
  EXPECT_FALSE(video.sample(Cue{200, 2}, 200, t, dir, true));
  std::this_thread::sleep_for(50ms);
  EXPECT_FALSE(video.sample(Cue{200, 2}, 200, t, dir, true));
  auto next = waitFor(video, {500, 1}, t, dir, false);
  ASSERT_TRUE(next);
  EXPECT_EQ(next->data[0], 0xff000000);
  EXPECT_FALSE(video.sample({}, 0, t, dir, false));
  fs::remove_all(dir);
}
TEST(Stage, LocalPlayback) {
  auto path = std::getenv("SEPTONE_PLAY_CHART"),
       root = std::getenv("SEPTONE_PLAY_ROOT");
  if (!path || !root)
    GTEST_SKIP();
  auto dir = fs::path(path).parent_path();
  auto chart = bms::load(path, 0, true);
  Timeline t(chart);
  auto song = audio::prepare(chart, dir);
  auto mapping = bms::layout(bms::Mode::Random, 42);
  audio::Engine engine(song);
  std::array<float, 960> samples;
  size_t audible = 0;
  for (int64_t us = 0; us < t.finish; us += 10000) {
    engine.mix(samples, us);
    audible += std::ranges::any_of(samples, [](float f) { return f != 0; });
  }
  std::fprintf(stderr, "blocks=%zu warnings=%zu\n", audible,
               song.warnings.size());
  scoring::Live live(t.notes, {300});
  live.advance(t.finish);
  EXPECT_EQ(live.result().trace.size(), t.notes.size());
  for (int i = 0; i < 3; i++) {
    if (t.tracks[i].empty())
      continue;
    Video video;
    auto cue = t.tracks[i].front();
    auto im = waitFor(video, cue, t, dir, i == 1);
    std::fprintf(stderr, "track %d cues %zu decoded %d\n", i,
                 t.tracks[i].size(), bool(im));
    if (std::getenv("SEPTONE_MISSING"))
      EXPECT_FALSE(im);
    else
      EXPECT_TRUE(im);
    if (i == 0 && std::getenv("SEPTONE_MOVIE")) {
      ASSERT_TRUE(im);
      auto next = waitFor(video, cue, t, dir, false, 5000000, im);
      ASSERT_TRUE(next);
      EXPECT_NE(im->data, next->data);
    }
  }
  history::Lines records{};
  if (auto digest = std::getenv("SEPTONE_PLAY_DIGEST")) {
    auto id = history::identity(bms::source(path).bytes, digest);
    auto attempt = history::finish(id, 0, 2, mapping, false, live.result());
    char name[] = "/tmp/septone-XXXXXX";
    ASSERT_TRUE(mkdtemp(name));
    auto db = fs::path(name) / "history";
    EXPECT_FALSE(history::save(db, attempt).previous);
    EXPECT_FALSE(history::save(db, attempt).previous);
    auto summary = history::read(db, id);
    ASSERT_TRUE(summary.previous);
    EXPECT_EQ(*summary.previous, attempt);
    EXPECT_EQ(summary.previous->bp, t.notes.size());
    records = summary.lines();
    fs::remove_all(name);
  }
  for (auto screen : {Screen::Decide, Screen::Game, Screen::Result}) {
    Stage stage;
    stage.state.screen = screen;
    stage.state.records = records;
    stage.state.bp = t.notes.size();
    stage.state.now =
        t.tracks[0].empty() ? 0 : t.tracks[0].front().time + 100000;
    stage.state.miss = stage.state.now;
    std::stop_source stop;
    int count = 0;
    stage.draw(stop.get_token(), 0, root, dir, t, mapping, song.warnings.size(),
               [&](auto pixels) {
                 EXPECT_TRUE(std::ranges::any_of(
                     pixels, [](auto v) { return (v & 0xffffff) != 0; }));
                 if (++count == 12)
                   stop.request_stop();
               });
    EXPECT_FALSE(stage.failed);
    EXPECT_EQ(count, 12);
  }
  // Release process-wide font caches after the last offscreen surface.
  cairo_debug_reset_static_data();
  FcFini();
}
} // namespace
TEST(Stage, Retry) {
  Timeline timeline(bms::parse("#BPM 120\n#00019:01\n", 0, true));
  auto layout = bms::layout(bms::Mode::Random, 123);
  audio::Song song;
  std::array<float, 4> sound{.5, .5, .25, .25};
  song.keys[6][0].push_back(sound);
  std::array<float, 2> output{};
  for (int i = 0; i < 2; i++) {
    Attempt a(timeline, song, layout);
    a.engine.mix(output, 0);
    EXPECT_EQ(output[0], 0);
    EXPECT_EQ(a.view.held, 0u);
    EXPECT_FALSE(a.view.last);
    EXPECT_FALSE(a.view.miss);
    EXPECT_EQ(a.view.now, -1);
    a.input(layout[6], true, 0);
    a.engine.mix(output, 21);
    EXPECT_EQ(output[0], .5);
    a.tick(50000);
    ASSERT_TRUE(a.view.last);
    EXPECT_EQ(a.view.last->ex, 2);
    EXPECT_EQ(a.view.last->levels[2], 100);
    EXPECT_NE(a.view.held, 0u);
    a.tick(timeline.finish + 30000);
    EXPECT_EQ(a.view.screen, Screen::Result);
    EXPECT_EQ(a.view.lamp, scoring::Lamp::Max);
  }
  Attempt a(timeline, song, layout);
  a.engine.mix(output, 0);
  a.tick(299000);
  EXPECT_FALSE(a.view.last);
  a.tick(301000);
  EXPECT_EQ(a.view.miss, 280001);
  a.input(layout[6], true, 280000);
  EXPECT_TRUE(a.view.loss);
}
TEST(Stage, Commands) {
  std::mt19937 rng(21);
  Snapshot view;
  auto m = bms::layout(bms::Mode::Normal, 0);
  EXPECT_FALSE(control(view, m, rng, SDL_SCANCODE_RIGHT));
  EXPECT_FALSE(control(view, m, rng, SDL_SCANCODE_RIGHT));
  EXPECT_TRUE(control(view, m, rng, SDL_SCANCODE_RETURN));
  auto original = m;
  view.screen = Screen::Result;
  view.miss = 45;
  view.held = 127;
  EXPECT_TRUE(control(view, m, rng, SDL_SCANCODE_R));
  EXPECT_EQ(m, original);
  EXPECT_EQ(view.held, 0);
  EXPECT_FALSE(view.miss);
  EXPECT_EQ(view.screen, Screen::Game);
  EXPECT_FALSE(control(view, m, rng, SDL_SCANCODE_V));
  EXPECT_FALSE(view.hidden);
  EXPECT_FALSE(control(view, m, rng, SDL_SCANCODE_B));
  EXPECT_TRUE(view.hidden);
  EXPECT_TRUE(control(view, m, rng, SDL_SCANCODE_N));
  EXPECT_NE(m, original);
  EXPECT_FALSE(view.hidden);
}
TEST(Stage, AudioOverflowKeepsScoreEdges) {
  Timeline t(bms::parse("#BPM 120\n#00059:0101\n", 0, true));
  audio::Song song;
  std::array<float, 2> clip{.5, .5}, output{};
  song.keys[6][0].push_back(clip);
  Attempt a(t, song, bms::layout(bms::Mode::Normal, 0));
  a.engine.mix(output, 0);
  a.input(6, true, 0);
  a.input(6, false, 50000, true);
  a.tick(100000);
  ASSERT_TRUE(a.view.last);
  EXPECT_EQ(a.view.last->grade, scoring::Grade::Bad);
  EXPECT_EQ(a.view.held, 0);
  EXPECT_EQ(a.view.miss, 50000);
  for (int i = 0; i < 300; i++) {
    a.input(6, true, 100000 + 2 * i);
    a.input(6, false, 100001 + 2 * i);
  }
  a.tick(t.finish + 30000);
  EXPECT_TRUE(a.view.loss);
  EXPECT_EQ(a.view.held, 0);
  EXPECT_EQ(a.view.screen, Screen::Result);
}
TEST(Stage, Composition) {
  char name[] = "/tmp/septone-XXXXXX";
  ASSERT_TRUE(mkdtemp(name));
  fs::path root = name, dir = root / "WMII_FHD/play";
  fs::create_directories(dir);
  std::ofstream(dir / "play7ac.luaskin") << R"(
 local lanes={}
 for i=1,8 do lanes[i]={x=i*80,y=200,w=80,h=800} end
 return {type=0,w=1920,h=1080,source={{id=1,path="base.png"}},
 image={{id="background",src=1}},note={dst=lanes},
 destination={{id="background",dst={{x=0,y=0,w=1920,h=1080}}},
 {id="bga",dst={{x=1200,y=200,w=400,h=400}}}}}
 )";
  auto png = [&](const char *file, double r, double g, double b) {
    auto surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 8, 8);
    auto c = cairo_create(surface);
    cairo_set_source_rgb(c, r, g, b);
    cairo_paint(c);
    EXPECT_EQ(cairo_surface_write_to_png(surface, (dir / file).c_str()),
              CAIRO_STATUS_SUCCESS);
    cairo_destroy(c);
    cairo_surface_destroy(surface);
  };
  png("base.png", 0, 0, 0);
  png("main.png", 1, 0, 0);
  png("poor.png", 0, 1, 0);
  Timeline t(bms::parse(
      "#BPM 120\n#BMP01 main.png\n#BMP00 poor.png\n#00004:01\n#00019:01\n", 0,
      true));
  Stage stage;
  stage.state.screen = Screen::Game;
  stage.state.now = 0;
  std::stop_source stop;
  int frames = 0;
  bool main = false, poor = false;
  stage.draw(stop.get_token(), 0, root, dir, t,
             bms::layout(bms::Mode::Normal, 0), 0, [&](auto pixels) {
               auto color = pixels[340 * 960 + 700] & 0xffffff;
               EXPECT_EQ(pixels[435 * 960 + 300] & 0xffffff, 0xffffff);
               if (color == 0xff0000) {
                 main = true;
                 stage.state.miss = 0;
               }
               if (color == 0x00ff00)
                 poor = true;
               if (++frames >= 100 || poor)
                 stop.request_stop();
             });
  EXPECT_FALSE(stage.failed);
  EXPECT_TRUE(main);
  EXPECT_TRUE(poor);
  fs::remove_all(root);
  cairo_debug_reset_static_data();
  FcFini();
}
