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
local row={dst={{x=0,y=0,w=60,h=100}}}
return {type=5,input=500,w=100,h=100,songlist={center=0,clickable={0},liston={row},listoff={row}},
image={{id="manual",act=15},{id="auto",act=16},{id="cover",act=315},
{id="option",act=330},{id="practice",act=315},{id="slot",act=317}},
text={{id="title",ref=12}},destination={{id="title",dst=row.dst},
{id="manual",dst={{x=0,y=40,w=30,h=20}}},
{id="auto",dst={{x=30,y=40,w=30,h=20}}},
{id="cover",timer=21,dst={{time=0,x=0,y=40,w=60,h=20}}},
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
    const auto course =
        "{\"constraint\":[],\"songs\":[[\"" + history::sha256(bytes) + "\",\"" + path + "\"]]}";
    std::ofstream(root / "songs") << "Table\t1\tSong\t" << history::sha256(bytes) << "\t" << path
                                  << "\nTable\t1\tGrade\t" << history::sha256(course)
                                  << "\tcourse:" << course << "\n";
    Selection skin(entry, root / "songs", {}, {.folderDepth = 2});
    ASSERT_TRUE(skin.highlighted());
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
