#include "chart.hpp"
#include "history.hpp"
#include "replay.hpp"
#include <algorithm>
#include "selection_window.hpp"
#include "score_saves.hpp"
#include "selection.hpp"
#include "settings.hpp"
#include "window.hpp"
#include <SDL3/SDL.h>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <fstream>
#include <gtest/gtest.h>

TEST(SelectionButtons, ClickForwarding) {
    ASSERT_TRUE(SDL_Init(SDL_INIT_VIDEO));

    struct Cleanup {
        ~Cleanup() {
            SDL_Quit();
        }
    } cleanup;

    ASSERT_STREQ(SDL_GetCurrentVideoDriver(), "dummy");
    char dir[] = "/tmp/selection-click-XXXXXX";
    ASSERT_TRUE(mkdtemp(dir));
    const std::filesystem::path root = dir;
    const auto entry = root / "music_select.luaskin";
    std::ofstream(entry) << R"(
local s=require("main_state")
local row={dst={{x=0,y=0,w=60,h=100}}}
return {type=5,input=500,w=100,h=100,songlist={center=0,clickable={0},liston={row},listoff={row}},
image={{id="skins",act=14},{id="bindings",act=13},{id="constant",act=400,ref=400},
{id="manual",act=15},{id="auto",act=16},{id="cover",act=315},
{id="option",act=330},{id="practice",act=315},{id="slot",act=317}},
text={{id="title",ref=12}},destination={{id="title",dst=row.dst},
{id="timing",dst=row.dst,draw=function() return s.number(423)==8 and s.number(424)==9 end},
{id="maximum",dst=row.dst,draw=function() return s.number(72)==2 end},
{id="cleared",dst=row.dst,draw=function() return s.number(72)==0 end},
{id="skins",dst={{x=65,y=10,w=10,h=20}}},
{id="bindings",dst={{x=80,y=10,w=10,h=20}}},
{id="constant",op={23},timer=23,loop=300,dst={{time=300,x=80,y=10,w=10,h=20}}},
{id="bothOn",
 draw=function() return s.event_index(302)==1 and s.event_index(400)==1 end,dst=row.dst},
{id="bothOff",
 draw=function() return s.event_index(302)==0 and s.event_index(400)==0 end,dst=row.dst},
{id="manual",dst={{x=0,y=40,w=30,h=20}}},
{id="auto",dst={{x=30,y=40,w=30,h=20}}},
{id="cover",timer=21,dst={{time=0,x=0,y=40,w=60,h=20}}},
{id="option",dst={{x=0,y=70,w=30,h=20}}},
{id="practice",dst={{x=30,y=70,w=30,h=20}}},
{id="slot",dst={{x=60,y=70,w=30,h=20}}}}}
)";
    const auto chart = root / "song.bms";
    const std::string bytes = "#TITLE Song\n#BPM 120\n#00119:01\n";
    std::ofstream(chart) << bytes;
    std::string path;
    for (unsigned char byte : chart.string()) {
        path += std::format("{:02x}", byte);
    }
    const auto course =
        "{\"constraint\":[],\"songs\":[[\"" + history::sha256(bytes) + "\",\"" + path + "\"]]}";
    std::ofstream(root / "songs") << "Table\t1\tSong\t" << history::sha256(bytes) << "\t" << path
                                  << "\nTable\t1\tGrade\t" << history::sha256(course)
                                  << "\tcourse:" << course << "\n";
    Selection skin(entry, root / "songs", {}, {.folderDepth = 2});
    ASSERT_TRUE(skin.highlighted());
    skin.record.details.emplace(bms::load(chart, 0, true), false);
    skin.sample({.us = 0});
    EXPECT_TRUE(skin.visible("maximum"));
    skin.record.early = 8;
    skin.record.late = 9;
    skin.record.ex = 1;
    skin.sample({.us = 0});
    EXPECT_TRUE(skin.visible("timing"));
    EXPECT_TRUE(skin.visible("maximum"));
    skin.record = {};
    skin.sample({.us = 0});
    EXPECT_TRUE(skin.visible("cleared"));
    EXPECT_FALSE(skin.visible("timing"));
    for (auto us : {0, 499999, 500000}) {
        skin.sample({.us = us});
        EXPECT_EQ(skin.click(15, 50), 0);
        EXPECT_EQ(skin.click(45, 50), 0);
        EXPECT_EQ(skin.click(75, 80), 0);
    }
    skin.sample({.us = 500001});
    for (int id : {15, 16}) {
        EXPECT_EQ(std::ranges::count(skin.items(), id, &Element::action), 1);
    }
    EXPECT_EQ(skin.click(15, 50), 15);
    EXPECT_EQ(skin.click(45, 50, true), -16);
    EXPECT_EQ(replay::button(skin.click(75, 80)), 2);
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("Selection", 500, 500, 0), SDL_DestroyWindow);
    ASSERT_TRUE(window);
    std::optional<PreviewRenderer> preview(std::in_place, window.get());
    settings::Editor editor(root / "settings");
    play::ScoreSaves scores(root / "scores");
    SelectionWindow menu{scores, window.get(), &skin, nullptr, nullptr, nullptr, preview, editor};
    menu.controls.focus = {SDL_GetWindowID(window.get()), true};
    auto click = [&](float x, float y = 100, bool right = false) {
        SDL_Event event{};
        event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        event.button.windowID = menu.controls.focus.window;
        event.button.timestamp = SDL_GetTicksNS();
        event.button.button = right ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
        event.button.x = x;
        event.button.y = y;
        EXPECT_EQ(menu.route(event), Route::Handled);
    };

    auto key = [&](SDL_Scancode code) {
        SDL_Event event{};
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.windowID = menu.controls.focus.window;
        event.key.timestamp = SDL_GetTicksNS();
        event.key.scancode = code;
        EXPECT_EQ(menu.route(event), Route::Handled);
    };
    auto panel = [&](unsigned value, int64_t us) {
        menu.controls.modifiers[0] = value;
        skin.sample({.us = us}, value, editor.active.view, editor.active.visible);
    };
    auto constant = [&](bool on) {
        EXPECT_EQ(enabled(editor.active.view.assist, play::Assist::Constant), on);
        EXPECT_EQ(settings::Editor(root / "settings").active.view.assist,
                  editor.active.view.assist);
        EXPECT_EQ(skin.visible("bothOn"), on);
        EXPECT_EQ(skin.visible("bothOff"), !on);
    };

    panel(0, 500000);
    click(425, 400);
    EXPECT_FALSE(editor.open());
    panel(0, 600000);
    EXPECT_EQ(std::ranges::count(skin.items(), 13, &Element::action), 1);
    menu.controls.returnedAt = UINT64_MAX;
    click(425, 400);
    EXPECT_FALSE(editor.open());
    menu.controls.returnedAt = 0;
    menu.controls.focus.active = false;
    click(425, 400);
    menu.controls.focus.active = true;
    for (unsigned modifier : {1, 2, 3}) {
        menu.controls.modifiers[0] = modifier;
        click(425, 400);
        EXPECT_FALSE(editor.open());
    }
    panel(0, 700000);
    click(425, 400);
    ASSERT_TRUE(editor.open());
    key(SDL_SCANCODE_RETURN);
    ASSERT_TRUE(editor.capturing());
    click(425, 400);
    EXPECT_TRUE(editor.capturing());
    key(SDL_SCANCODE_F2);
    EXPECT_FALSE(editor.capturing());
    EXPECT_TRUE(editor.open());
    key(SDL_SCANCODE_ESCAPE);
    EXPECT_FALSE(editor.open());
    EXPECT_FALSE(skin.confirmed());

    panel(3, 1000000);
    panel(3, 1299000);
    EXPECT_FALSE(skin.visible("constant"));
    click(425, 400);
    constant(false);
    panel(3, 1300000);
    EXPECT_EQ(std::ranges::count(skin.items(), 400, &Element::action), 1);
    menu.controls.modifiers[0] = 0;
    click(425, 400);
    constant(false);
    EXPECT_FALSE(editor.open());
    menu.controls.modifiers[0] = 3;
    menu.controls.focus.active = false;
    click(425, 400);
    constant(false);
    menu.controls.focus.active = true;
    menu.controls.returnedAt = UINT64_MAX;
    click(425, 400);
    menu.controls.returnedAt = 0;
    constant(false);
    click(425, 400);
    constant(true);
    EXPECT_FALSE(editor.open());
    panel(2, 1600000);
    EXPECT_FALSE(skin.visible("constant"));
    key(editor.active.keys[settings::Key2]);
    constant(false);
    key(editor.active.keys[settings::Key2]);
    constant(true);
    panel(3, 2000000);
    panel(3, 2600000);
    click(425, 400, true);
    constant(false);
    panel(0, 3000000);
    EXPECT_FALSE(skin.visible("constant"));
    click(425, 400, true);
    EXPECT_TRUE(editor.open());
    key(SDL_SCANCODE_ESCAPE);
    panel(0, 3100000);

    Manage manage = Manage::None;
    SelectionWindow daily{scores, window.get(), &skin, nullptr, &manage, nullptr, preview, editor};
    daily.controls.focus = menu.controls.focus;
    SDL_Event settings{};
    settings.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    settings.button.windowID = daily.controls.focus.window;
    settings.button.button = SDL_BUTTON_LEFT;
    settings.button.timestamp = SDL_GetTicksNS();
    settings.button.x = 350;
    settings.button.y = 400;
    EXPECT_EQ(daily.route(settings), Route::Quit);
    EXPECT_EQ(manage, Manage::Skins);
    manage = Manage::None;
    settings = {};
    settings.type = SDL_EVENT_KEY_DOWN;
    settings.key.windowID = daily.controls.focus.window;
    settings.key.timestamp = SDL_GetTicksNS();
    settings.key.scancode = SDL_SCANCODE_F4;
    EXPECT_EQ(daily.route(settings), Route::Quit);
    EXPECT_EQ(manage, Manage::Skins);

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
    for (float x : {75.f, 225.f}) {
        skin.sample({.us = 600000});
        menu.controls.returnedAt = UINT64_MAX;
        click(x, 250);
        EXPECT_FALSE(skin.confirmed());

        menu.controls.returnedAt = 0;
        menu.controls.focus.active = false;
        click(x, 250);
        EXPECT_FALSE(skin.confirmed());
        menu.controls.focus.active = true;
        menu.controls.modifiers[0] = 1;
        click(x, 250);
        EXPECT_FALSE(skin.confirmed());
        menu.controls.modifiers[0] = 0;
        skin.sample({.us = 1000000}, 1, editor.active.view, true);
        click(x, 250);
        EXPECT_FALSE(skin.confirmed());
        for (bool right : {false, true}) {
            skin.sample({.us = 1600000});
            click(x, 250, right);
            EXPECT_EQ(skin.confirmed(), skin.highlighted());
            skin.resume(editor.active.view, true);
            click(x, 250);
            EXPECT_FALSE(skin.confirmed());
        }
    }
    skin.sample({.us = 600000});
    click(375);
    EXPECT_EQ(skin.confirmed(), skin.highlighted());
    skin.resume(editor.active.view, true);
    skin.sample({.us = 600000});
    skin.move(1);
    ASSERT_FALSE(skin.highlighted());
    for (bool right : {true, false}) {
        skin.sample({.us = 600000});
        click(75, 250, right);
        click(225, 250, right);
        click(375, 100, right);
        EXPECT_TRUE(skin.confirmedCourse().empty());
    }
    skin.open();
    EXPECT_EQ(skin.confirmedCourse(), course);
    skin.move(-1);
    ASSERT_TRUE(skin.highlighted());
    skin.sample({.us = 600000});
    std::filesystem::remove(chart);
    click(75, 250);
    EXPECT_FALSE(skin.confirmed());
    EXPECT_FALSE(skin.highlighted());
    skin.back();
    for (float x : {75.f, 225.f}) {
        skin.sample({.us = 600000});
        click(x, 250);
        EXPECT_EQ(skin.folderDepth(), 1);
        EXPECT_FALSE(skin.confirmed());
    }
    std::filesystem::remove_all(root);
}

TEST(SelectionButtons, SilentPopupCallbacks) {
    char dir[] = "/tmp/selection-popup-XXXXXX";
    ASSERT_TRUE(mkdtemp(dir));
    const std::filesystem::path root = dir;
    const auto entry = root / "music_select.luaskin";
    std::ofstream(entry) << R"(
local s=require("main_state")
local row={dst={{x=0,y=0,w=1,h=1}}}
local function cue(...)
    local result=table.pack(s.audio_play(...))
    return result.n==1 and result[1]==true
end
local function toggle(id,peer)
    return function()
        assert(cue() and cue(nil) and cue({},false))
        assert(cue("../outside") and cue("/missing",1))
        assert(cue("a\0b") and cue(string.rep("x",65536)))
        s.set_timer(id,s.timer_is_on(id) and s.timer_off_value or s.time())
        assert(cue("missing.wav",1,false))
        s.set_timer(peer,s.timer_off_value)
    end
end
local box={{x=0,y=0,w=100,h=60}}
return {type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
text={{id="title",ref=12}},
source={{id=1,path="sheet.png"}},
slider={{id="level",type=17,range=40,angle=0,src=1,x=15,y=170,w=15,h=15,act=15}},
image={{id="play",act=15},{id="first",act=toggle(10001,10002)},
{id="second",act=toggle(10002,10001)},{id="shield",act=function() end}},
destination={{id="title",dst=row.dst},{id="play",dst=box},
{id="first",dst={{x=0,y=70,w=40,h=30}}},
{id="second",dst={{x=50,y=70,w=40,h=30}}},
{id="shield",timer=10001,dst=box},{id="shield",timer=10002,dst=box},
{id="level",timer=10001,dst=box},
{id="play",timer=10001,dst={{x=0,y=40,w=10,h=20}}},
{id="ready",timer=10001,draw=function() return s.timer_elapsed_ms(10001)>=200 end,dst=box}}}
)";
    std::ofstream(root / "sheet.png") << "metadata only";
    Selection skin(entry);
    auto shields = [&] { return std::ranges::count(skin.items(), "shield", &Element::id); };
    skin.sample({.us = 1000});
    EXPECT_EQ(shields(), 0);
    EXPECT_EQ(skin.click(20, 20), 15);
    skin.click(20, 80);
    skin.sample({.us = 101000});
    ASSERT_EQ(shields(), 1);
    const auto &items = skin.items();
    const auto knob = std::ranges::find(items, "level", &Element::id);
    ASSERT_NE(knob, items.end());
    EXPECT_EQ(knob->path, root / "sheet.png");
    EXPECT_EQ(knob->sx, 15);
    EXPECT_EQ(knob->sy, 170);
    EXPECT_EQ(knob->levelId, 17);
    EXPECT_TRUE(knob->vertical);
    EXPECT_EQ(knob->y, 40);
    EXPECT_EQ(skin.click(5, 50), 15);
    settings::Editor editor(root / "settings");
    LevelDrag drag;
    ASSERT_TRUE(drag.begin(editor, {10, 50}, items, 17));
    EXPECT_TRUE(drag.move(editor, {10, 22}, items));
    EXPECT_EQ(editor.active.volume, 30);
    drag.observe(SDL_EVENT_WINDOW_FOCUS_LOST, editor);
    EXPECT_FALSE(drag.move(editor, {10, 30}, items));
    EXPECT_EQ(settings::Editor(root / "settings").active.volume, 30);
    skin.levels[0] = 30;
    EXPECT_FALSE(skin.visible("ready"));
    EXPECT_EQ(skin.click(20, 55), 10017);
    skin.sample({.us = 201000});
    EXPECT_TRUE(skin.visible("ready"));
    ASSERT_EQ(std::ranges::count(skin.items(), 17, &Element::levelId), 1);
    EXPECT_EQ(std::ranges::find(skin.items(), 17, &Element::levelId)->y, 12);
    skin.click(70, 80);
    EXPECT_EQ(std::ranges::count(skin.items(), 17, &Element::levelId), 0);
    EXPECT_EQ(shields(), 1);
    EXPECT_FALSE(skin.visible("ready"));
    EXPECT_EQ(skin.click(20, 20), 0);
    skin.click(70, 80);
    EXPECT_EQ(shields(), 0);
    EXPECT_EQ(skin.click(20, 20), 15);
    std::filesystem::remove_all(root);
}

TEST(SelectionButtons, LiveTimingIgnoresSelectionRecord) {
    char dir[] = "/tmp/live-timing-XXXXXX";
    ASSERT_TRUE(mkdtemp(dir));
    const std::filesystem::path root = dir;
    for (const auto *name : {"play7ac.luaskin", "result.luaskin"}) {
        const auto file = root / name;
        std::ofstream(file) << R"(
local s=require("main_state")
return {type=0,w=100,h=100,destination={{id="live",dst={{x=0,y=0,w=10,h=10}},
draw=function() return s.number(423)==3 and s.number(424)==5 end}}}
)";
        Selection skin(file);
        skin.record.early = 8;
        skin.record.late = 9;
        skin.sample({.us = 1000, .early = 3, .late = 5});
        EXPECT_TRUE(skin.visible("live")) << name;
    }
    std::filesystem::remove_all(root);
}
