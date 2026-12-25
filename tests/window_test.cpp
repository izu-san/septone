#include "replay.hpp"
#include "history.hpp"
#include "selection_window.hpp"
#include "session.hpp"
#include "score_saves.hpp"
#include "play.hpp"
#include "selection.hpp"
#include "settings.hpp"
#include "stage.hpp"
#include "window.hpp"
#include <SDL3/SDL.h>
#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <fstream>
#include <gtest/gtest.h>
#include <thread>

namespace {
class Window : public testing::Test {
protected:
    void SetUp() override {
        ASSERT_TRUE(SDL_Init(SDL_INIT_VIDEO)) << SDL_GetError();
    }

    void TearDown() override {
        SDL_Quit();
    }

    void expect_success(SDL_EventType type) {
        SDL_Event event{};
        event.type = type;
        ASSERT_TRUE(SDL_PushEvent(&event)) << SDL_GetError();
        bool shown = false;
        auto watch = [](void *data, SDL_Event *event) {
            if (event->type == SDL_EVENT_WINDOW_SHOWN) {
                *static_cast<bool *>(data) = true;
            }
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

TEST_F(Window, Quit) {
    expect_success(SDL_EVENT_QUIT);
}

TEST_F(Window, Close) {
    expect_success(SDL_EVENT_WINDOW_CLOSE_REQUESTED);
}
} // namespace

TEST_F(Window, UnsupportedRulesKeepSelectionVisible) {
    ASSERT_STREQ(SDL_GetCurrentVideoDriver(), "dummy");
    play::ScoreSaves scores;
    auto selection = SDL_CreateWindow("Selection", 960, 540, 0);
    ASSERT_NE(selection, nullptr);
    for (auto header : {"#DEFEXRANK 200", "#TOTAL 1000001"}) {
        bms::Source source{std::string(header) + "\n#BPM 120\n#00119:01", false};
        EXPECT_THROW(play::run({.scores = scores,
                                .selection = selection,
                                .path = "example.bms",
                                .root = ".",
                                .source = source,
                                .chartId = "unused",
                                .options = {},
                                .returnedAt = 0}),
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
    if (data) {
        old = data;
    }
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
        if (event->type == SDL_EVENT_WINDOW_SHOWN) {
            *static_cast<std::atomic<SDL_WindowID> *>(p) = event->window.windowID;
        }
        return true;
    };
    ASSERT_TRUE(SDL_AddEventWatch(watch, &id));
    std::jthread input([&] {
        // Let the window consume the attachment before the 100 ms initial-state
        // guard.
        auto deadline = SDL_GetTicks() + 5000;
        while ((!id || SDL_HasEvent(SDL_EVENT_JOYSTICK_ADDED)) && SDL_GetTicks() < deadline) {
            SDL_Delay(5);
        }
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
            e.type = down ? SDL_EVENT_JOYSTICK_BUTTON_DOWN : SDL_EVENT_JOYSTICK_BUTTON_UP;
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
        for (int n : {0, 600, 0, 600}) {
            axis(n);
        }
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
    if (old) {
        setenv("XDG_DATA_HOME", old->c_str(), 1);
    } else {
        unsetenv("XDG_DATA_HOME");
    }
    std::filesystem::remove_all(root);
}

TEST_F(Window, DisplayTrial) {
    using namespace settings;
    using namespace presentation;
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("Display", 960, 540, 0), SDL_DestroyWindow);
    ASSERT_TRUE(window);
    char dir[] = "/tmp/display-XXXXXX";
    ASSERT_TRUE(mkdtemp(dir));
    auto file = std::filesystem::path(dir) / "settings";
    Editor e(file);
    auto &m = e.screen;
    m.start(window.get(), e.active.display);
    ASSERT_TRUE(m.notice.empty()) << m.notice << " " << SDL_GetError();
    e.press(SDL_SCANCODE_F2);
    e.selectTab(8);
    e.press(SDL_SCANCODE_DOWN);
    e.press(SDL_SCANCODE_RETURN);
    ASSERT_EQ(e.values().display.mode, Borderless);
    e.press(SDL_SCANCODE_F10);
    ASSERT_NE(e.deadline, 0u) << e.status() << " " << SDL_GetError();
    EXPECT_EQ(m.live.mode, Borderless);
    EXPECT_FALSE(std::filesystem::exists(file));
    e.trialShownNs = 100;
    e.press(SDL_SCANCODE_F10, 99);
    ASSERT_TRUE(e.open());
    EXPECT_FALSE(std::filesystem::exists(file));
    EXPECT_FALSE(e.expire(e.deadline - 1));
    EXPECT_TRUE(e.expire(e.deadline));
    EXPECT_EQ(m.live.mode, Windowed);
    e.press(SDL_SCANCODE_F10);
    e.press(SDL_SCANCODE_ESCAPE);
    EXPECT_EQ(m.live.mode, Windowed);
    EXPECT_TRUE(e.open());
    e.press(SDL_SCANCODE_F10);
    e.press(SDL_SCANCODE_F10);
    EXPECT_FALSE(e.open());
    auto saved = Editor(file).active.display;
    EXPECT_EQ(saved.mode, Borderless);
    play::Stage stage;
    SDL_Event key{};
    key.type = SDL_EVENT_KEY_DOWN;
    key.key.windowID = SDL_GetWindowID(window.get());
    key.key.scancode = SDL_SCANCODE_RETURN;
    key.key.mod = SDL_KMOD_ALT;
    EXPECT_TRUE(m.event(key, false, false, saved));
    EXPECT_TRUE(m.event(key, true, true, saved));
    EXPECT_EQ(m.live.mode, Borderless);
    EXPECT_TRUE(stage.displayEvent(window.get(), &e, key, true));
    EXPECT_EQ(m.live.mode, Windowed);
    int width, height;
    ASSERT_TRUE(SDL_GetWindowSizeInPixels(window.get(), &width, &height));
    EXPECT_EQ(stage.output.load().x, width);
    EXPECT_EQ(stage.output.load().y, height);
    key.key.repeat = true;
    EXPECT_TRUE(stage.displayEvent(window.get(), &e, key, true));
    EXPECT_EQ(m.live.mode, Windowed);
    key.type = SDL_EVENT_KEY_UP;
    EXPECT_TRUE(stage.displayEvent(window.get(), &e, key, true));
    m.start(window.get(), saved);
    EXPECT_EQ(m.live.mode, Borderless);
    SDL_Event removal{};
    removal.type = SDL_EVENT_DISPLAY_REMOVED;
    removal.display.displayID = SDL_GetDisplayForWindow(window.get());
    EXPECT_TRUE(m.event(removal, true, false, saved));
    EXPECT_EQ(m.live.mode, Windowed);
    EXPECT_FALSE(m.notice.empty());
    EXPECT_EQ(Editor(file).active.display, saved);
    e.press(SDL_SCANCODE_F2);
    e.selectTab(8);
    e.press(SDL_SCANCODE_UP);
    e.press(SDL_SCANCODE_RETURN);
    e.press(SDL_SCANCODE_F10);
    ASSERT_TRUE(e.deadline);
    ASSERT_EQ(m.live.cap, 30);
    EXPECT_TRUE(m.event(removal, true, true, saved));
    e.checkTrial();
    EXPECT_EQ(e.deadline, 0u);
    EXPECT_EQ(m.live.cap, saved.cap);
    e.press(SDL_SCANCODE_ESCAPE);
    auto bad = saved;
    bad.cap = 30;
    bad.sync = false;
    ASSERT_TRUE(m.apply(bad));
    bad.monitor = 123;
    EXPECT_FALSE(m.apply(bad));
    EXPECT_EQ(m.live.cap, 30);
    EXPECT_FALSE(m.live.sync);
    EXPECT_EQ(m.live.mode, Windowed);
    EXPECT_FALSE(SDL_GetWindowFlags(window.get()) & SDL_WINDOW_FULLSCREEN);
    bad.monitor = 0;
    bad.mode = Exclusive;
    bad.size = {999, 777, 12345};
    EXPECT_FALSE(m.apply(bad));
    EXPECT_EQ(m.live.mode, Windowed);
    ASSERT_FALSE(m.outputs.empty());
    if (std::string_view(SDL_GetCurrentVideoDriver()) == "x11") {
        ASSERT_FALSE(m.outputs.front().modes.empty());
    }
    if (!m.outputs.front().modes.empty()) {
        bad.size = m.outputs.front().modes.front();
        EXPECT_TRUE(m.apply(bad)) << SDL_GetError();
        EXPECT_TRUE(m.apply({}));
    }
    e.press(SDL_SCANCODE_F2);
    e.selectTab(8);
    e.press(SDL_SCANCODE_F10);
    ASSERT_TRUE(e.deadline);
    std::filesystem::rename(file, file.string() + ".saved");
    std::filesystem::create_directory(file);
    e.press(SDL_SCANCODE_F10);
    EXPECT_TRUE(e.open());
    EXPECT_TRUE(e.status().contains("Save failed"));
    EXPECT_EQ(m.live.mode, Windowed);
    std::filesystem::remove_all(dir);
}

TEST_F(Window, ScoreBacklogOutlivesSelectionWindows) {
    char dir[] = "/tmp/history-XXXXXX";
    ASSERT_TRUE(mkdtemp(dir));
    auto db = std::filesystem::path(dir) / "scores";
    std::filesystem::create_directory(db);
    auto record = history::finish("song", 0, bms::Mode::Normal, bms::layout(bms::Mode::Normal, 0),
                                  false, {}, bms::ChartRules{.rank = 100, .total = 300});
    {
        play::ScoreSaves saves(db);
        play::Snapshot view{play::Screen::Result};
        saves.submit(view, record, 0);
        ASSERT_TRUE(view.unsaved);
        for (int i = 0; i < 2; ++i) {
            SDL_Event event{};
            event.type = SDL_EVENT_QUIT;
            ASSERT_TRUE(SDL_PushEvent(&event));
            Manage manage = Manage::None;
            EXPECT_EQ(run_window(saves, nullptr, nullptr, {}, &manage, nullptr), 0);
        }
        std::filesystem::remove(db);
    }
    EXPECT_EQ(history::read(db, "song").previous, record);
    std::filesystem::remove_all(dir);
}

TEST_F(Window, ManagementRequiresFocusAndClosedPanels) {
    ASSERT_STREQ(SDL_GetCurrentVideoDriver(), "dummy");
    char dir[] = "/tmp/menu-XXXXXX";
    ASSERT_TRUE(mkdtemp(dir));
    const std::filesystem::path root = dir;
    const auto entry = root / "music_select.luaskin";
    std::ofstream(entry) << R"(
local row={dst={{x=0,y=0,w=100,h=100}}}
return {type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
text={{id="title",ref=12}},destination={{id="title",dst=row.dst}}}
)";
    Selection skin(entry);
    auto watch = [](void *, SDL_Event *shown) {
        if (shown->type != SDL_EVENT_WINDOW_SHOWN) {
            return true;
        }

        const auto id = shown->window.windowID;
        auto focus = [id](SDL_EventType type) {
            SDL_Event event{};
            event.type = type;
            event.window.windowID = id;
            SDL_PushEvent(&event);
        };
        auto key = [id](SDL_Scancode code, bool down = true) {
            SDL_Event event{};
            event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
            event.key.windowID = id;
            event.key.scancode = code;
            SDL_PushEvent(&event);
        };

        focus(SDL_EVENT_WINDOW_FOCUS_GAINED);
        key(SDL_SCANCODE_Q);
        key(SDL_SCANCODE_W);
        key(SDL_SCANCODE_Q, false);
        key(SDL_SCANCODE_F4);
        focus(SDL_EVENT_WINDOW_FOCUS_LOST);
        key(SDL_SCANCODE_F4);
        focus(SDL_EVENT_WINDOW_FOCUS_GAINED);
        key(SDL_SCANCODE_F6);
        focus(SDL_EVENT_QUIT);
        return true;
    };
    ASSERT_TRUE(SDL_AddEventWatch(watch, nullptr));
    Manage manage = Manage::None;
    play::ScoreSaves scores(root / "scores");
    EXPECT_EQ(run_window(scores, &skin, nullptr, root / "settings", &manage, nullptr), 0);
    SDL_RemoveEventWatch(watch, nullptr);
    EXPECT_EQ(manage, Manage::Library);
    std::filesystem::remove_all(root);
}

TEST_F(Window, HeldAndPreReturnEventsDoNotOpenManagement) {
    ASSERT_STREQ(SDL_GetCurrentVideoDriver(), "dummy");
    char dir[] = "/tmp/route-XXXXXX";
    ASSERT_TRUE(mkdtemp(dir));
    const std::filesystem::path root = dir;
    const auto entry = root / "music_select.luaskin";
    std::ofstream(entry) << R"(
local row={dst={{x=0,y=0,w=100,h=100}}}
return {type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
text={{id="title",ref=12}},destination={{id="title",dst=row.dst}}}
)";
    const auto local = std::getenv("SEPTONE_LUXE_FLAT");
    Selection skin(local ? std::filesystem::path(local) : entry);
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("Selection", 960, 540, 0), SDL_DestroyWindow);
    ASSERT_TRUE(window);
    std::optional<PreviewRenderer> preview(std::in_place, window.get());
    settings::Editor editor(root / "settings");
    play::ScoreSaves scores(root / "scores");
    Manage manage = Manage::None;
    SelectionWindow menu{scores, window.get(), &skin, nullptr, &manage, nullptr, preview, editor};
    menu.controls.settling = true;
    menu.controls.wheel.direction = 1;
    EXPECT_EQ(menu.restore(), Route::Handled);
    EXPECT_FALSE(menu.controls.settling);
    EXPECT_EQ(menu.controls.wheel.direction, 0);
    EXPECT_GT(menu.controls.returnedAt, 0u);
    menu.controls.focus = {SDL_GetWindowID(window.get()), true};
    menu.controls.returnedAt = 100;
    menu.controls.inherited.held[4] = 1 << 4;
    SDL_Event key{};
    key.type = SDL_EVENT_KEY_DOWN;
    key.key.raw = 36;
    key.key.scancode = SDL_SCANCODE_F6;
    key.key.timestamp = 100;
    EXPECT_EQ(menu.route(key), Route::Handled);
    key.type = SDL_EVENT_KEY_UP;
    EXPECT_EQ(menu.route(key), Route::Handled);
    key.type = SDL_EVENT_KEY_DOWN;
    key.key.timestamp = 99;
    EXPECT_EQ(menu.route(key), Route::Handled);
    key.key.timestamp = 100;
    editor.active.keys[settings::Start] = SDL_SCANCODE_F6;
    EXPECT_EQ(menu.route(key), Route::Handled);
    EXPECT_EQ(menu.controls.panel(), 1u);
    key.type = SDL_EVENT_KEY_UP;
    EXPECT_EQ(menu.route(key), Route::Handled);
    EXPECT_EQ(menu.controls.panel(), 0u);
    EXPECT_EQ(manage, Manage::None);
    editor.active.keys[settings::Start] = SDL_SCANCODE_Q;
    key.type = SDL_EVENT_KEY_DOWN;
    EXPECT_EQ(menu.route(key), Route::Quit);
    EXPECT_EQ(manage, Manage::Library);
    std::filesystem::remove_all(root);
}

TEST_F(Window, SelectionClickForwarding) {
    ASSERT_STREQ(SDL_GetCurrentVideoDriver(), "dummy");
    char dir[] = "/tmp/selection-click-XXXXXX";
    ASSERT_TRUE(mkdtemp(dir));
    const std::filesystem::path root = dir;
    const auto entry = root / "music_select.luaskin";
    std::ofstream(entry) << R"(
local row={dst={{x=0,y=0,w=60,h=100}}}
return {type=5,w=100,h=100,songlist={center=0,clickable={0},liston={row},listoff={row}},
image={{id="option",act=330},{id="practice",act=315},{id="slot",act=317}},
text={{id="title",ref=12}},destination={{id="title",dst=row.dst},
{id="option",dst={{x=0,y=70,w=30,h=20}}},
{id="practice",dst={{x=30,y=70,w=30,h=20}}},
{id="slot",dst={{x=60,y=70,w=30,h=20}}}}}
)";
    const auto chart = root / "song.bms";
    const std::string bytes = "#TITLE Song\n#BPM 120\n#00111:01\n";
    std::ofstream(chart) << bytes;
    std::string path;
    for (unsigned char byte : chart.string()) {
        path += std::format("{:02x}", byte);
    }
    std::ofstream(root / "songs") << "Table\t1\tSong\t" << history::sha256(bytes) << "\t" << path
                                  << "\n";
    Selection skin(entry, root / "songs", {}, {.folderDepth = 2});
    ASSERT_TRUE(skin.highlighted());
    EXPECT_EQ(replay::button(skin.click(75, 80)), 2);
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("Selection", 500, 500, 0), SDL_DestroyWindow);
    ASSERT_TRUE(window);
    std::optional<PreviewRenderer> preview(std::in_place, window.get());
    settings::Editor editor(root / "settings");
    play::ScoreSaves scores(root / "scores");
    SelectionWindow menu{scores, window.get(), &skin, nullptr, nullptr, nullptr, preview, editor};
    menu.controls.focus = {SDL_GetWindowID(window.get()), true};
    auto click = [&](float x) {
        SDL_Event event{};
        event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        event.button.windowID = menu.controls.focus.window;
        event.button.timestamp = SDL_GetTicksNS();
        event.button.button = SDL_BUTTON_LEFT;
        event.button.x = x;
        event.button.y = 100;
        EXPECT_EQ(menu.route(event), Route::Handled);
    };

    const bool initial = editor.active.view.sudden;
    click(75);
    EXPECT_NE(editor.active.view.sudden, initial);
    EXPECT_NE(settings::Editor(root / "settings").active.view.sudden, initial);
    click(225);
    EXPECT_FALSE(skin.confirmed());
    menu.controls.focus.active = false;
    click(375);
    EXPECT_FALSE(skin.confirmed());
    menu.controls.focus.active = true;
    click(375);
    EXPECT_EQ(skin.confirmed(), skin.highlighted());
    std::filesystem::remove_all(root);
}
