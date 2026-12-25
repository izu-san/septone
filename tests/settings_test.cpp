#include "menu.hpp"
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
        fs::permissions(root / "new", fs::perms::owner_all, fs::perm_options::add, ec);
        fs::remove_all(root);
    }

    std::error_code ec;
};

struct Setup : Profile {
    Editor *editor;
    SDL_Event event{};

    int button(int n, bool down = true, bool focused = true) {
        event = {};
        event.type = down ? SDL_EVENT_JOYSTICK_BUTTON_DOWN : SDL_EVENT_JOYSTICK_BUTTON_UP;
        event.jbutton.which = 1;
        event.jbutton.button = n;
        return editor->joystick(event, focused, true);
    }

    void turn(int value, int axis = 0, int id = 1, bool focused = true) {
        event = {};
        event.type = SDL_EVENT_JOYSTICK_AXIS_MOTION;
        event.jaxis.which = id;
        event.jaxis.axis = axis;
        event.jaxis.value = value;
        editor->joystick(event, focused);
    }

    void setup(Editor &e) {
        editor = &e;
        e.devices.add(1, std::string(32, 'a'), "Virtual deck");
        e.press(SDL_SCANCODE_F2);
        e.press(SDL_SCANCODE_F3);
    }
};

TEST_F(Setup, BackKeepsBindings) {
    Editor e(file);
    setup(e);
    ASSERT_EQ(e.current(), 1u);
    e.press(SDL_SCANCODE_RETURN);
    button(9);
    EXPECT_EQ(e.selected(), Select);
    e.press(SDL_SCANCODE_ESCAPE);
    EXPECT_EQ(e.active.pad.buttons[Start], 10);
    EXPECT_EQ(Editor(file).active, e.active);
}

TEST_F(Setup, TurnOnScratch) {
    Editor e(file);
    setup(e);
    e.press(SDL_SCANCODE_RIGHT);
    for (int i = 0; i < 7; i++) {
        e.press(SDL_SCANCODE_DOWN);
    }
    ASSERT_EQ(e.selected(), Scratch);
    e.press(SDL_SCANCODE_RETURN);
    ASSERT_TRUE(e.capturing());
    turn(32700, 2);
    turn(32710, 2);
    turn(0, 2, 2);
    turn(0, 2, 1, false);
    turn(0, 4);
    turn(18000, 4);
    EXPECT_TRUE(e.capturing());
    turn(-32700, 2);
    turn(-31900, 2);
    EXPECT_FALSE(e.capturing());
    e.press(SDL_SCANCODE_ESCAPE);
    EXPECT_EQ(e.active.calibration().axis, 3);
    EXPECT_EQ(Editor(file).active, e.active);
}

TEST_F(Setup, MediaAndKeyboardAutoSave) {
    Editor e(file);
    for (auto key :
         {SDL_SCANCODE_F2, SDL_SCANCODE_RETURN, SDL_SCANCODE_P, SDL_SCANCODE_RIGHT,
          SDL_SCANCODE_RIGHT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_RETURN, SDL_SCANCODE_ESCAPE}) {
        e.press(key);
    }
    EXPECT_EQ(e.active.keys[Up], SDL_SCANCODE_P);
    EXPECT_EQ(e.active.volume, 90);
    EXPECT_EQ(Editor(file).active, e.active);
}

TEST_F(Setup, GuidedAfterAudio) {
    Editor e(file);
    editor = &e;
    e.press(SDL_SCANCODE_F2);
    e.clickTab(90, 289, 960, 540);
    ASSERT_EQ(e.selected(), Sink);
    e.press(SDL_SCANCODE_ESCAPE);
    e.devices.add(1, std::string(32, 'a'), "Virtual deck");
    button(0);
    ASSERT_TRUE(e.guiding());
    EXPECT_FALSE(e.audioPage);
    EXPECT_EQ(e.selected(), Start);
    button(0, false);
    button(1);
    EXPECT_EQ(e.selected(), Select);
}

TEST_F(Setup, GuidedTurnAndRestart) {
    Editor e(file);
    editor = &e;
    const std::string guid(32, 'a');
    e.devices.add(1, guid, "Virtual deck");
    button(0, true, false);
    EXPECT_FALSE(e.open());
    button(0, false);
    button(0);
    ASSERT_TRUE(e.guiding());
    EXPECT_FALSE(fs::exists(file));
    button(0, false);
    for (int i = 0; i < 9; i++) {
        ASSERT_EQ(e.selected(), i == 0 ? Start : i == 1 ? Select : Key1 + i - 2);
        button(i);
        EXPECT_FALSE(e.liveAction().empty());
        button(i, false);
        if (i == 2) {
            button(i);
            EXPECT_TRUE(e.status().contains("Already"));
            button(i, false);
        }
    }
    ASSERT_EQ(e.selected(), Scratch);
    turn(0);
    turn(512);
    EXPECT_FALSE(e.open());
    EXPECT_FALSE(e.guiding());
    EXPECT_EQ(e.active.calibration().axis, 1);
    Editor again(file);
    again.devices.add(1, guid, "Virtual deck");
    EXPECT_EQ(again.active, e.active);
    for (auto *instance : {&e, &again}) {
        editor = instance;
        EXPECT_EQ(button(2), 3);
        EXPECT_EQ(instance->active.pad.action(3), Key1);
        button(2, false);
        EXPECT_FALSE(instance->open());
    }
}

TEST_F(Setup, DigitalPlatter) {
    Editor e(file);
    editor = &e;
    e.devices.add(1, std::string(32, 'a'), "Virtual deck");
    for (int i = 0; i <= 10; i++) {
        button(i);
        button(i, false);
    }
    ASSERT_TRUE(e.guiding());
    EXPECT_EQ(e.selected(), SecondScratch);
    button(11);
    EXPECT_FALSE(e.open());
    EXPECT_EQ(e.active.pad.action(11), Scratch);
    EXPECT_EQ(e.active.pad.action(12), SecondScratch);
}

TEST_F(Setup, EarlyReturnAndOff) {
    Editor e(file);
    editor = &e;
    e.devices.add(1, std::string(32, 'a'), "Virtual deck");
    button(1);
    button(1, false);
    button(9);
    button(9, false);
    button(9);
    EXPECT_FALSE(e.open());
    EXPECT_EQ(Editor(file).active.pad.buttons[Start], 10);
    button(9, false);
    for (auto key : {SDL_SCANCODE_F2, SDL_SCANCODE_F3, SDL_SCANCODE_TAB, SDL_SCANCODE_F10}) {
        e.press(key);
    }
    Editor again(file);
    again.devices.add(1, std::string(32, 'a'), "Virtual deck");
    EXPECT_FALSE(again.offerSetup());
    EXPECT_TRUE(again.active.pad.guid.empty());
}

TEST_F(Setup, PreserveOffAcrossTabsAndCalibration) {
    Editor e(file);
    setup(e);
    ASSERT_EQ(e.current(), 1u);
    e.press(SDL_SCANCODE_TAB);
    ASSERT_EQ(e.current(), 0u);
    e.press(SDL_SCANCODE_F3);
    e.press(SDL_SCANCODE_F3);
    EXPECT_EQ(e.current(), 0u);
    e.press(SDL_SCANCODE_F10);
    EXPECT_TRUE(Editor(file).active.pad.guid.empty());

    Editor again(file);
    setup(again);
    EXPECT_EQ(again.current(), 0u);
    again.press(SDL_SCANCODE_TAB);
    again.press(SDL_SCANCODE_RIGHT);
    again.press(SDL_SCANCODE_RIGHT);
    again.press(SDL_SCANCODE_RETURN);
    again.press(SDL_SCANCODE_ESCAPE);
    auto saved = Editor(file).active;
    EXPECT_TRUE(saved.pad.guid.empty());
    EXPECT_EQ(saved.calibrations.size(), 1u);
}

TEST_F(Setup, DeleteOnPreselectionDoesNotEnable) {
    Editor e(file);
    setup(e);
    e.press(SDL_SCANCODE_DELETE);
    e.press(SDL_SCANCODE_ESCAPE);
    EXPECT_TRUE(Editor(file).active.pad.guid.empty());
}

TEST_F(Setup, DeleteOnTwinDoesNotSwitchInstance) {
    Editor e(file);
    setup(e);
    e.press(SDL_SCANCODE_RETURN);
    button(4);
    button(4, false);
    e.press(SDL_SCANCODE_ESCAPE);
    ASSERT_EQ(e.current(), 1u);
    e.devices.add(2, std::string(32, 'a'), "Twin");
    for (auto key : {SDL_SCANCODE_F2, SDL_SCANCODE_F3, SDL_SCANCODE_TAB}) {
        e.press(key);
    }
    ASSERT_EQ(e.current(), 2u);
    e.press(SDL_SCANCODE_DELETE);
    EXPECT_TRUE(e.dirty());
    EXPECT_TRUE(e.status().contains("F10"));
    e.press(SDL_SCANCODE_ESCAPE);
    EXPECT_EQ(e.current(), 1u);
    EXPECT_EQ(Editor(file).active.pad.buttons[Start], 5);
}

TEST_F(Setup, NoStaleLearning) {
    Editor e(file);
    setup(e);
    for (auto k : {SDL_SCANCODE_RIGHT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_UP, SDL_SCANCODE_RETURN}) {
        e.press(k);
    }
    ASSERT_EQ(e.selected(), SecondScratch);
    turn(0);
    e.blur();
    e.press(SDL_SCANCODE_RETURN);
    turn(700);
    EXPECT_TRUE(e.capturing());
    turn(1500);
    EXPECT_EQ(e.active.calibration().axis, 1);
    EXPECT_EQ(e.selected(), Axis);
}

TEST_F(Setup, SaveFailureRetainsDraft) {
    Editor e(file);
    setup(e);
    fs::create_directories(file);
    e.press(SDL_SCANCODE_RETURN);
    button(4);
    EXPECT_TRUE(e.dirty());
    EXPECT_TRUE(e.status().contains("failed"));
    EXPECT_TRUE(e.active.pad.guid.empty());
    fs::remove(file);
    e.press(SDL_SCANCODE_F10);
    EXPECT_FALSE(e.open());
    EXPECT_EQ(Editor(file).active.pad.buttons[Start], 5);
}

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
        testing::internal::CaptureStderr();
        Editor e(file);
        EXPECT_EQ(testing::internal::GetCapturedStderr(), "Settings: Unknown settings format\n");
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
    auto media = good.find(" 1 100 ");
    ASSERT_NE(media, std::string::npos);
    for (auto invalid : {" 2 100", " 1 55", " 1 110", " 1 +10"}) {
        std::ofstream(file) << std::string(good).replace(media, 6, invalid);
        EXPECT_FALSE(Editor(file).warning.empty());
    }
    for (auto key : {SDL_SCANCODE_DOWN, SDL_SCANCODE_F5, SDL_SCANCODE_KP_1, SDL_SCANCODE_KP_ENTER,
                     SDL_SCANCODE_LSHIFT}) {
        std::ofstream(file) << "settings " << int(key) << good.substr(good.find(' ', 9));
        EXPECT_FALSE(Editor(file).warning.empty());
    }
    std::ofstream(file) << good << std::string(2048, ' ');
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
        fs::permissions(file.parent_path(), fs::perms::owner_read | fs::perms::owner_exec);
        Editor e(file);
        for (auto k : {SDL_SCANCODE_F2, SDL_SCANCODE_UP, SDL_SCANCODE_RETURN, SDL_SCANCODE_F10}) {
            e.press(k);
        }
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
    for (auto k : {SDL_SCANCODE_F2, SDL_SCANCODE_RETURN, SDL_SCANCODE_F5, SDL_SCANCODE_F10}) {
        e.press(k);
    }
    EXPECT_TRUE(e.capturing());
    e.blur();
    EXPECT_FALSE(e.capturing());
    for (auto k : {SDL_SCANCODE_RETURN, SDL_SCANCODE_F2, SDL_SCANCODE_RETURN, SDL_SCANCODE_ESCAPE,
                   SDL_SCANCODE_F10}) {
        e.press(k);
    }
    EXPECT_EQ(e.active.keys[Up], SDL_SCANCODE_ESCAPE);
    EXPECT_EQ(e.active.label(Up), "Esc");
    EXPECT_TRUE(e.footer().empty());
    for (auto k : {SDL_SCANCODE_F2, SDL_SCANCODE_F5, SDL_SCANCODE_F10}) {
        e.press(k);
    }
    EXPECT_EQ(Editor(file).active.keys[Up], SDL_SCANCODE_UP);
}

TEST_F(Profile, RestoredPlay) {
    Editor e(file);
    e.press(SDL_SCANCODE_F2);
    for (auto i : {Up, Down, Open, Parent, Key1, Key2, Key3, Key4, Key5, Key6, Key7, Scratch, Start,
                   Select, Leave}) {
        e.press(SDL_SCANCODE_RETURN);
        e.press(static_cast<SDL_Scancode>(SDL_SCANCODE_A + int(i)));
        e.press(SDL_SCANCODE_DOWN);
    }
    e.press(SDL_SCANCODE_RETURN);
    e.press(SDL_SCANCODE_F10);
    ASSERT_FALSE(e.open());
    auto viewOptions = e.active.view;
    bool visible = e.active.visible;
    optionEvent(viewOptions, visible, panelEvent(3, Key1));
    e.remember(viewOptions, visible);
    auto options = Editor(file).active;
    EXPECT_FALSE(options.visible);
    EXPECT_EQ(options.volume, 90);
    EXPECT_EQ(options.lanes(), "H I J K L M N + O scratch");
    play::Snapshot view{play::Screen::Game, bms::Mode::Normal, options};
    view.hidden = !options.visible;
    auto layout = bms::layout(bms::Mode::Normal, 0);
    play::Timeline timeline(bms::parse("#BPM 120\n#00019:01\n", 0, true));
    audio::Song song;
    auto &pcm = song.pcm["sample"];
    pcm = {.5, .5};
    song.keys[layout[0]][0].push_back(pcm);
    song.bgm.emplace_back(0, pcm);
    options.volume = 50;
    play::applyVolume(song, options);
    for (int i = 0; i < 2; ++i) {
        play::Attempt a(timeline, song, layout);
        a.view = view;
        std::array<float, 2> output{};
        a.engine.mix(output, 0);
        EXPECT_EQ(output[0], .25f);
        a.key(SDL_SCANCODE_H, true, 0, true);
        EXPECT_EQ(a.view.held, 0u);
        for (int j = 0; j < 8; ++j) {
            a.key(static_cast<SDL_Scancode>(SDL_SCANCODE_H + j), true, 0);
        }
        EXPECT_EQ(a.view.held, 255u);
        a.engine.mix(output, 21);
        EXPECT_EQ(output[0], .25f);
        a.key(SDL_SCANCODE_H, false, 30);
        EXPECT_EQ(a.view.held, 254u);
        a.blur(40);
        EXPECT_EQ(a.view.held, 0u);

        EXPECT_TRUE(view.hidden);
    }
    options.volume = 0;
    play::applyVolume(song, options);
    EXPECT_EQ(song.keyGain, 0);
    EXPECT_EQ(song.musicGain, 0);
    EXPECT_EQ(pcm.front(), .5f);
    audio::Engine muted(song);
    std::array<float, 2> block;
    muted.mix(block, 0);
    EXPECT_EQ(block[0], 0);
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
    options.keys[Leave] = SDL_SCANCODE_L;
    save(file, options);
    play::Timeline timeline(bms::parse("#BPM 120\n#00019:01\n", 0, true));
    audio::Song song;
    auto layout = bms::layout(bms::Mode::Normal, 0);
    play::Attempt a(timeline, song, layout);
    a.view = {play::Screen::Decide, bms::Mode::Normal, Editor(file).active};
    std::mt19937 rng(1);
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.windowID = 7;
    event.key.down = true;
    auto key = [&](SDL_Scancode code) {
        event.key.scancode = code;
        return play::dispatch(a, event, 7, 0);
    };
    using play::Command;
    EXPECT_EQ(key(SDL_SCANCODE_RETURN), Command::None);
    EXPECT_EQ(key(SDL_SCANCODE_J), Command::None);
    a.view.screen = play::Screen::Game;
    std::array<float, 2> out{};
    a.engine.mix(out, 0);
    EXPECT_EQ(key(SDL_SCANCODE_KP_ENTER), Command::None);
    EXPECT_EQ(a.view.held, 128u);
    SDL_Event lost{};
    lost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    lost.window.windowID = 7;
    play::dispatch(a, lost, 7, 1);
    EXPECT_EQ(a.view.held, 0u);
    EXPECT_EQ(key(SDL_SCANCODE_T), Command::None);
    a.view.screen = play::Screen::Result;
    EXPECT_EQ(key(SDL_SCANCODE_S), Command::None);
    a.view.unsaved = true;
    EXPECT_EQ(key(SDL_SCANCODE_T), Command::None);
    EXPECT_EQ(key(SDL_SCANCODE_ESCAPE), Command::None);
    EXPECT_EQ(key(SDL_SCANCODE_L), Command::None);
}

TEST_F(Profile, CategoriesAndMedia) {
    Editor e(file);
    for (auto k : {SDL_SCANCODE_F2, SDL_SCANCODE_RIGHT, SDL_SCANCODE_RETURN, SDL_SCANCODE_LEFT,
                   SDL_SCANCODE_RIGHT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_RETURN, SDL_SCANCODE_F10}) {
        e.press(k);
    }
    ASSERT_FALSE(e.open());
    auto saved = Editor(file).active;
    EXPECT_EQ(saved.keys[Key1], SDL_SCANCODE_LEFT);
    EXPECT_TRUE(saved.visible);
    EXPECT_EQ(saved.volume, 90);
}

TEST_F(Profile, UnknownLayoutStaysUntouched) {
    fs::create_directories(file.parent_path());
    std::string unknown = "8 82 81 40 42 11 20 26 41 29 22 27 7 6 9 25 4 39 0 1 "
                          "100 0 0 0 500 200 100 1 0 0 0 3 100 0 500 0 0 0 500";
    std::ofstream(file) << unknown;
    Editor e(file);
    EXPECT_FALSE(e.warning.empty());
    EXPECT_EQ(e.active, Options{});
    e.remember({}, false);
    EXPECT_FALSE(e.active.visible);
    EXPECT_THROW(save(file, Options{}), std::exception);
    std::string after;
    std::getline(std::ifstream(file), after);
    EXPECT_EQ(after, unknown);
    fs::rename(file, root / "backup");
    save(file, Options{});
    EXPECT_TRUE(Editor(file).warning.empty());
}

TEST_F(Profile, VolumeWrap) {
    Editor e(file);
    for (int step = 1; step <= 11; ++step) {
        for (auto k : {SDL_SCANCODE_F2, SDL_SCANCODE_RIGHT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_RIGHT,
                       SDL_SCANCODE_RETURN, SDL_SCANCODE_F10}) {
            e.press(k);
        }
        EXPECT_EQ(e.active.volume, step == 11 ? 100 : 100 - 10 * step);
    }
}

TEST_F(Profile, CanonicalEnter) {
    Editor e(file);
    for (auto k : {SDL_SCANCODE_F2, SDL_SCANCODE_RIGHT, SDL_SCANCODE_RETURN, SDL_SCANCODE_KP_ENTER,
                   SDL_SCANCODE_F10}) {
        e.press(k);
    }
    EXPECT_EQ(Editor(file).active.keys[Key1], SDL_SCANCODE_RETURN);
}

TEST_F(Profile, UnifiedSettings) {
    Editor e(file);
    e.press(SDL_SCANCODE_F2);
    for (int i = 0; i < 4; i++) {
        e.press(SDL_SCANCODE_RIGHT);
    }
    EXPECT_EQ(e.selected(), Sink);
    e.press(SDL_SCANCODE_RIGHT);
    EXPECT_TRUE(e.controller);
    e.press(SDL_SCANCODE_LEFT);
    EXPECT_EQ(e.selected(), Sink);
}

TEST_F(Profile, SidebarDraftAndCapture) {
    Editor e(file);
    e.press(SDL_SCANCODE_F2);
    e.press(SDL_SCANCODE_RETURN);
    e.clickTab(90, 289, 960, 540);
    e.press(SDL_SCANCODE_F3);
    EXPECT_TRUE(e.capturing());
    EXPECT_EQ(e.selected(), Up);
    e.press(SDL_SCANCODE_F2);
    for (int i = 0; i < 9; i++) {
        e.clickTab(240, (132 + 39 * i) * 8.f / 3, 2560, 1440);
        EXPECT_EQ(e.tab(), i);
        ASSERT_TRUE(settings::render(e));
    }
    e.press(SDL_SCANCODE_RIGHT);
    EXPECT_EQ(e.selected(), Up);
    e.clickTab(96, 404, 1024, 768);
    ASSERT_EQ(e.selected(), Sink);
    e.sinks = {"Device A"};
    e.press(SDL_SCANCODE_F5);
    e.press(SDL_SCANCODE_RETURN);
    EXPECT_FALSE(e.retryAudio);
    e.press(SDL_SCANCODE_RIGHT);
    EXPECT_TRUE(e.dirty());
    e.press(SDL_SCANCODE_ESCAPE);
    EXPECT_TRUE(e.active.sink.empty());
}

TEST_F(Profile, AudioSaveFailureAndRecovery) {
    Editor e(file);
    e.press(SDL_SCANCODE_F2);
    e.clickTab(100, 289, 960, 540);
    e.sinks = {"Device A"};
    std::ofstream(file.parent_path()) << "Blocked";
    e.press(SDL_SCANCODE_RETURN);
    EXPECT_FALSE(e.retryAudio);
    EXPECT_TRUE(e.dirty());
    EXPECT_TRUE(e.active.sink.empty());
    fs::remove(file.parent_path());
    e.press(SDL_SCANCODE_RIGHT);
    e.press(SDL_SCANCODE_F10);
    EXPECT_TRUE(e.retryAudio);
    Editor restored(file);
    EXPECT_EQ(restored.active.sink, "Device A");
    restored.press(SDL_SCANCODE_F2);
    restored.clickTab(100, 289, 960, 540);
    restored.press(SDL_SCANCODE_RETURN);
    EXPECT_TRUE(restored.active.sink.empty());
    for (int frames : {512, 64, 128, 256}) {
        restored.clickTab(100, 289, 960, 540);
        restored.press(SDL_SCANCODE_DOWN);
        restored.press(SDL_SCANCODE_RETURN);
        EXPECT_EQ(Editor(file).active.bufferFrames, frames);
    }
    restored.retryAudio = false;
    restored.press(SDL_SCANCODE_DOWN);
    restored.press(SDL_SCANCODE_RETURN);
    EXPECT_TRUE(restored.retryAudio);
}

TEST_F(Profile, InvalidAudioEncoding) {
    Options options;
    options.sink = "Headphones \xc2\xb7 USB";
    save(file, options);
    EXPECT_EQ(Editor(file).active.sink, options.sink);
    options.sink = "P";
    save(file, options);
    std::string line;
    std::getline(std::ifstream(file), line);
    ASSERT_TRUE(line.ends_with("0050"));
    line.resize(line.size() - 2);
    for (auto invalid : {"4g", "4A", "4/", "4", "ff", "00"}) {
        std::ofstream(file) << line << invalid;
        EXPECT_FALSE(Editor(file).warning.empty());
    }
}

TEST_F(Profile, AudioRequest) {
    Editor e(file);
    e.sinks = {"Sink A", "Sink B"};
    for (auto k :
         {SDL_SCANCODE_F2, SDL_SCANCODE_RIGHT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_RIGHT,
          SDL_SCANCODE_RIGHT, SDL_SCANCODE_RETURN, SDL_SCANCODE_DOWN, SDL_SCANCODE_RETURN}) {
        e.press(k);
    }
    auto saved = Editor(file).active;
    EXPECT_EQ(saved.sink, "Sink A");
    EXPECT_EQ(saved.bufferFrames, 512);
    saved.bufferFrames = 17;
    EXPECT_THROW(save(file, saved), std::exception);
    EXPECT_EQ(Editor(file).active.bufferFrames, 512);
}

TEST_F(Profile, GaugeFloor) {
    Editor e(file);
    for (int i : {1, 2, 0}) {
        auto v = e.active.view;
        optionEvent(v, e.active.visible, 341);
        e.remember(v, e.active.visible);
        EXPECT_EQ(Editor(file).active.view.bottom, i);
    }
    std::string line;
    std::getline(std::ifstream(file), line);
    ASSERT_TRUE(line.ends_with(" 0 256 00"));
    for (auto invalid : {" -1", " 3", " x"}) {
        std::ofstream(file) << std::string(line).replace(line.size() - 9, 2, invalid);
        EXPECT_FALSE(Editor(file).warning.empty());
        EXPECT_THROW(save(file, Options{}), std::exception);
    }
}

TEST_F(Profile, PreviousCategory) {
    Editor e(file);
    e.press(SDL_SCANCODE_F2);
    e.press(SDL_SCANCODE_UP);
    EXPECT_EQ(e.selected(), Normalize);
    e.press(SDL_SCANCODE_RIGHT);
    EXPECT_EQ(e.selected(), Sink);
    for (int i = 0; i < 5; i++) {
        e.press(SDL_SCANCODE_RIGHT);
    }
    EXPECT_EQ(e.selected(), Up);
    e.press(SDL_SCANCODE_RIGHT);
    e.press(SDL_SCANCODE_UP);
    EXPECT_EQ(e.selected(), Parent);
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
            if (!SDL_ReadSurfacePixel(frame.get(), x, y, &r, &g, &b, &a)) {
                return false;
            }

            return r == 169 && g == 152 && b == 255;
        };
        for (int i = 0; i < 8; ++i) {
            EXPECT_EQ(lavender(390, 155 + 40 * i), i == lane);
            EXPECT_EQ(i == 7 ? lavender(641, 210) : lavender(721 + i * 43 / 2, i % 2 ? 179 : 230),
                      i == lane);
        }
        e.press(SDL_SCANCODE_DOWN);
    }
    EXPECT_EQ(e.selected(), Start);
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
        EXPECT_TRUE(SDL_ReadSurfacePixel(frame.get(), 2 * x, 2 * y, &r, &g, &b, &a));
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
    for (auto k : {SDL_SCANCODE_F2, SDL_SCANCODE_F3, SDL_SCANCODE_TAB, SDL_SCANCODE_RIGHT,
                   SDL_SCANCODE_RETURN}) {
        e.press(k);
    }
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
    for (int i = 0; i < 3; i++) {
        e.press(SDL_SCANCODE_TAB);
    }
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
    for (auto k :
         {SDL_SCANCODE_F2, SDL_SCANCODE_F3, SDL_SCANCODE_TAB, SDL_SCANCODE_TAB, SDL_SCANCODE_F10}) {
        again.press(k);
    }
    EXPECT_EQ(again.current(), 5u);
    again.devices.remove(5);
    again.devices.add(6, guid, "Twin");
    EXPECT_EQ(again.current(), 0u);
}

TEST(Controller, ChordLongNoteDisconnect) {
    play::Timeline timeline(bms::parse("#BPM 120\n#00051:0101\n#00119:01\n", 0, true));
    audio::Song song;
    auto layout = bms::layout(bms::Mode::Normal, 0);
    play::Attempt a(timeline, song, layout);
    std::array<float, 960> output{};
    a.engine.mix(output, 0);
    for (int i = Key1; i <= Scratch; i++) {
        a.button(i, true, 0);
    }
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

TEST_F(Profile, QueuedSystemHoldsDuringPreparation) {
    Editor editor(file);
    auto &pad = editor.active.pad;
    pad.guid = std::string(32, 'a');
    pad.buttons[Start] = 1;
    pad.buttons[Select] = 2;
    pad.buttons[Key1] = 3;
    editor.devices.add(1, pad.guid, "Test");
    play::Timeline timeline(bms::parse("#BPM 120\n#00019:01\n", 0, true));
    audio::Song song;
    for (bool controller : {false, true}) {
        for (Uint64 time : {4999999, 5000000, 9000000, 10000000, 11000000}) {
            play::Attempt a(timeline, song, bms::layout(bms::Mode::Normal, 0));
            a.view.options = editor.active;
            a.view.screen = play::Screen::Decide;
            InputFocus focus{7, true};
            auto send = [&](SDL_Event event) {
                play::sessionEvent(a, &editor, focus, event, 10000000, 5000000);
            };
            auto press = [&](bool down, int action = Start) {
                SDL_Event event{};
                if (controller) {
                    event.type =
                        down ? SDL_EVENT_JOYSTICK_BUTTON_DOWN : SDL_EVENT_JOYSTICK_BUTTON_UP;
                    event.jbutton.which = 1;
                    event.jbutton.button = pad.buttons[action] - 1;
                } else {
                    event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
                    event.key.windowID = 7;
                    event.key.scancode = editor.active.keys[action];
                    event.key.down = down;
                }
                event.common.timestamp = time;
                send(event);
            };
            press(true);
            EXPECT_EQ(a.flow.pressed(Start), time >= 5000000);
            press(false);
            if (time < 5000000) {
                a.view.screen = play::Screen::Game;
                for (auto action : {Start, Select}) {
                    press(true, action);
                    EXPECT_FALSE(a.flow.pressed(action));
                    press(false, action);
                }
                continue;
            }

            EXPECT_FALSE(a.flow.pressed(Start));
            press(true);
            a.flow.begin(50000);
            a.view.screen = play::Screen::Game;
            a.flow.advance(a.view, 50001);
            EXPECT_TRUE(a.view.adjusting);
            SDL_Event blur{};
            blur.type = SDL_EVENT_WINDOW_FOCUS_LOST;
            blur.window.windowID = 7;
            send(blur);
            EXPECT_FALSE(a.flow.pressed(Start));
            press(false);

            // A final Decide batch can arrive after the switch to loading.
            focus.active = true;
            for (auto action : {Start, Select, Key1}) {
                press(true, action);
                EXPECT_EQ(a.flow.pressed(action), action != Key1 || time >= 10000000);
                if (action != Key1) {
                    a.flow.advance(a.view, 50002);
                    EXPECT_TRUE(a.view.adjusting);
                }
                press(false, action);
                EXPECT_FALSE(a.flow.pressed(action));
            }
            if (time < 10000000) {
                // A carried START is not the first tap of a cover toggle.
                auto sudden = a.view.options.view.sudden;
                time = 20000000;
                press(true);
                EXPECT_TRUE(a.flow.pressed(Start));
                EXPECT_EQ(a.view.options.view.sudden, sudden);
                press(false);
            }
        }
    }
}

TEST_F(Profile, ControllerRoutesCurrentContextAndReconnects) {
    Editor e(file);
    auto &pad = e.active.pad;
    pad.guid = std::string(32, 'a');
    pad.buttons[Key1] = 1;
    pad.buttons[Scratch] = pad.buttons[SecondScratch] = 2;
    EXPECT_FALSE(e.active.error().empty());
    pad.buttons[SecondScratch] = 3;
    EXPECT_TRUE(e.active.error().empty());
    EXPECT_EQ(pad.action(1), Key1);
    play::Timeline timeline(bms::parse("#BPM 120\n#00051:0101\n#00119:01\n", 0, true));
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
        if (type == SDL_EVENT_JOYSTICK_REMOVED) {
            event.jdevice.which = id;
        } else {
            event.jbutton.which = id;
        }
        return play::joystick(a, e, event, focused, 0);
    };
    constexpr auto down = SDL_EVENT_JOYSTICK_BUTTON_DOWN, up = SDL_EVENT_JOYSTICK_BUTTON_UP;
    e.devices.add(1, pad.guid, "Test");
    ASSERT_EQ(send(1, down), None);
    a.view.screen = play::Screen::Game;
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
    EXPECT_EQ(send(2, down), None);
}

TEST_F(Profile, NineButtonRoute) {
    Options o;
    o.pad.guid = std::string(32, 'a');
    for (int i = 0; i < 7; i++) {
        o.pad.buttons[Key1 + i] = i + 1;
    }
    o.pad.buttons[Start] = 8;
    o.pad.buttons[Select] = 9;
    o.calibrations[o.pad.guid] = {1};
    o.view.mode = bms::Mode::Random;
    save(file, o);
    Editor e(file);
    ASSERT_EQ(e.active, o);
    e.devices.add(1, o.pad.guid, "Pad");
    play::Timeline t(bms::parse("#BPM 120\n#00019:01\n", 0, true));
    auto layout = bms::layout(bms::Mode::Random, 42);
    std::mt19937 rng;
    audio::Song song;
    play::Attempt a(t, song, layout);
    a.view.options = e.active;
    auto send = [&](int button, bool down, int time) {
        SDL_Event b{};
        b.type = down ? SDL_EVENT_JOYSTICK_BUTTON_DOWN : SDL_EVENT_JOYSTICK_BUTTON_UP;
        b.jbutton.which = 1;
        b.jbutton.button = button;
        play::joystick(a, e, b, true, time);
    };
    send(7, true, 100);
    EXPECT_EQ(a.flow.advance(a.view, 60000000), play::Command::None);
    EXPECT_FALSE(a.view.ready);
    send(1, true, 60000001);
    EXPECT_EQ(a.view.options.view.duration, 500);
    EXPECT_GT(a.view.manualSpeed, t.hispeed(a.view.options.view));
    EXPECT_EQ(a.view.held, 0u);
    send(7, false, 61000000);
    a.flow.advance(a.view, 62000000);
    EXPECT_FALSE(a.view.ready);
    a.flow.advance(a.view, 62000001);
    EXPECT_TRUE(a.view.ready);
    EXPECT_EQ(a.flow.advance(a.view, 63200002), play::Command::Audio);
    o.pad.buttons[Select] = 1;
    EXPECT_FALSE(o.error().empty());
}

TEST_F(Profile, HeldConfirmReportedLateAfterReconnect) {
    Editor e(file);
    auto &pad = e.active.pad;
    pad.guid = std::string(32, 'a');
    pad.buttons[Key1] = 1;
    e.devices.add(1, pad.guid, "Pad");
    e.devices.remove(1);
    e.devices.add(2, pad.guid, "Pad");
    SDL_Event event{};
    event.jbutton.which = 2;
    event.type = SDL_EVENT_JOYSTICK_BUTTON_DOWN;
    EXPECT_EQ(e.joystick(event, true), 0);
    event.type = SDL_EVENT_JOYSTICK_BUTTON_UP;
    EXPECT_EQ(e.joystick(event, true), -1);
    event.type = SDL_EVENT_JOYSTICK_BUTTON_DOWN;
    EXPECT_EQ(e.joystick(event, true), 1);
}

TEST_F(Profile, ControllerFocusAndInitialReports) {
    Editor e(file);
    e.active.pad.guid = std::string(32, 'b');
    e.active.pad.buttons[Key1] = 1;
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
        event.type = down ? SDL_EVENT_JOYSTICK_BUTTON_DOWN : SDL_EVENT_JOYSTICK_BUTTON_UP;
        event.jbutton.timestamp = t;
        event.jbutton.which = 1;
        return e.joystick(event, focus.active);
    };
    window(SDL_EVENT_WINDOW_FOCUS_GAINED);
    EXPECT_EQ(press(50, true), 0);
    press(60, false);
    EXPECT_EQ(press(99, true), 0);
    press(99, false);
    EXPECT_EQ(press(100, true), 1);
    EXPECT_EQ(press(110, true), 0);
    press(111, false);
    window(SDL_EVENT_WINDOW_FOCUS_LOST);
    EXPECT_EQ(press(112, true), 0);
    window(SDL_EVENT_WINDOW_FOCUS_GAINED);
    EXPECT_EQ(press(113, true), 0);
    press(114, false);
    EXPECT_EQ(press(115, true), 1);
    EXPECT_EQ(e.joystick(event, true), 0);
}

TEST_F(Profile, ControllerCaptureAndOff) {
    Editor e(file);
    e.devices.add(1, std::string(32, 'a'), "Test");
    for (auto k : {SDL_SCANCODE_F2, SDL_SCANCODE_F3, SDL_SCANCODE_F10}) {
        e.press(k);
    }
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
    for (const auto &bad : {std::string(32, 'A'), std::string(32, '0')}) {
        std::ofstream(file) << std::string(good).replace(good.find(e.active.pad.guid), 32, bad);
        EXPECT_FALSE(Editor(file).warning.empty());
    }
    std::ofstream(file) << good.substr(0, good.rfind(' '));
    EXPECT_FALSE(Editor(file).warning.empty());
    std::ofstream(file) << good << '\n';
    for (auto k : {SDL_SCANCODE_F2, SDL_SCANCODE_F3, SDL_SCANCODE_TAB, SDL_SCANCODE_F10}) {
        e.press(k);
    }
    Editor again(file);
    EXPECT_TRUE(again.warning.empty());
    EXPECT_TRUE(again.active.pad.guid.empty());
}

TEST_F(Profile, ControllerStartupMonitorAndSessionGate) {
    Editor e(file);
    e.devices.add(1, std::string(32, 'a'), "Test");
    auto &device = e.devices.connected.at(1);
    device.opened(1000);
    for (auto k : {SDL_SCANCODE_F2, SDL_SCANCODE_F3, SDL_SCANCODE_RETURN}) {
        e.press(k);
    }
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
    for (int i = 0; i <= 1000; i++) {
        EXPECT_EQ(t.sample(c, i * 50 - 25000, i * 10000), 0);
    }
}

TEST_F(Profile, TurntableDraftRoutingAndPersistence) {
    Editor e(file);
    std::string id(32, 'b'), other(32, 'c');
    e.devices.add(1, id, "Test");
    e.devices.add(2, other, "Other");
    for (auto key : {SDL_SCANCODE_F2, SDL_SCANCODE_F3, SDL_SCANCODE_TAB, SDL_SCANCODE_RIGHT,
                     SDL_SCANCODE_RIGHT, SDL_SCANCODE_RETURN}) {
        e.press(key);
    }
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
    for (auto key : {SDL_SCANCODE_F2, SDL_SCANCODE_F3, SDL_SCANCODE_TAB, SDL_SCANCODE_RIGHT,
                     SDL_SCANCODE_RIGHT, SDL_SCANCODE_DELETE, SDL_SCANCODE_ESCAPE}) {
        again.press(key);
    }
    EXPECT_TRUE(again.active.pad.guid.empty());
    EXPECT_FALSE(again.active.calibrations.contains(id));
    EXPECT_EQ(again.active.calibrations.at(other), e.active.calibrations.at(other));
    EXPECT_EQ(Editor(file).active, again.active);
    again.active.pad.guid = id;
    save(file, again.active);
    EXPECT_EQ(Editor(file).active, again.active);
}

TEST_F(Profile, CalibrationLimitsAndCorruption) {
    Options o;
    o.pad.guid = std::string(32, 'f');
    for (int i = 0; i < 16; i++) {
        o.calibrations[std::string(31, '1') + "0123456789abcdef"[i]] = {16, true, 2048, 64, 200};
    }
    save(file, o);
    EXPECT_LT(fs::file_size(file), 1200u);
    EXPECT_EQ(Editor(file).active, o);
    auto old = o;
    o.calibrations[o.pad.guid] = {1};
    EXPECT_THROW(save(file, o), std::runtime_error);
    EXPECT_EQ(Editor(file).active, old);
    std::string good;
    std::getline(std::ifstream(file), good);
    for (auto bad :
         {"17 1 2048 64 200", "16 0 0 64 200", "16 0 128 65 200", "16 0 128 64", "16 0 128 64 0"}) {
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
            play::joystick(a, e, ev, focused, us);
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
        EXPECT_TRUE(a.result().trace.empty());
        int end = mode == 0 ? 900000 : mode == 1 ? 990000 : 100000;
        for (int us = 60000; us <= end; us += 30000) {
            axis((us / 30000) % 2 ? 512 : 0, us);
        }
        if (mode < 2) {
            a.tick(end + 99999);
            EXPECT_EQ(a.view.held, 128u);
            a.tick(end + 100000);
        } else if (mode == 2) {
            a.disconnect(end);
        } else {
            a.blur(end);
        }
        EXPECT_EQ(a.view.held, 0u);
        a.tick(1020001);
        ASSERT_EQ(a.result().trace.size(), 1u);
        EXPECT_EQ(a.result().trace.front().timeUs, 1000001);
        EXPECT_EQ(a.result().trace.front().grade, scoring::Grade::PG);
        axis(2000, end + 200000);
        if (mode >= 2) {
            EXPECT_EQ(a.view.held, 0u);
        }
    }
}

TEST(Controller, AxisAttacksAndMixedSources) {
    play::Timeline t(bms::parse("#BPM 600\n#00016:01020304\n#00119:01\n", 0, true));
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
        if (out[0] != 0) {
            ++heard;
        }
    }
    EXPECT_EQ(heard, 4);
}

TEST(Controller, OrdinaryScratchReleaseOnReversal) {
    play::Timeline t(bms::parse("#BPM 120\n#00056:0101\n#00119:01\n", 0, true));
    // Model a direction key going up one update before the next press.
    std::array<scoring::Edge, 2> edges{{{7, 0, true}, {7, 20000, false}}};
    auto released = scoring::evaluate(t.notes, edges, {t.rules.total, t.rules.rank});
    ASSERT_FALSE(released.trace.empty());
    EXPECT_EQ(released.trace.front().grade, scoring::Grade::Bad);
    EXPECT_EQ(released.trace.front().timeUs, 20000);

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
        EXPECT_EQ(a.result().trace.front().timeUs, 20000);
        EXPECT_EQ(a.result().trace.front().grade, scoring::Grade::Bad);
    }
}

TEST(Controller, AxisReversalAtStopBoundary) {
    play::Timeline t(bms::parse("#BPM 120\n#00056:0101\n#00119:01\n", 0, true));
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
        a.tick(1020001);
        ASSERT_EQ(a.result().trace.size(), us <= 100000 ? 1u : 2u);
        if (us > 100000) {
            EXPECT_EQ(a.result().trace.back().grade, scoring::Grade::Empty);
        }
        EXPECT_EQ(a.result().trace.front().grade,
                  us <= 100000 ? scoring::Grade::PG : scoring::Grade::Bad);
        EXPECT_EQ(a.result().trace.front().timeUs, us <= 100000 ? 1000001 : 100000);
    }
}

TEST_F(Profile, MapWithoutSystemButtons) {
    std::string guid(32, 'a');
    Options profile;
    profile.pad.guid = guid;
    profile.volume = 70;
    profile.calibrations[guid] = {1};
    for (int i = 0; i < 7; ++i) {
        profile.pad.buttons[Key1 + i] = i + 1;
    }
    save(file, profile);
    Editor editor(file);
    ASSERT_TRUE(editor.warning.empty());
    auto &o = editor.active;
    EXPECT_EQ(o.pad.guid, guid);
    EXPECT_EQ(o.calibration().axis, 1);
    EXPECT_EQ(o.volume, 70);
    for (int i = 0; i < 7; i++) {
        EXPECT_EQ(o.pad.buttons[Key1 + i], i + 1);
    }
    EXPECT_EQ(o.pad.buttons[Start], 0);
    EXPECT_EQ(o.pad.buttons[Select], 0);
    EXPECT_TRUE(editor.footer().contains("unavailable"));
    editor.devices.add(1, guid, "Test");
    EXPECT_TRUE(editor.footer().contains("Bind START"));
    save(file, o);
    EXPECT_EQ(Editor(file).active, o);
}

TEST_F(Profile, PersistPlayOptions) {
    Options o;
    auto &v = o.view;
    v.mode = bms::Mode::SRandomEx;
    v.fix = 4;
    v.gauge = 5;
    v.shift = 3;
    v.offset = -123;
    v.assist = play::Assist(127);
    v.autoTiming = true;
    save(file, o);
    EXPECT_EQ(Editor(file).active, o);
    v.mode = bms::Mode(10);
    EXPECT_FALSE(o.error().empty());
    v.mode = bms::Mode::Normal;
    v.gauge = 6;
    EXPECT_FALSE(o.error().empty());
}

TEST_F(Profile, FreshGauge) {
    EXPECT_EQ(Editor(file).active.view.gauge, 0);
}

TEST_F(Profile, ControllerBoundariesAndLiveAdjustment) {
    Editor editor(file);
    auto &pad = editor.active.pad;
    pad.guid = std::string(32, 'a');
    pad.buttons[Key1] = 1;
    pad.buttons[Start] = 2;
    editor.devices.add(1, pad.guid, "Pad");
    play::Timeline timeline(bms::parse("#BPM 120\n#00011:01\n#00119:01\n", 0, true));
    audio::Song song;
    play::Attempt a(timeline, song, bms::layout(bms::Mode::Normal, 0));
    a.view.options = editor.active;
    auto send = [&](int button, bool down, bool accepted) {
        SDL_Event event{};
        event.type = down ? SDL_EVENT_JOYSTICK_BUTTON_DOWN : SDL_EVENT_JOYSTICK_BUTTON_UP;
        event.jbutton.which = 1;
        event.jbutton.button = button;
        play::joystick(a, editor, event, accepted, 0);
    };
    a.view.screen = play::Screen::Decide;
    send(0, true, true);
    a.flow.begin(0);
    a.flow.edge(a.view, settings::Key1, true, true, 0);
    send(0, false, false);
    EXPECT_FALSE(a.flow.pressed(Key1));
    send(0, true, false);
    EXPECT_FALSE(a.flow.pressed(Key1));
    send(0, false, true);
    send(1, true, true);
    a.flow.begin(0);
    a.view.screen = play::Screen::Game;
    EXPECT_TRUE(a.flow.pressed(Start));
    std::array<float, 2> samples{};
    a.engine.mix(samples, 0);
    send(0, true, true);
    EXPECT_EQ(a.view.options.view.duration, 500);
    EXPECT_LT(a.view.manualSpeed, a.flow.entrySpeed);
    EXPECT_EQ(a.view.held, 1u);
    send(0, false, false);
    EXPECT_EQ(a.view.held, 0u);
    a.tick(100000);
    ASSERT_EQ(a.result().trace.size(), 1u);
    EXPECT_EQ(a.result().trace.front().grade, scoring::Grade::PG);
}

TEST(Controller, ScratchRepressAfterBlur) {
    play::Timeline t(bms::parse("#BPM 120\n#RANK 3\n#00056:0101\n#00119:01\n", 0, true));
    audio::Song song;
    for (int key : {int(settings::Scratch), settings::SecondScratch}) {
        play::Attempt a(t, song, bms::layout(bms::Mode::Normal, 0));
        a.engine.mix({}, 0);
        a.button(key, true, 0);
        a.blur(850000);
        a.button(key, true, 900000);
        EXPECT_EQ(a.view.held, 128u);
        a.tick(1020001);
        ASSERT_EQ(a.result().trace.size(), 1u);
        EXPECT_EQ(a.result().trace.front().grade, scoring::Grade::PG);
    }
}

TEST(Controller, AxisReversalSound) {
    play::Timeline t(
        bms::parse("#BPM 120\n#RANK "
                   "3\n#00056:0101\n#00016:00000000000000000001000000000000\n#00119:01\n",
                   0, true));
    audio::Song song;
    std::array<float, 2> first{.25f, .25f}, second{.5f, .5f};
    song.keys[7][0].push_back(first);
    song.keys[7][1125000].push_back(second);
    for (int head : {0, 50000}) {
        play::Attempt a(t, song, bms::layout(bms::Mode::Normal, 0));
        a.view.options.pad.guid = "test";
        a.view.options.calibrations["test"] = {.axis = 1, .stopMs = 1000};
        a.engine.mix({}, 0);
        a.axis(0, 0);
        a.axis(512, head);
        a.axis(0, 970000);
        a.tick(1020001);
        ASSERT_EQ(a.result().trace.size(), head ? 2u : 1u);
        std::vector<float> samples(96000);
        a.engine.mix(samples, 0);
        EXPECT_EQ(samples[head * 96 / 1000], .25f);
        EXPECT_EQ(samples[970 * 96], head ? .5f : 0.f);
    }
}

TEST_F(Profile, CoverAndLiftSwitches) {
    for (bool lifted : {true, false}) {
        Editor e(file);
        auto options = e.active.view;
        optionEvent(options, e.active.visible, 330);
        optionEvent(options, e.active.visible, 331);
        e.remember(options, e.active.visible);
        auto v = Editor(file).active.view;
        EXPECT_EQ(v.lifted, lifted);
        EXPECT_NE(v.sudden, lifted);
        EXPECT_EQ(v.cover, 200);
        EXPECT_EQ(v.lift, 100);
    }
}

TEST_F(Profile, CoverScratchJudgments) {
    play::Timeline t(bms::parse("#BPM 120\n#00016:0101\n#00119:01", 0, true));
    audio::Song song;
    auto layout = bms::layout(bms::Mode::Normal, 0);
    play::Attempt baseline(t, song, layout), edited(t, song, layout);
    for (auto a : {&baseline, &edited}) {
        Editor e(file);
        auto &pad = e.active.pad;
        pad.guid = std::string(32, 'a');
        pad.buttons[Start] = 1;
        pad.buttons[Scratch] = 2;
        pad.buttons[SecondScratch] = 3;
        e.devices.add(1, pad.guid, "Pad");
        a->view.options = e.active;
        a->view.screen = play::Screen::Game;
        auto send = [&](int button, bool down, int time) {
            SDL_Event event{};
            event.type = down ? SDL_EVENT_JOYSTICK_BUTTON_DOWN : SDL_EVENT_JOYSTICK_BUTTON_UP;
            event.jbutton.which = 1;
            event.jbutton.button = button;
            play::joystick(*a, e, event, true, time);
        };
        if (a == &edited) {
            send(0, true, 0);
        }
        send(1, true, 0);
        send(1, false, 1);
        EXPECT_EQ(a->view.held, 0u);
        a->engine.mix({}, 0);
        send(1, true, 10);
        a->flow.advance(a->view, 600010);
        send(1, false, 700000);
        send(2, true, 1000000);
        send(2, false, 1000010);
        a->tick(1200000);
    }
    EXPECT_EQ(edited.view.options.view.cover, 211);
    ASSERT_EQ(baseline.result().trace.size(), 2u);
    EXPECT_EQ(edited.result().trace, baseline.result().trace);
}

TEST_F(Profile, SelectionTiming) {
    Editor e(file);
    auto view = e.active.view;
    optionEvent(view, e.active.visible, panelEvent(3, Key3));
    e.remember(view, e.active.visible);
    EXPECT_TRUE(Editor(file).active.view.autoTiming);
    optionEvent(view, e.active.visible, panelEvent(3, Key5));
    e.remember(view, e.active.visible);
    EXPECT_EQ(Editor(file).active.view.offset, -1);
    EXPECT_FALSE(Editor(file).active.view.autoTiming);
}

TEST_F(Profile, TimingPersistenceAndReset) {
    Options o;
    o.view.offset = -42;
    o.view.autoTiming = true;
    save(file, o);
    Editor e(file);
    EXPECT_EQ(e.active, o);
    for (auto key : {SDL_SCANCODE_F2, SDL_SCANCODE_UP, SDL_SCANCODE_F5, SDL_SCANCODE_RETURN,
                     SDL_SCANCODE_ESCAPE}) {
        e.press(key);
    }
    EXPECT_EQ(Editor(file).active, o);
    for (auto key : {SDL_SCANCODE_F2, SDL_SCANCODE_F5, SDL_SCANCODE_F10}) {
        e.press(key);
    }
    EXPECT_EQ(Editor(file).active, Options{});
}

TEST_F(Profile, RejectInvalidLevels) {
    save(file, Options{});
    std::string line;
    std::getline(std::ifstream(file), line);
    for (auto suffix : {" fade 0", " fade 110 10 20 0", " fade 10 15 20 0", " fade 10 20 30 2",
                        " dead 0 0 0 0"}) {
        std::ofstream(file) << line << suffix;
        EXPECT_FALSE(Editor(file).warning.empty());
    }
}

TEST_F(Profile, PlaybackLevelsPersist) {
    auto items = categories()[3].items;
    ASSERT_EQ(items.size(), 5u);
    EXPECT_EQ(items.front(), Volume);
    Editor e(file);
    e.press(SDL_SCANCODE_F2);
    e.clickTab(100, 249, 960, 540);
    ASSERT_EQ(e.selected(), Volume);
    e.press(SDL_SCANCODE_RETURN);
    EXPECT_EQ(Editor(file).active.volume, 90);
    EXPECT_TRUE(render(e, 1));
    for (int i = 0; i < 4; ++i) {
        e.press(SDL_SCANCODE_DOWN);
        e.press(SDL_SCANCODE_RETURN);
        EXPECT_TRUE(render(e, 1));
    }
    EXPECT_EQ(Editor(file).active, e.active);
    EXPECT_EQ(e.active.music, 90);
    EXPECT_EQ(e.active.keysound, 90);
    EXPECT_EQ(e.active.effects, 90);
    EXPECT_TRUE(e.active.normalizeCharts);
    for (int i = 0; i < 4; ++i) {
        e.press(SDL_SCANCODE_UP);
    }
    e.press(SDL_SCANCODE_DOWN);
    e.press(SDL_SCANCODE_UP);
    EXPECT_EQ(e.selected(), Volume);
    e.press(SDL_SCANCODE_UP);
    EXPECT_EQ(e.selected(), Leave);
}

TEST_F(Profile, SingleSettingsLayout) {
    for (int offset : {-500, 0, 500}) {
        Options o;
        o.view.offset = offset;
        save(file, o);
        std::string line;
        std::getline(std::ifstream(file), line);
        EXPECT_TRUE(line.starts_with("settings "));
        EXPECT_TRUE(line.ends_with(" 0 256 00"));
        EXPECT_EQ(Editor(file).active, o);
    }
}

TEST_F(Profile, DisplayTab) {
    Editor e(file);
    e.press(SDL_SCANCODE_F2);
    e.press(SDL_SCANCODE_LEFT);
    EXPECT_EQ(std::string(caption(e.selected())), "Monitor");
}

TEST_F(Profile, DisplayModes) {
    using namespace presentation;
    Editor e(file);
    auto &m = e.screen;
    m.outputs = {{1, 11, "First", {1920, 1080, 60000}, {0, 0, 1920, 1080}, {}},
                 {2,
                  22,
                  "Second",
                  {2560, 1440, 144000},
                  {1920, 0, 2560, 1440},
                  {{1920, 1080, 60000}, {1920, 1080, 59940}, {1280, 720, 144000}}}};
    e.press(SDL_SCANCODE_F2);
    e.selectTab(8);
    auto press = [&] { e.press(SDL_SCANCODE_RETURN); };
    press();
    press();
    e.press(SDL_SCANCODE_DOWN);
    press();
    press();
    auto &p = e.values().display;
    EXPECT_EQ(p.monitor, 22u);
    EXPECT_EQ(p.mode, Exclusive);
    e.press(SDL_SCANCODE_DOWN);
    e.press(SDL_SCANCODE_DOWN);
    press();
    EXPECT_EQ(m.label(p, Refresh), "59.94 Hz");
    std::ranges::reverse(m.outputs);
    EXPECT_EQ(m.find(p.monitor)->id, 2u);
    e.press(SDL_SCANCODE_UP);
    press();
    EXPECT_EQ(p.size, (Size{1280, 720, 144000}));
    for (int i = 0; i < 2; ++i) {
        e.press(SDL_SCANCODE_DOWN);
    }
    press();
    e.press(SDL_SCANCODE_DOWN);
    press();
    EXPECT_FALSE(p.sync);
    EXPECT_EQ(p.cap, 30);
    for (auto scale : {2. / 3, 1., 2560. / 960}) {
        EXPECT_TRUE(render(e, scale));
    }
    e.selectTab(3);
    press();
    EXPECT_EQ(Editor(file).active.display, Preferences{});
    auto options = e.values();
    e.press(SDL_SCANCODE_ESCAPE);
    EXPECT_EQ(e.active.display, Preferences{});
    save(file, options);
    EXPECT_EQ(Editor(file).active.display, options.display);
    options.display.cap = 1;
    EXPECT_THROW(save(file, options), std::exception);
}

TEST(DisplayGeometry, BarsAndEdges) {
    using namespace presentation;
    auto r = fit(1024, 768);
    EXPECT_EQ(r.y, 96);
    EXPECT_FALSE(pointer(0, 95, r));
    EXPECT_FALSE(pointer(0, 672, r));
    EXPECT_FALSE(pointer(1024, 96, r));
    EXPECT_EQ(pointer(512, 384, r)->y, .5f);
    EXPECT_EQ(pointer(0, 96, r)->y, 1.f);
    auto wide = fit(2560, 1080);
    EXPECT_EQ(wide.x, 320);
    EXPECT_FALSE(pointer(319, 100, wide));
    EXPECT_FALSE(pointer(2240, 100, wide));
    EXPECT_EQ(pointer(1280, 540, wide)->x, .5f);
}
