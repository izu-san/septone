#include "play.hpp"
#include "selection.hpp"
#include "settings.hpp"
#include "window.hpp"
#include <SDL3/SDL.h>
#include <atomic>
#include <fstream>
#include <gtest/gtest.h>
#include <thread>

namespace {
class Window : public testing::Test {
protected:
  void SetUp() override {
    ASSERT_TRUE(SDL_Init(SDL_INIT_VIDEO)) << SDL_GetError();
  }
  void TearDown() override { SDL_Quit(); }

  void expect_success(SDL_EventType type) {
    SDL_Event event{};
    event.type = type;
    ASSERT_TRUE(SDL_PushEvent(&event)) << SDL_GetError();
    bool shown = false;
    auto watch = [](void *data, SDL_Event *event) {
      if (event->type == SDL_EVENT_WINDOW_SHOWN)
        *static_cast<bool *>(data) = true;
      return true;
    };
    ASSERT_TRUE(SDL_AddEventWatch(watch, &shown));
    EXPECT_EQ(run_window(), 0);
    SDL_RemoveEventWatch(watch, &shown);
    EXPECT_TRUE(shown);
    EXPECT_FALSE(SDL_HasEvent(type));
    int count = -1;
    auto windows = SDL_GetWindows(&count);
    SDL_free(static_cast<void *>(windows));
    EXPECT_EQ(count, 0);
  }
};

TEST_F(Window, Quit) { expect_success(SDL_EVENT_QUIT); }
TEST_F(Window, Close) { expect_success(SDL_EVENT_WINDOW_CLOSE_REQUESTED); }
} // namespace

TEST_F(Window, UnsupportedRulesKeepSelectionVisible) {
  ASSERT_STREQ(SDL_GetCurrentVideoDriver(), "dummy");
  auto selection = SDL_CreateWindow("Selection", 960, 540, 0);
  ASSERT_NE(selection, nullptr);
  for (auto header : {"#DEFEXRANK 200", "#TOTAL 1000001"}) {
    bms::Source source{std::string(header) + "\n#BPM 120\n#00119:01", false};
    EXPECT_THROW(
        play::run(selection, "example.bms", ".", source, "unused", {}, 0),
        play::UnsupportedRules);
    EXPECT_EQ(SDL_GetWindowFlags(selection) & SDL_WINDOW_HIDDEN, 0u);
  }
  SDL_DestroyWindow(selection);
}

TEST_F(Window, SelectionEvents) {
  ASSERT_STREQ(SDL_GetCurrentVideoDriver(), "dummy");
  ASSERT_TRUE(SDL_InitSubSystem(SDL_INIT_JOYSTICK));
  SDL_VirtualJoystickDesc device{};
  SDL_INIT_INTERFACE(&device);
  device.naxes = 1;
  device.nbuttons = 1;
  auto deck = SDL_AttachVirtualJoystick(&device);
  ASSERT_NE(deck, 0u);
  char guid[33]{};
  SDL_GUIDToString(SDL_GetJoystickGUIDForID(deck), guid, sizeof guid);
  settings::Options options;
  options.pad.guid = guid;
  options.calibrations[guid].axis = 1;
  options.pad.buttons[settings::Start] = 1;
  char dir[] = "/tmp/deck-XXXXXX";
  ASSERT_TRUE(mkdtemp(dir));
  std::filesystem::path root = dir;
  auto data = std::getenv("XDG_DATA_HOME");
  std::optional<std::string> old;
  if (data)
    old = data;
  setenv("XDG_DATA_HOME", dir, 1);
  settings::save(root / "settings", options);
  auto entry = root / "music_select.luaskin";
  std::ofstream(entry) << R"(
local row={dst={{x=0,y=0,w=100,h=100}}}
return {type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
image={{id="button",act=79,click=2}},text={{id="title",ref=12}},
destination={{id="title",dst=row.dst},{id="button",op={51},dst=row.dst}}}
)";
  Selection skin(entry);
  std::atomic<SDL_WindowID> id{};
  auto watch = [](void *p, SDL_Event *event) {
    if (event->type == SDL_EVENT_WINDOW_SHOWN)
      *static_cast<std::atomic<SDL_WindowID> *>(p) = event->window.windowID;
    return true;
  };
  ASSERT_TRUE(SDL_AddEventWatch(watch, &id));
  std::jthread input([&] {
    // Let the window consume the attachment before the 100 ms initial-state
    // guard.
    auto deadline = SDL_GetTicks() + 5000;
    while ((!id || SDL_HasEvent(SDL_EVENT_JOYSTICK_ADDED)) &&
           SDL_GetTicks() < deadline)
      SDL_Delay(5);
    SDL_Delay(150);
    SDL_Event event{};
    event.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
    event.window.windowID = id;
    SDL_PushEvent(&event);
    event = {};
    event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    event.button.windowID = id;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = 720;
    event.button.y = 270;
    SDL_PushEvent(&event);
    auto start = [&](bool down) {
      SDL_Event e{};
      e.type =
          down ? SDL_EVENT_JOYSTICK_BUTTON_DOWN : SDL_EVENT_JOYSTICK_BUTTON_UP;
      e.jbutton.which = deck;
      SDL_PushEvent(&e);
    };
    auto axis = [&](int value) {
      SDL_Event e{};
      e.type = SDL_EVENT_JOYSTICK_AXIS_MOTION;
      e.jaxis.which = deck;
      e.jaxis.value = value;
      SDL_PushEvent(&e);
    };
    start(true);
    for (int n : {0, 600, 0, 600})
      axis(n);
    start(false);
    start(true);
    axis(1200);
    axis(1800);
    start(false);
    event = {};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.scancode = SDL_SCANCODE_F6;
    SDL_PushEvent(&event);
    event = {};
    event.type = SDL_EVENT_QUIT;
    SDL_PushEvent(&event);
  });
  EXPECT_EQ(run_window(&skin, dir, root / "settings"), 0);
  input.join();
  SDL_RemoveEventWatch(watch, &id);
  EXPECT_EQ(skin.rivalName, "Pulse");
  EXPECT_EQ(skin.target.rank, ScoreTarget::rival);
  SDL_DetachVirtualJoystick(deck);
  if (old)
    setenv("XDG_DATA_HOME", old->c_str(), 1);
  else
    unsetenv("XDG_DATA_HOME");
  std::filesystem::remove_all(root);
}
