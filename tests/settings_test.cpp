#include "preview_renderer.hpp"
#include "settings.hpp"
#include "stage.hpp"
#include <SDL3/SDL_events.h>
#include <fstream>
#include <gtest/gtest.h>
namespace {
using namespace settings;
namespace fs = std::filesystem;
struct Profile : testing::Test {
  fs::path root, file;
  void SetUp() override {
    char dir[] = "/tmp/septone-XXXXXX";
    ASSERT_TRUE(mkdtemp(dir));
    root = dir;
    file = root / "new/settings.conf";
  }
  void TearDown() override {
    fs::permissions(root / "new", fs::perms::owner_all, fs::perm_options::add,
                    ec);
    fs::remove_all(root);
  }
  std::error_code ec;
};
TEST_F(Profile, ApplyAndRestart) {
  Editor e(file);
  EXPECT_FALSE(fs::exists(file));
  EXPECT_TRUE(e.active.error().empty());
  e.press(SDL_SCANCODE_F2);
  e.press(SDL_SCANCODE_RETURN);
  e.press(SDL_SCANCODE_DOWN);
  e.press(SDL_SCANCODE_F10);
  EXPECT_TRUE(e.open());
  EXPECT_NE(e.active.keys[Up], SDL_SCANCODE_DOWN);
  e.press(SDL_SCANCODE_DOWN);
  e.press(SDL_SCANCODE_RETURN);
  e.press(SDL_SCANCODE_UP);
  e.press(SDL_SCANCODE_F10);
  EXPECT_FALSE(e.open());
  Editor again(file);
  EXPECT_EQ(again.active.keys[Up], SDL_SCANCODE_DOWN);
  again.press(SDL_SCANCODE_F2);
  again.press(SDL_SCANCODE_F5);
  again.press(SDL_SCANCODE_ESCAPE);
  EXPECT_EQ(again.active.keys[Up], SDL_SCANCODE_DOWN);
}
TEST_F(Profile, BadProfile) {
  fs::create_directories(file.parent_path());
  for (auto bad : {"", "2", "1 4", "1 garbage"}) {
    std::ofstream(file) << bad;
    Editor e(file);
    EXPECT_FALSE(e.warning.empty());
    e.press(SDL_SCANCODE_F2);
    e.press(SDL_SCANCODE_F10);
    EXPECT_TRUE(e.open());
    EXPECT_EQ(fs::file_size(file), std::string_view(bad).size());
  }
}
TEST_F(Profile, Validation) {
  save(file, {});
  std::string good;
  std::getline(std::ifstream(file), good);
  auto prefix = good.substr(0, good.rfind(" 0 1 100"));
  for (auto suffix : {" 3 1 100", " 0 2 100", " 0 1 55", " 0 1 110",
                      " 0 1 100 0", " 0 1 +10"}) {
    std::ofstream(file) << prefix << suffix;
    EXPECT_FALSE(Editor(file).warning.empty());
  }
  for (auto key : {SDL_SCANCODE_DOWN, SDL_SCANCODE_F5, SDL_SCANCODE_KP_1,
                   SDL_SCANCODE_KP_ENTER, SDL_SCANCODE_LSHIFT}) {
    std::ofstream(file) << "1 " << int(key) << good.substr(good.find(' ', 2));
    EXPECT_FALSE(Editor(file).warning.empty());
  }
  std::ofstream(file) << good << std::string(512, ' ');
  EXPECT_FALSE(Editor(file).warning.empty());
  EXPECT_FALSE(Editor({}).warning.empty());
}
TEST_F(Profile, AtomicAndReadOnly) {
  Options custom;
  custom.volume = 40;
  save(file, custom);
  auto copy = root / "previous";
  fs::create_hard_link(file, copy);
  save(file, {});
  EXPECT_EQ(Editor(copy).active.volume, 40);
  EXPECT_EQ(Editor(file).active.volume, 100);
  if (geteuid() != 0) {
    fs::permissions(file, fs::perms::owner_read);
    EXPECT_THROW(save(file, custom), std::runtime_error);
    fs::permissions(file, fs::perms::none);
    EXPECT_FALSE(Editor(file).warning.empty());
    fs::permissions(file, fs::perms::owner_all);
    fs::permissions(file.parent_path(),
                    fs::perms::owner_read | fs::perms::owner_exec);
    Editor e(file);
    for (auto k : {SDL_SCANCODE_F2, SDL_SCANCODE_UP, SDL_SCANCODE_RETURN,
                   SDL_SCANCODE_F10})
      e.press(k);
    EXPECT_TRUE(e.open());
    EXPECT_EQ(e.active.volume, 100);
    EXPECT_EQ(Editor(file).active.volume, 100);
    fs::permissions(file.parent_path(), fs::perms::owner_all);
  }
  fs::remove(file);
  fs::create_symlink(copy, file);
  EXPECT_THROW(save(file, {}), std::runtime_error);
  EXPECT_TRUE(fs::is_symlink(file));
}
TEST_F(Profile, Capture) {
  Editor e(file);
  for (auto k : {SDL_SCANCODE_F2, SDL_SCANCODE_RETURN, SDL_SCANCODE_F5,
                 SDL_SCANCODE_F10})
    e.press(k);
  EXPECT_TRUE(e.capturing());
  e.blur();
  EXPECT_FALSE(e.capturing());
  for (auto k : {SDL_SCANCODE_RETURN, SDL_SCANCODE_F2, SDL_SCANCODE_RETURN,
                 SDL_SCANCODE_ESCAPE, SDL_SCANCODE_F10})
    e.press(k);
  EXPECT_EQ(e.active.keys[Up], SDL_SCANCODE_ESCAPE);
  EXPECT_TRUE(e.footer().contains("Esc/Down"));
  for (auto k : {SDL_SCANCODE_F2, SDL_SCANCODE_F5, SDL_SCANCODE_F10})
    e.press(k);
  EXPECT_EQ(Editor(file).active.keys[Up], SDL_SCANCODE_UP);
}
TEST_F(Profile, RestoredPlay) {
  Editor e(file);
  e.press(SDL_SCANCODE_F2);
  for (auto i :
       {Up, Down, Open, Parent, History, Key1, Key2, Key3, Key4, Key5, Key6,
        Key7, Scratch, Layout, Leave, Bga, Retry, Reroll, Save}) {
    e.press(SDL_SCANCODE_RETURN);
    e.press(static_cast<SDL_Scancode>(SDL_SCANCODE_A + int(i)));
    e.press(SDL_SCANCODE_DOWN);
  }
  for (int i = 0; i < 2; ++i) {
    e.press(SDL_SCANCODE_RETURN);
    e.press(SDL_SCANCODE_DOWN);
  }
  e.press(SDL_SCANCODE_F10);
  ASSERT_FALSE(e.open());
  auto options = Editor(file).active;
  EXPECT_FALSE(options.visible);
  EXPECT_EQ(options.volume, 90);
  EXPECT_EQ(options.lanes(), "H I J K L M N + O scratch");
  play::Snapshot view{play::Screen::Decide, 0, options};
  std::mt19937 rng(1);
  auto layout = bms::layout(bms::Mode::Normal, 0);
  EXPECT_FALSE(control(view, layout, rng, SDL_SCANCODE_RETURN));
  EXPECT_TRUE(control(view, layout, rng, SDL_SCANCODE_C));
  play::Timeline timeline(bms::parse("#BPM 120\n#00019:01\n", 0, true));
  audio::Song song;
  auto &pcm = song.pcm["sample"];
  pcm = {.5, .5};
  song.keys[layout[0]][0].push_back(pcm);
  song.bgm.emplace_back(0, pcm);
  play::applyVolume(song, 50);
  for (int i = 0; i < 2; ++i) {
    play::Attempt a(timeline, song, layout);
    a.view = view;
    std::array<float, 2> output{};
    a.engine.mix(output, 0);
    EXPECT_EQ(output[0], .25f);
    a.key(SDL_SCANCODE_H, true, 0, true);
    EXPECT_EQ(a.view.held, 0u);
    for (int j = 0; j < 8; ++j)
      a.key(static_cast<SDL_Scancode>(SDL_SCANCODE_H + j), true, 0);
    EXPECT_EQ(a.view.held, 255u);
    a.engine.mix(output, 21);
    EXPECT_EQ(output[0], .25f);
    a.key(SDL_SCANCODE_H, false, 30);
    EXPECT_EQ(a.view.held, 254u);
    a.blur(40);
    EXPECT_EQ(a.view.held, 0u);
    EXPECT_TRUE(control(view, layout, rng, SDL_SCANCODE_Q));
    EXPECT_TRUE(view.hidden);
  }
  play::applyVolume(song, 0);
  EXPECT_EQ(pcm.front(), 0);
}
} // namespace

TEST(Settings, BothEnterKeysHoldOneLane) {
  play::Timeline timeline(bms::parse("#BPM 120\n#00019:01\n", 0, true));
  audio::Song song;
  play::Attempt a(timeline, song, bms::layout(bms::Mode::Normal, 0));
  a.view.options.keys[settings::Scratch] = SDL_SCANCODE_RETURN;
  std::array<float, 2> output{};
  a.engine.mix(output, 0);
  a.key(SDL_SCANCODE_RETURN, true, 0);
  a.key(SDL_SCANCODE_KP_ENTER, true, 10);
  a.key(SDL_SCANCODE_RETURN, false, 20);
  EXPECT_EQ(a.view.held, 128u);
  a.key(SDL_SCANCODE_KP_ENTER, false, 30);
  EXPECT_EQ(a.view.held, 0u);
}

TEST_F(Profile, SessionEvents) {
  Options options;
  options.keys[Open] = SDL_SCANCODE_J;
  options.keys[Scratch] = SDL_SCANCODE_RETURN;
  options.keys[Leave] = SDL_SCANCODE_Q;
  options.keys[Save] = SDL_SCANCODE_W;
  save(file, options);
  play::Timeline timeline(bms::parse("#BPM 120\n#00019:01\n", 0, true));
  audio::Song song;
  auto layout = bms::layout(bms::Mode::Normal, 0);
  play::Attempt a(timeline, song, layout);
  a.view = {play::Screen::Decide, 0, Editor(file).active};
  std::mt19937 rng(1);
  SDL_Event event{};
  event.type = SDL_EVENT_KEY_DOWN;
  event.key.windowID = 7;
  event.key.down = true;
  auto key = [&](SDL_Scancode code) {
    event.key.scancode = code;
    return play::dispatch(a, layout, rng, event, 7, 0);
  };
  using play::Command;
  EXPECT_EQ(key(SDL_SCANCODE_RETURN), Command::None);
  EXPECT_EQ(key(SDL_SCANCODE_J), Command::Start);
  std::array<float, 2> out{};
  a.engine.mix(out, 0);
  EXPECT_EQ(key(SDL_SCANCODE_KP_ENTER), Command::None);
  EXPECT_EQ(a.view.held, 128u);
  SDL_Event lost{};
  lost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
  lost.window.windowID = 7;
  play::dispatch(a, layout, rng, lost, 7, 1);
  EXPECT_EQ(a.view.held, 0u);
  EXPECT_EQ(key(SDL_SCANCODE_W), Command::None);
  a.view.screen = play::Screen::Result;
  EXPECT_EQ(key(SDL_SCANCODE_S), Command::None);
  EXPECT_EQ(key(SDL_SCANCODE_W), Command::Save);
  EXPECT_EQ(key(SDL_SCANCODE_ESCAPE), Command::None);
  EXPECT_EQ(key(SDL_SCANCODE_Q), Command::Leave);
}

TEST_F(Profile, CategoriesAndMedia) {
  Editor e(file);
  for (auto k : {SDL_SCANCODE_F2, SDL_SCANCODE_RIGHT, SDL_SCANCODE_RETURN,
                 SDL_SCANCODE_LEFT, SDL_SCANCODE_LEFT, SDL_SCANCODE_LEFT,
                 SDL_SCANCODE_RETURN, SDL_SCANCODE_DOWN, SDL_SCANCODE_RETURN,
                 SDL_SCANCODE_F10})
    e.press(k);
  ASSERT_FALSE(e.open());
  auto saved = Editor(file).active;
  EXPECT_EQ(saved.keys[Key1], SDL_SCANCODE_LEFT);
  EXPECT_FALSE(saved.visible);
  EXPECT_EQ(saved.volume, 90);
}

TEST_F(Profile, DropLegacyLayout) {
  fs::create_directories(file.parent_path());
  std::string keys = "1 82 81 40 42 11 79 41 29 22 27 7 6 9 25 4 5 21 17 22";
  std::ofstream(file) << keys << " 2 1 100";
  Editor e(file);
  ASSERT_TRUE(e.warning.empty());
  EXPECT_EQ(e.active.keys, Options{}.keys);
  e.press(SDL_SCANCODE_F2);
  e.press(SDL_SCANCODE_F10);
  std::string current;
  std::getline(std::ifstream(file), current);
  EXPECT_EQ(current, keys + " 0 1 100");
}

TEST_F(Profile, VolumeWrap) {
  Editor e(file);
  for (int step = 1; step <= 11; ++step) {
    for (auto k : {SDL_SCANCODE_F2, SDL_SCANCODE_LEFT, SDL_SCANCODE_RETURN,
                   SDL_SCANCODE_F10})
      e.press(k);
    EXPECT_EQ(e.active.volume, step == 11 ? 100 : 100 - 10 * step);
  }
}

TEST_F(Profile, CanonicalEnter) {
  Editor e(file);
  for (auto k : {SDL_SCANCODE_F2, SDL_SCANCODE_RIGHT, SDL_SCANCODE_RETURN,
                 SDL_SCANCODE_KP_ENTER, SDL_SCANCODE_F10})
    e.press(k);
  EXPECT_EQ(Editor(file).active.keys[Key1], SDL_SCANCODE_RETURN);
}

TEST_F(Profile, PreviousCategory) {
  Editor e(file);
  e.press(SDL_SCANCODE_F2);
  e.press(SDL_SCANCODE_UP);
  EXPECT_EQ(e.selected(), ShowBga);
  e.press(SDL_SCANCODE_UP);
  EXPECT_EQ(e.selected(), Volume);
  e.press(SDL_SCANCODE_RIGHT);
  EXPECT_EQ(e.selected(), Up);
  e.press(SDL_SCANCODE_RIGHT);
  e.press(SDL_SCANCODE_UP);
  EXPECT_EQ(e.selected(), History);
}

TEST_F(Profile, PrismFocusFollowsDraft) {
  Editor e(file);
  e.press(SDL_SCANCODE_F2);
  e.press(SDL_SCANCODE_RIGHT);
  for (int lane = 0; lane < 8; ++lane) {
    auto frame = settings::render(e);
    ASSERT_TRUE(frame);
    auto lavender = [&](int x, int y) {
      Uint8 r, g, b, a;
      if (!SDL_ReadSurfacePixel(frame.get(), x, y, &r, &g, &b, &a))
        return false;
      return r == 169 && g == 152 && b == 255;
    };
    for (int i = 0; i < 8; ++i) {
      EXPECT_EQ(lavender(390, 155 + 40 * i), i == lane);
      EXPECT_EQ(i == 7 ? lavender(641, 210)
                       : lavender(721 + i * 43 / 2, i % 2 ? 179 : 230),
                i == lane);
    }
    e.press(SDL_SCANCODE_DOWN);
  }
  EXPECT_EQ(e.selected(), Layout);
  e.press(SDL_SCANCODE_UP);
  EXPECT_EQ(e.selected(), Scratch);
}

TEST_F(Profile, PrismGeometryAtDoubleScale) {
  Editor e(file);
  e.press(SDL_SCANCODE_F2);
  auto frame = settings::render(e, 2);
  ASSERT_TRUE(frame);
  EXPECT_EQ(frame->w, 1920);
  EXPECT_EQ(frame->h, 1080);
  auto color = [&](int x, int y) {
    Uint8 r = 0, g = 0, b = 0, a = 0;
    EXPECT_TRUE(
        SDL_ReadSurfacePixel(frame.get(), 2 * x, 2 * y, &r, &g, &b, &a));
    return (r << 16) | (g << 8) | b;
  };
  EXPECT_EQ(color(210, 200), 0x313144);
  EXPECT_EQ(color(544, 200), 0x313144);
  EXPECT_EQ(color(400, 66), 0x313144);
  EXPECT_EQ(color(400, 480), 0x313144);
  EXPECT_EQ(color(430, 470), 0x10101d);
}

TEST_F(Profile, PrismAt1440p) {
  Editor e(file);
  e.press(SDL_SCANCODE_F2);
  e.press(SDL_SCANCODE_RIGHT);
  auto frame = settings::render(e, 2560.0 / 960);
  ASSERT_TRUE(frame);
  EXPECT_EQ(frame->w, 2560);
  EXPECT_EQ(frame->h, 1440);
}

TEST_F(Profile, ControllerProfile) {
  Editor e(file);
  std::string guid(32, '1'), other(32, '2');
  e.devices.add(1, guid, "Test");
  e.devices.add(2, other, "Other");
  for (auto k : {SDL_SCANCODE_F2, SDL_SCANCODE_F3, SDL_SCANCODE_TAB,
                 SDL_SCANCODE_RIGHT, SDL_SCANCODE_RETURN})
    e.press(k);
  SDL_Event event{};
  event.type = SDL_EVENT_JOYSTICK_BUTTON_DOWN;
  event.jbutton.which = 1;
  event.jbutton.button = 0;
  e.joystick(event, true);
  EXPECT_FALSE(e.capturing());
  e.press(SDL_SCANCODE_DOWN);
  e.press(SDL_SCANCODE_RETURN);
  e.joystick(event, true);
  EXPECT_TRUE(e.capturing());
  event.type = SDL_EVENT_JOYSTICK_BUTTON_UP;
  e.joystick(event, true);
  event.type = SDL_EVENT_JOYSTICK_BUTTON_DOWN;
  e.joystick(event, true);
  EXPECT_FALSE(e.values().error().empty());
  e.press(SDL_SCANCODE_DELETE);
  for (int i = 0; i < 3; i++)
    e.press(SDL_SCANCODE_TAB);
  EXPECT_EQ(e.values().pad.buttons[Key1], 1);
  event.type = SDL_EVENT_JOYSTICK_AXIS_MOTION;
  event.jaxis.value = -123;
  e.joystick(event, true);
  EXPECT_NE(e.monitor().find("-123"), std::string::npos);
  EXPECT_TRUE(settings::render(e, 2560. / 960));
  e.press(SDL_SCANCODE_F10);
  Editor again(file);
  EXPECT_EQ(again.active.pad.buttons[Key1], 1);
  again.devices.add(3, other, "Other");
  again.devices.add(4, guid, "Test");
  EXPECT_EQ(again.current(), 4u);
  again.devices.add(5, guid, "Twin");
  EXPECT_EQ(again.current(), 0u);
  again.devices.remove(4);
  EXPECT_EQ(again.current(), 0u);
  for (auto k : {SDL_SCANCODE_F2, SDL_SCANCODE_F3, SDL_SCANCODE_TAB,
                 SDL_SCANCODE_TAB, SDL_SCANCODE_F10})
    again.press(k);
  EXPECT_EQ(again.current(), 5u);
  again.devices.remove(5);
  again.devices.add(6, guid, "Twin");
  EXPECT_EQ(again.current(), 0u);
}

TEST(Controller, ChordLongNoteDisconnect) {
  play::Timeline timeline(
      bms::parse("#BPM 120\n#00051:0101\n#00119:01\n", 0, true));
  audio::Song song;
  auto layout = bms::layout(bms::Mode::Normal, 0);
  play::Attempt a(timeline, song, layout);
  std::array<float, 960> output{};
  a.engine.mix(output, 0);
  for (int i = Key1; i <= Scratch; i++)
    a.button(i, true, 0);
  a.button(SecondScratch, true, 0);
  a.button(Scratch, false, 1);
  a.key(SDL_SCANCODE_S, true, 2);
  EXPECT_EQ(a.view.held, 255u);
  for (int t = 10000; t <= 500000; t += 10000) {
    a.engine.mix(output, t);
    a.tick(t);
  }
  EXPECT_EQ(a.view.held, 255u);
  a.disconnect(500001);
  EXPECT_EQ(a.view.held, 2u);
  a.key(SDL_SCANCODE_S, false, 500002);
  EXPECT_EQ(a.view.held, 0u);
  a.button(Key1, true, 500003);
  a.blur(500004);
  EXPECT_EQ(a.view.held, 0u);
}

TEST_F(Profile, ControllerRoutesCurrentContextAndReconnects) {
  Editor e(file);
  auto &pad = e.active.pad;
  pad.guid = std::string(32, 'a');
  pad.buttons[Open] = pad.buttons[Key1] = pad.buttons[Save] = 1;
  pad.buttons[Scratch] = pad.buttons[SecondScratch] = 2;
  EXPECT_FALSE(e.active.error().empty());
  pad.buttons[SecondScratch] = 3;
  EXPECT_TRUE(e.active.error().empty());
  EXPECT_EQ(pad.action(1, SelectionContext), Open);
  play::Timeline timeline(
      bms::parse("#BPM 120\n#00051:0101\n#00119:01\n", 0, true));
  audio::Song song;
  auto layout = bms::layout(bms::Mode::Normal, 0);
  play::Attempt a(timeline, song, layout);
  a.view.options = e.active;
  a.view.screen = play::Screen::Decide;
  std::mt19937 rng;
  using enum play::Command;
  auto send = [&](SDL_JoystickID id, SDL_EventType type, bool focused = true) {
    SDL_Event event{};
    event.type = type;
    if (type == SDL_EVENT_JOYSTICK_REMOVED)
      event.jdevice.which = id;
    else
      event.jbutton.which = id;
    return play::joystick(a, layout, rng, e, event, focused, 0);
  };
  constexpr auto down = SDL_EVENT_JOYSTICK_BUTTON_DOWN,
                 up = SDL_EVENT_JOYSTICK_BUTTON_UP;
  e.devices.add(1, pad.guid, "Test");
  ASSERT_EQ(send(1, down), Start);
  std::array<float, 960> output{};
  a.engine.mix(output, 0);
  send(1, down);
  EXPECT_EQ(a.view.held, 0u);
  send(1, up);
  send(1, down);
  EXPECT_EQ(a.view.held, 1u);
  send(1, SDL_EVENT_JOYSTICK_REMOVED, false);
  EXPECT_EQ(a.view.held, 0u);
  e.devices.add(2, pad.guid, "Reconnected");
  send(1, down);
  send(2, down, false);
  send(2, down);
  EXPECT_EQ(a.view.held, 0u);
  send(2, up);
  send(2, down);
  EXPECT_EQ(a.view.held, 1u);
  a.key(SDL_SCANCODE_Z, true, 1);
  send(2, up);
  EXPECT_EQ(a.view.held, 1u);
  a.key(SDL_SCANCODE_Z, false, 2);
  EXPECT_EQ(a.view.held, 0u);
  a.view.screen = play::Screen::Result;
  EXPECT_EQ(send(2, down), Save);
  EXPECT_EQ(send(2, down), None);
  send(2, up);
  a.view.options.pad.buttons[Retry] = 4;
  SDL_Event retry{};
  retry.type = SDL_EVENT_JOYSTICK_BUTTON_DOWN;
  retry.jbutton.which = 2;
  retry.jbutton.button = 3;
  EXPECT_EQ(play::joystick(a, layout, rng, e, retry, true, 2), None);
  retry.type = SDL_EVENT_JOYSTICK_BUTTON_UP;
  EXPECT_EQ(play::joystick(a, layout, rng, e, retry, true, 2), None);
  retry.type = SDL_EVENT_JOYSTICK_BUTTON_DOWN;
  EXPECT_EQ(play::joystick(a, layout, rng, e, retry, true, 3), Start);
  play::Attempt fresh(timeline, song, layout);
  fresh.view.options = a.view.options;
  EXPECT_EQ(play::joystick(fresh, layout, rng, e, retry, true, 4), None);
}

TEST_F(Profile, NineButtonRoute) {
  Options o;
  auto &pad = o.pad;
  pad.guid = std::string(32, 'a');
  for (int i = 0; i < 7; ++i)
    pad.buttons[Key1 + i] = i + 1;
  for (int i = Up; i <= History; ++i)
    pad.buttons[i] = i + 1;
  pad.buttons[Settings] = 6;
  pad.buttons[Layout] = pad.buttons[Retry] = 1;
  pad.buttons[Reroll] = 2;
  pad.buttons[Leave] = 8;
  pad.buttons[Bga] = 9;
  o.calibrations[pad.guid] = {1};
  ASSERT_TRUE(o.error().empty()) << o.error();
  save(file, o);
  Editor editor(file);
  ASSERT_EQ(editor.active, o);
  editor.devices.add(1, pad.guid, "Pad");
  play::Timeline timeline(bms::parse("#BPM 120\n#00019:01\n", 0, true));
  auto layout = bms::layout(bms::Mode::Random, 42);
  auto original = layout;
  std::mt19937 rng(40);
  audio::Song song;
  play::Attempt a(timeline, song, layout);
  a.view.options = editor.active;
  a.view.mode = 2;
  std::array<float, 960> output{};
  a.engine.mix(output, 0);
  auto *current = &a;
  auto send = [&](int button, bool down) {
    SDL_Event event{};
    event.type =
        down ? SDL_EVENT_JOYSTICK_BUTTON_DOWN : SDL_EVENT_JOYSTICK_BUTTON_UP;
    event.jbutton.which = 1;
    event.jbutton.button = button;
    return play::joystick(*current, layout, rng, editor, event, true, 0);
  };
  using enum play::Command;
  EXPECT_EQ(send(0, true), None);
  EXPECT_EQ(send(1, true), None);
  EXPECT_EQ(a.view.held, 3u);
  a.tick(timeline.finish + 30000);
  ASSERT_EQ(a.view.screen, play::Screen::Result);
  EXPECT_EQ(a.view.held, 0u);
  EXPECT_EQ(send(0, true), None);
  EXPECT_EQ(send(0, false), None);
  EXPECT_EQ(send(1, false), None);
  EXPECT_EQ(send(0, true), Start);
  EXPECT_EQ(layout, original);
  play::Attempt fresh(timeline, song, layout);
  fresh.view = a.view;
  fresh.engine.mix(output, 0);
  current = &fresh;
  EXPECT_EQ(send(0, false), None);
  EXPECT_EQ(fresh.view.held, 0u);
  EXPECT_TRUE(fresh.result().trace.empty());
  fresh.tick(timeline.finish + 30000);
  ASSERT_EQ(fresh.view.screen, play::Screen::Result);
  EXPECT_EQ(send(1, true), Start);
  EXPECT_NE(layout, original);
  pad.buttons[Settings] = 0;
  save(file, o);
  EXPECT_EQ(Editor(file).active, o);
  pad.buttons[Reroll] = 1;
  EXPECT_FALSE(o.error().empty());
  pad.buttons[Reroll] = 2;
  pad.buttons[settings::Leave] = 3;
  EXPECT_FALSE(o.error().empty());
}

TEST_F(Profile, PadSettingsAfterRestart) {
  std::string guid(32, 'a');
  Options options;
  options.pad.guid = guid;
  for (int i = Up; i <= History; ++i)
    options.pad.buttons[i] = i + 1;
  save(file, options);
  Editor setup(file);
  setup.devices.add(1, guid, "Pad");
  setup.press(SDL_SCANCODE_F2);
  setup.press(SDL_SCANCODE_F3);
  for (int i = 0; i < 5; ++i)
    setup.press(SDL_SCANCODE_DOWN);
  ASSERT_EQ(std::string(caption(setup.selected())), "Settings");
  ASSERT_TRUE(render(setup));
  setup.press(SDL_SCANCODE_RETURN);
  SDL_Event event{};
  event.type = SDL_EVENT_JOYSTICK_BUTTON_DOWN;
  event.jbutton.which = 1;
  event.jbutton.button = 5;
  setup.joystick(event, true);
  setup.press(SDL_SCANCODE_F10);
  ASSERT_FALSE(setup.open());

  Editor e(file);
  e.devices.add(2, guid, "Pad");
  event.jbutton.which = 2;
  auto tap = [&](int button) {
    event.jbutton.button = button;
    event.type = SDL_EVENT_JOYSTICK_BUTTON_DOWN;
    auto key = e.selectionKey(event, true);
    if (key != SDL_SCANCODE_UNKNOWN)
      e.press(key);
    EXPECT_EQ(e.selectionKey(event, true), SDL_SCANCODE_UNKNOWN);
    event.type = SDL_EVENT_JOYSTICK_BUTTON_UP;
    EXPECT_EQ(e.selectionKey(event, true), SDL_SCANCODE_UNKNOWN);
  };
  tap(5);
  ASSERT_TRUE(e.open());
  EXPECT_EQ(e.selected(), Volume);
  tap(Open);
  tap(Down);
  tap(Open);
  tap(History);
  ASSERT_FALSE(e.open());
  EXPECT_EQ(Editor(file).active.volume, 90);
  EXPECT_FALSE(Editor(file).active.visible);
  tap(5);
  tap(5);
  ASSERT_TRUE(e.controller);
  tap(Open);
  ASSERT_TRUE(e.capturing());
  tap(Down);
  EXPECT_FALSE(e.capturing());
  EXPECT_FALSE(e.values().error().empty());
  tap(History);
  ASSERT_TRUE(e.open());
  tap(Open);
  tap(Up);
  tap(Parent);
  EXPECT_FALSE(e.open());
  EXPECT_EQ(e.active.pad.buttons[Up], 1);
}

TEST_F(Profile, HeldConfirmReportedLateAfterReconnect) {
  Editor e(file);
  auto &pad = e.active.pad;
  pad.guid = std::string(32, 'a');
  pad.buttons[Open] = 1;
  e.devices.add(1, pad.guid, "Pad");
  e.devices.remove(1);
  e.devices.add(2, pad.guid, "Pad");
  SDL_Event event{};
  event.jbutton.which = 2;
  event.type = SDL_EVENT_JOYSTICK_BUTTON_DOWN;
  EXPECT_EQ(e.selectionKey(event, true), SDL_SCANCODE_UNKNOWN);
  event.type = SDL_EVENT_JOYSTICK_BUTTON_UP;
  EXPECT_EQ(e.selectionKey(event, true), SDL_SCANCODE_UNKNOWN);
  event.type = SDL_EVENT_JOYSTICK_BUTTON_DOWN;
  EXPECT_EQ(e.selectionKey(event, true), SDL_SCANCODE_RETURN);
}

TEST_F(Profile, ControllerFocusAndInitialReports) {
  Editor e(file);
  e.active.pad.guid = std::string(32, 'b');
  e.active.pad.buttons[Open] = 1;
  e.devices.add(1, e.active.pad.guid, "Test");
  e.devices.connected.at(1).readyAt = 100;
  InputFocus focus{7};
  SDL_Event event{};
  auto window = [&](SDL_EventType type) {
    event = {};
    event.type = type;
    event.window.windowID = 7;
    focus.observe(event);
  };
  auto press = [&](Uint64 t, bool down) {
    event = {};
    event.type =
        down ? SDL_EVENT_JOYSTICK_BUTTON_DOWN : SDL_EVENT_JOYSTICK_BUTTON_UP;
    event.jbutton.timestamp = t;
    event.jbutton.which = 1;
    return e.selectionKey(event, focus.active);
  };
  window(SDL_EVENT_WINDOW_FOCUS_GAINED);
  EXPECT_EQ(press(50, true), SDL_SCANCODE_UNKNOWN);
  press(60, false);
  EXPECT_EQ(press(99, true), SDL_SCANCODE_UNKNOWN);
  press(99, false);
  EXPECT_EQ(press(100, true), SDL_SCANCODE_RETURN);
  EXPECT_EQ(press(110, true), SDL_SCANCODE_UNKNOWN);
  press(111, false);
  window(SDL_EVENT_WINDOW_FOCUS_LOST);
  EXPECT_EQ(press(112, true), SDL_SCANCODE_UNKNOWN);
  window(SDL_EVENT_WINDOW_FOCUS_GAINED);
  EXPECT_EQ(press(113, true), SDL_SCANCODE_UNKNOWN);
  press(114, false);
  EXPECT_EQ(press(115, true), SDL_SCANCODE_RETURN);
  EXPECT_EQ(e.joystick(event, true), 0);
}

TEST_F(Profile, ControllerCaptureAndOff) {
  Editor e(file);
  e.devices.add(1, std::string(32, 'a'), "Test");
  for (auto k :
       {SDL_SCANCODE_F2, SDL_SCANCODE_F3, SDL_SCANCODE_TAB, SDL_SCANCODE_F10})
    e.press(k);
  e.devices.add(2, e.active.pad.guid, "Twin");
  EXPECT_EQ(e.current(), 1u);
  e.devices.remove(2);
  e.press(SDL_SCANCODE_F2);
  e.press(SDL_SCANCODE_F3);
  e.press(SDL_SCANCODE_RETURN);
  ASSERT_TRUE(e.capturing());
  SDL_Event event{};
  event.type = SDL_EVENT_JOYSTICK_REMOVED;
  event.jdevice.which = 1;
  e.joystick(event, true);
  EXPECT_FALSE(e.capturing());
  e.press(SDL_SCANCODE_RETURN);
  EXPECT_FALSE(e.capturing());
  e.press(SDL_SCANCODE_TAB);
  e.press(SDL_SCANCODE_ESCAPE);
  EXPECT_FALSE(e.active.pad.guid.empty());
  std::string good;
  std::getline(std::ifstream(file), good);
  for (auto bad : {std::string(32, 'A'), std::string(32, '0')}) {
    std::ofstream(file) << std::string(good).replace(
        good.find(e.active.pad.guid), 32, bad);
    EXPECT_FALSE(Editor(file).warning.empty());
  }
  std::ofstream(file) << good.substr(0, good.rfind(' '));
  EXPECT_FALSE(Editor(file).warning.empty());
  std::ofstream(file) << good;
  for (auto k :
       {SDL_SCANCODE_F2, SDL_SCANCODE_F3, SDL_SCANCODE_TAB, SDL_SCANCODE_F10})
    e.press(k);
  EXPECT_EQ(std::ifstream(file).get(), '1');
  Editor again(file);
  EXPECT_TRUE(again.warning.empty());
  EXPECT_TRUE(again.active.pad.guid.empty());
}

TEST_F(Profile, ControllerStartupMonitorAndSessionGate) {
  Editor e(file);
  e.devices.add(1, std::string(32, 'a'), "Test");
  auto &device = e.devices.connected.at(1);
  device.opened(1000);
  for (auto k : {SDL_SCANCODE_F2, SDL_SCANCODE_F3, SDL_SCANCODE_TAB,
                 SDL_SCANCODE_RETURN})
    e.press(k);
  SDL_Event b{};
  b.type = SDL_EVENT_JOYSTICK_BUTTON_DOWN;
  b.jbutton.which = 1;
  b.jbutton.timestamp = 1000 + 50000000;
  e.joystick(b, true);
  EXPECT_TRUE(e.monitor().contains("initial"));
  EXPECT_TRUE(e.capturing());
  b.type = SDL_EVENT_JOYSTICK_BUTTON_UP;
  e.joystick(b, true);
  b.type = SDL_EVENT_JOYSTICK_BUTTON_DOWN;
  b.jbutton.timestamp = 1000 + 100000000;
  e.joystick(b, true);
  EXPECT_FALSE(e.capturing());
  InputFocus focus{7, true};
  EXPECT_FALSE(focus.accepts(b, b.common.timestamp + 1));
  EXPECT_TRUE(focus.accepts(b, b.common.timestamp));
  SDL_Event loss{};
  loss.type = SDL_EVENT_WINDOW_FOCUS_LOST;
  loss.window.windowID = 7;
  focus.observe(loss);
  b.jbutton.timestamp += 100;
  EXPECT_FALSE(focus.accepts(b, b.common.timestamp - 1));
  loss.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
  focus.observe(loss);
  EXPECT_TRUE(focus.accepts(b, b.common.timestamp - 1));
}

TEST(Controller, DigitalReversalAttacksWithoutRelease) {
  play::Timeline t(bms::parse("#BPM 120\n#00016:0102\n#00119:01\n", 0, true));
  audio::Song song;
  play::Attempt a(t, song, bms::layout(bms::Mode::Normal, 0));
  std::array<float, 960> out{};
  a.engine.mix(out, 0);
  a.button(settings::Scratch, true, 0);
  a.button(settings::SecondScratch, true, 1000000);
  ASSERT_EQ(a.result().trace.size(), 2u);
  EXPECT_EQ(a.result().trace.back().ex, 4);
}

TEST(Controller, ModularTravelDriftAndDiscontinuities) {
  settings::Turntable t;
  settings::Calibration c{1};
  EXPECT_EQ(t.sample(c, 32767, 0), 0);
  EXPECT_EQ(t.sample(c, -32768, 1), 0);
  EXPECT_EQ(t.sample(c, 32760, 2), 0);
  EXPECT_EQ(t.sample(c, -32512, 20000), 0);
  EXPECT_EQ(t.sample(c, -32256, 80000), 1);
  EXPECT_EQ(t.sample(c, -31744, 150000), 0);
  EXPECT_FALSE(t.expire(249999));
  EXPECT_EQ(t.sample(c, -32256, 249999), -1);
  EXPECT_TRUE(t.expire(349999));
  EXPECT_FALSE(t.expire(350000));
  c.inverted = true;
  EXPECT_EQ(t.sample(c, 0, 350000), 0);
  EXPECT_EQ(t.sample(c, 16384, 350001), -1);
  EXPECT_EQ(t.sample(c, -1, 350002), 0);
  EXPECT_EQ(t.sample(c, -513, 350003), 1);
  EXPECT_EQ(t.sample(c, 32255, 350004), 0);
  EXPECT_TRUE(t.expire(450003));
  t = {};
  for (int i = 0; i <= 1000; i++)
    EXPECT_EQ(t.sample(c, i * 50 - 25000, i * 10000), 0);
}

TEST_F(Profile, TurntableDraftRoutingAndPersistence) {
  Editor e(file);
  std::string id(32, 'b'), other(32, 'c');
  e.devices.add(1, id, "Test");
  e.devices.add(2, other, "Other");
  for (auto key : {SDL_SCANCODE_F2, SDL_SCANCODE_F3, SDL_SCANCODE_TAB,
                   SDL_SCANCODE_LEFT, SDL_SCANCODE_RETURN})
    e.press(key);
  ASSERT_EQ(e.selected(), Axis);
  EXPECT_FALSE(e.capturing());
  SDL_Event event{};
  event.type = SDL_EVENT_JOYSTICK_AXIS_MOTION;
  event.jaxis.which = 1;
  e.joystick(event, true);
  event.jaxis.value = 512;
  e.joystick(event, true);
  EXPECT_EQ(e.lastDirection(), 1);
  event.jaxis.timestamp = 200000000;
  event.jaxis.value = 513;
  e.joystick(event, true);
  EXPECT_EQ(e.lastDirection(), 1);
  ASSERT_TRUE(settings::render(e));
  e.blur();
  event.jaxis.value = 5000;
  e.joystick(event, true);
  EXPECT_EQ(e.lastDirection(), 0);
  for (int i = 0; i < 4; i++) {
    e.press(SDL_SCANCODE_DOWN);
    e.press(SDL_SCANCODE_RETURN);
  }
  event.jaxis.value = -5000;
  e.joystick(event, true);
  EXPECT_EQ(e.lastDirection(), 0);
  EXPECT_EQ(e.values().calibration(), (Calibration{1, true, 1024, 64, 150}));
  e.press(SDL_SCANCODE_TAB);
  EXPECT_EQ(e.values().calibration(), Calibration{});
  e.press(SDL_SCANCODE_RETURN);
  e.press(SDL_SCANCODE_TAB);
  e.press(SDL_SCANCODE_F10);
  Editor again(file);
  ASSERT_TRUE(again.warning.empty());
  EXPECT_TRUE(again.active.pad.guid.empty());
  ASSERT_EQ(again.active.calibrations.size(), 2u);
  EXPECT_EQ(again.active.calibrations.at(id).axis, 1);
  EXPECT_EQ(again.active.calibrations.at(other).stopMs, 150);
  again.devices.add(3, id, "Reconnected");
  for (auto key : {SDL_SCANCODE_F2, SDL_SCANCODE_F3, SDL_SCANCODE_TAB,
                   SDL_SCANCODE_LEFT, SDL_SCANCODE_DELETE, SDL_SCANCODE_ESCAPE})
    again.press(key);
  EXPECT_EQ(again.active, e.active);
  again.active.pad.guid = id;
  save(file, again.active);
  EXPECT_EQ(Editor(file).active, again.active);
}
TEST_F(Profile, CalibrationLimitsAndCorruption) {
  Options o;
  o.pad.guid = std::string(32, 'f');
  for (int i = 0; i < 16; i++)
    o.calibrations[std::string(31, '1') + "0123456789abcdef"[i]] = {
        16, true, 2048, 64, 200};
  save(file, o);
  EXPECT_LT(fs::file_size(file), 1200u);
  EXPECT_EQ(Editor(file).active, o);
  auto old = o;
  o.calibrations[o.pad.guid] = {1};
  EXPECT_THROW(save(file, o), std::runtime_error);
  EXPECT_EQ(Editor(file).active, old);
  std::string good;
  std::getline(std::ifstream(file), good);
  for (auto bad : {"17 1 2048 64 200", "16 0 0 64 200", "16 0 128 65 200",
                   "16 0 128 64", "16 0 128 64 0"}) {
    std::ofstream(file) << good.substr(0, good.rfind("16 1 2048")) << bad;
    EXPECT_FALSE(Editor(file).warning.empty());
  }
}
TEST_F(Profile, AxisGuardReversalHoldStopAndLoss) {
  Editor e(file);
  auto &id = e.active.pad.guid;
  id = std::string(32, 'a');
  e.active.calibrations[id] = {1};
  e.devices.add(1, id, "Test");
  e.devices.connected.at(1).opened(0);
  auto layout = bms::layout(bms::Mode::Normal, 0);
  std::mt19937 rng;
  play::Timeline t(bms::parse("#BPM 120\n#00056:0101\n#00119:01\n", 0, true));
  audio::Song song;
  std::array<float, 2> sound{.5, .5};
  song.keys[7][0].push_back(sound);
  song.keys[15][0].push_back(sound);
  for (int mode = 0; mode < 4; mode++) {
    play::Attempt a(t, song, layout);
    a.view.options = e.active;
    std::array<float, 960> out{};
    a.engine.mix(out, 0);
    auto axis = [&](int value, int us, bool focused = true) {
      SDL_Event ev{};
      ev.type = SDL_EVENT_JOYSTICK_AXIS_MOTION;
      ev.jaxis.which = 1;
      ev.jaxis.value = value;
      ev.jaxis.timestamp = 100000000 + us * 1000;
      play::joystick(a, layout, rng, e, ev, focused, us);
    };
    axis(-1000, -1);
    axis(-500, 0, false);
    axis(0, 0);
    EXPECT_EQ(a.view.held, 0u);
    axis(512, 0);
    ASSERT_EQ(a.view.held, 128u);
    a.engine.mix(out, 10000);
    EXPECT_EQ(out[0], .5f);
    axis(0, 20000);
    a.engine.mix(out, 20000);
    EXPECT_EQ(out[0], 0);
    EXPECT_TRUE(a.result().trace.empty());
    int end = mode == 0 ? 900000 : mode == 1 ? 990000 : 100000;
    for (int us = 60000; us <= end; us += 30000)
      axis((us / 30000) % 2 ? 512 : 0, us);
    if (mode < 2) {
      a.tick(end + 99999);
      EXPECT_EQ(a.view.held, 128u);
      a.tick(end + 100000);
    } else if (mode == 2)
      a.disconnect(end);
    else
      a.blur(end);
    EXPECT_EQ(a.view.held, 0u);
    ASSERT_EQ(a.result().trace.size(), 1u);
    EXPECT_EQ(a.result().trace.front().time, mode == 0   ? 1000000
                                             : mode == 1 ? 1000001
                                                         : end);
    EXPECT_EQ(a.result().trace.front().ex, mode < 2 ? 2 : 0);
    axis(2000, end + 200000);
    if (mode >= 2)
      EXPECT_EQ(a.view.held, 0u);
  }
}

TEST(Controller, AxisAttacksAndMixedSources) {
  play::Timeline t(
      bms::parse("#BPM 600\n#00016:01020304\n#00119:01\n", 0, true));
  audio::Song song;
  std::array<float, 2> sound{.5, .5};
  song.keys[7][0].push_back(sound);
  play::Attempt a(t, song, bms::layout(bms::Mode::Normal, 0));
  a.view.options.calibrations["test"] = {1};
  a.view.options.pad.guid = "test";
  std::array<float, 960> out{};
  a.engine.mix(out, 0);
  a.axis(0, 0);
  a.axis(512, 0);
  a.axis(1024, 50000);
  a.key(SDL_SCANCODE_A, true, 60000);
  ASSERT_EQ(a.result().trace.size(), 1u);
  a.axis(512, 100000);
  a.expireMotion(200000);
  EXPECT_EQ(a.view.held, 128u);
  a.button(settings::Scratch, true, 200000);
  a.button(settings::SecondScratch, true, 300000);
  a.disconnect(300001);
  EXPECT_EQ(a.view.held, 128u);
  a.key(SDL_SCANCODE_A, false, 300002);
  EXPECT_EQ(a.view.held, 0u);
  ASSERT_EQ(a.result().trace.size(), 4u);
  EXPECT_EQ(a.result().trace.back().ex, 8);
  int heard = 0;
  for (int us = 10000; us <= 320000; us += 10000) {
    a.engine.mix(out, us);
    if (out[0] != 0)
      ++heard;
  }
  EXPECT_EQ(heard, 4);
}

TEST(Controller, OrdinaryScratchReleaseComparedWithContinuousReversal) {
  play::Timeline t(bms::parse("#BPM 120\n#00056:0101\n#00119:01\n", 0, true));
  // Model a direction key going up one update before the next press.
  std::array<scoring::Edge, 2> edges{{{7, 0, true}, {7, 20000, false}}};
  auto released =
      scoring::evaluate(t.notes, edges, {t.rules.total, t.rules.rank});
  ASSERT_FALSE(released.trace.empty());
  EXPECT_EQ(released.trace.front().grade, scoring::Grade::Bad);
  EXPECT_EQ(released.trace.front().time, 20000);

  audio::Song song;
  for (auto mode : {bms::Mode::Normal, bms::Mode::Mirror, bms::Mode::Random}) {
    auto layout = bms::layout(mode, 42);
    ASSERT_EQ(layout[7], 7);
    play::Attempt a(t, song, layout);
    std::array<float, 960> out{};
    a.engine.mix(out, 0);
    a.button(settings::Scratch, true, 0);
    a.button(settings::SecondScratch, true, 20000);
    a.button(settings::Scratch, false, 20000);
    a.tick(1020001);
    ASSERT_EQ(a.result().trace.size(), 1u);
    EXPECT_EQ(a.result().trace.front().time, 1000001);
    EXPECT_EQ(a.result().trace.front().grade, scoring::Grade::PG);
  }
}

TEST(Controller, AxisReversalAtStopBoundary) {
  play::Timeline t(
      bms::parse("#BPM 120\n#00056:0101\n#00119:01\n", 0, true));
  audio::Song song;
  for (int us : {99999, 100000, 100001}) {
    play::Attempt a(t, song, bms::layout(bms::Mode::Normal, 0));
    a.view.options.pad.guid = "test";
    a.view.options.calibrations["test"] = {1};
    std::array<float, 960> out{};
    a.engine.mix(out, 0);
    a.axis(0, 0);
    a.axis(512, 0);
    a.axis(0, us);
    EXPECT_EQ(a.view.held, 128u);
    if (us < 100000) {
      EXPECT_TRUE(a.result().trace.empty());
      for (int i = 1; i <= 10; ++i)
        a.axis(-512 * i, us + 95000 * i);
      a.tick(1070000);
      ASSERT_EQ(a.result().trace.size(), 1u);
      EXPECT_EQ(a.result().trace.front().grade, scoring::Grade::PG);
      EXPECT_EQ(a.result().trace.front().time, 1000001);
    } else {
      ASSERT_FALSE(a.result().trace.empty());
      EXPECT_EQ(a.result().trace.front().grade, scoring::Grade::Bad);
      EXPECT_EQ(a.result().trace.front().time, 100000);
    }
  }
}
