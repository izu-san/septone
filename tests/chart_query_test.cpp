#include "chart_query.hpp"
#include "selection_window.hpp"
#include "score_saves.hpp"
#include <format>
#include <cstdlib>
#include <optional>
#include <algorithm>
#include "selection.hpp"
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>

namespace {
class QueryTest : public testing::Test {
protected:
    std::filesystem::path root;
    std::optional<std::string> original;

    void SetUp() override {
        char dir[] = "/tmp/query-XXXXXX";
        ASSERT_TRUE(mkdtemp(dir));
        root = dir;
        if (auto value = getenv("XDG_DATA_HOME")) {
            original = value;
        }
        ASSERT_EQ(setenv("XDG_DATA_HOME", dir, 1), 0);
        std::ofstream(root / "sheet.png") << "fixture";
        std::ofstream(root / "music_select.luaskin") << R"(
local box={{x=0,y=0,w=10,h=20}}
local row={dst=box}
return {type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
source={{id=1,path="sheet.png"}},
image={{id="sort",src=1,w=10,h=160,divy=8,len=8,ref=12,act=12,click=2}},
text={{id="title",ref=12},{id="query",ref=30}},destination={{id="title",dst=box},
{id="query",op={-21},dst={{x=20,y=10,w=50,h=20}}},
{id="sort",loop=100,dst={{time=100,x=0,y=0,w=10,h=20}}}}}
)";
        std::ofstream file(root / "songs");
        for (auto name : {"Zulu", "First", "Alpha"}) {
            file << "Folder\tGroup\t" << name << "\t" << std::string(32, 'a') << "\t-\n";
        }
    }

    void TearDown() override {
        if (original) {
            setenv("XDG_DATA_HOME", original->c_str(), 1);
        } else {
            unsetenv("XDG_DATA_HOME");
        }
        std::filesystem::remove_all(root);
    }
};

TEST_F(QueryTest, SearchOnlyOnChartLists) {
    Selection skin(root / "music_select.luaskin", root / "songs");
    EXPECT_EQ(skin.click(30, 15), 0);
    skin.open();
    EXPECT_EQ(skin.click(30, 15), 0);
    skin.open();
    EXPECT_EQ(skin.click(30, 15), 30);
    EXPECT_EQ(skin.click(30, 15, true), 0);
    for (auto mode : {std::ios::app, std::ios::trunc}) {
        std::ofstream(root / "songs", mode) << "Folder\tGroup\tGrade\t" << std::string(32, 'b')
                                            << "\tcourse:{\"constraint\":[],\"songs\":[]}\n";
        Selection courses(root / "music_select.luaskin", root / "songs", {}, {.folderDepth = 2});
        EXPECT_EQ(courses.click(30, 15), 0);
        EXPECT_EQ(courses.click(8, 10), 0);
    }
}

TEST_F(QueryTest, Tokens) {
    const auto q = ChartQuery::parse("#normal #scratch #noScratch  #LN #bpmchange \u661f sky",
                                     ChartQuery::Score);
    EXPECT_EQ(q.fields, (std::array<int, 5>{ChartQuery::Score, 7, 2, 1, 1}));
    EXPECT_EQ(q.text, "\u661f sky");
    EXPECT_EQ(ChartQuery::parse("#unknown #ln").text, "#unknown #ln");
    EXPECT_EQ(ChartQuery::parse("\\#ln song").text, "#ln song");
    EXPECT_EQ(ChartQuery::parse("\\\\#ln").text, "\\#ln");
    EXPECT_EQ(ChartQuery::parse("\\name").text, "\\name");
    EXPECT_EQ(ChartQuery::parse("#failed #uncleared").fields[ChartQuery::Record], 2);
    EXPECT_EQ(ChartQuery::parse("#nobpmchange").fields[ChartQuery::Tempo], 2);
}

TEST_F(QueryTest, SearchBacking) {
    std::ofstream(root / "music_select.luaskin") << R"(
local box={{x=0,y=0,w=10,h=20}}
local row={dst=box}
return {type=5,w=1920,h=1080,songlist={center=0,liston={row},listoff={row}},
image={{id="default_search_window"},{id="hover"}},
text={{id="title",ref=12},{id="default_search_search",ref=30}},destination={{id="title",dst=box},
{id="default_search_window",dst={{x=0,y=886,w=388,h=88}}},
{id="hover",mouseRect={x=0,y=0,w=350,h=50},dst={{x=18,y=905,w=350,h=50}}},
{id="default_search_search",dst={{x=82,y=919,w=326,h=24}}}}}
)";
    Selection skin(root / "music_select.luaskin", root / "songs", {}, {.folderDepth = 2});
    EXPECT_EQ(skin.click(45, 930), 30);
    skin.pointer = SDL_FPoint{45, 930};
    skin.query = std::make_unique<QueryView>();
    skin.query->text = "#unplayed #scratch #noln";
    skin.sample({.us = 500000});
    EXPECT_TRUE(skin.visible("hover"));
    auto item = std::ranges::find(skin.items(), 30, &Element::action);
    ASSERT_NE(item, skin.items().end());
    EXPECT_EQ(item->style.overflow, 1);
    EXPECT_EQ(item->style.box.w, 272);
    EXPECT_EQ(skin.click(45, 930), 30);
    EXPECT_EQ(skin.click(390, 930), 0);
    EXPECT_EQ(skin.click(380, 930), 0);
}

TEST_F(QueryTest, SortClick) {
    Selection skin(root / "music_select.luaskin", root / "songs", {}, {.folderDepth = 2});
    skin.sample({.us = 0});
    EXPECT_EQ(skin.click(8, 10), 0);
    skin.sample({.us = 500000});
    ASSERT_TRUE(skin.visible("sort"));
    EXPECT_EQ(skin.click(30, 15), 30);
    EXPECT_EQ(skin.click(8, 10), 12);
    EXPECT_EQ(skin.click(2, 10), -12);
}

ChartEntry makeEntry(const std::filesystem::path &root, std::string title, std::string metadata) {
    auto path = root / (title + ".bms");
    std::string bytes = "#TITLE " + title + "\n" + metadata + "\n#00119:01\n";
    std::ofstream(path) << bytes;
    return {title, {path, history::sha256(bytes)}};
}

TEST_F(QueryTest, CombinedAndSorted) {
    auto high = makeEntry(
        root, "Sky",
        "#BPM 180\n#PLAYLEVEL 2\n#ARTIST \u661f\u7a7a\n#00156:0101\n#00203:78\n#00311:01");
    auto low = makeEntry(root, "Day", "#BPM 100\n#PLAYLEVEL 9\n#ARTIST Test");
    auto fresh = makeEntry(root, "New", "#BPM 100\n#PLAYLEVEL 5");
    std::vector<ChartEntry> rows{high, low, fresh, {"Missing", {}}};
    auto db = root / "scores";
    auto save = [&](auto entry, bool failed) {
        scoring::Result result;
        result.lamp = failed ? scoring::Lamp::Failed : scoring::Lamp::Normal;
        if (failed) {
            result.trace.push_back({.grade = scoring::Grade(3)});
        } else {
            result.trace.push_back({.grade = scoring::Grade::Great, .ex = 1});
        }
        history::save(db, history::finish(entry.chart.digest, 42, bms::Mode::Normal,
                                          bms::layout(bms::Mode::Normal, 0), false, result,
                                          bms::ChartRules{.rank = 100, .total = 300}));
    };
    save(high, true);
    save(low, false);
    ChartQuery q;
    auto check = [&](std::vector<int> expected) {
        EXPECT_EQ(q.run(rows, {}, db).indices, expected);
    };
    q.fields = {ChartQuery::Artist};
    check({2, 1, 3, 4});
    q.fields = {ChartQuery::Length};
    check({2, 3, 1, 4});
    q.fields = {ChartQuery::Bpm};
    check({2, 3, 1, 4});
    q.fields = {ChartQuery::Level};
    check({1, 3, 2, 4});
    q.fields = {ChartQuery::Lamp};
    check({1, 2, 3, 4});
    q.fields = {ChartQuery::Score};
    check({2, 1, 3, 4});
    q.fields = {ChartQuery::Miss};
    check({2, 1, 3, 4});
    q.fields = {ChartQuery::Source, 1};
    check({3});
    q.fields = {ChartQuery::Source, 2};
    check({1});
    q.text = "\u661f";
    q.fields = {ChartQuery::Bpm, 3, 1, 1, 1};
    check({1});
    q.fields[ChartQuery::Tempo] = 2;
    check({});
    q.fields = {ChartQuery::Level, 7, 2, 2, 2};
    q.text = "tEsT";
    check({2});
    q.fields[ChartQuery::Record] = 3;
    check({});
    EXPECT_THROW(q.run(rows, {}, root), std::runtime_error);
    q.fields = {ChartQuery::Source};
    check({2});
    q.text = "SKY";
    check({1});
    q.text = "miss";
    check({4});
    std::stop_source stop;
    stop.request_stop();
    EXPECT_TRUE(q.run(rows, stop.get_token(), db).indices.empty());
}

TEST_F(QueryTest, ModalAndLaunch) {
    ASSERT_TRUE(SDL_Init(SDL_INIT_VIDEO));

    struct Cleanup {
        ~Cleanup() {
            SDL_Quit();
        }
    } cleanup;

    auto a = makeEntry(root, "Zulu", "#BPM 120");
    auto b = makeEntry(root, "Alpha", "#BPM 90");
    auto c = makeEntry(root, "\u661f", "#BPM 140");
    std::ofstream list(root / "songs");
    for (const auto &entry : {a, c, b, a}) {
        list << "Folder\tGroup\t" << entry.title << "\t" << entry.chart.digest << "\t";
        for (unsigned char byte : entry.chart.path.string()) {
            list << std::format("{:02x}", byte);
        }
        list << "\n";
    }
    list.close();
    Selection skin(root / "music_select.luaskin", root / "songs", {}, {.folderDepth = 2});
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("Test", 500, 500, 0), SDL_DestroyWindow);
    ASSERT_TRUE(window);
    std::optional<PreviewRenderer> preview(std::in_place, window.get());
    settings::Editor editor(root / "settings");
    play::ScoreSaves scores(root / "scores");
    SelectionWindow menu{scores, window.get(), &skin, nullptr, nullptr, nullptr, preview, editor};
    menu.controls.focus = {SDL_GetWindowID(window.get()), true};
    auto &search = menu.search;
    auto key = [&](SDL_Scancode code) {
        SDL_Event event{};
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.scancode = code;
        EXPECT_EQ(menu.route(event), Route::Handled);
    };
    auto wait = [&] {
        for (int i = 0; i < 1000 && search.active() && search.busy(); ++i) {
            SDL_Delay(1);
            search.poll(skin);
        }
    };
    auto apply = [&] {
        key(SDL_SCANCODE_RETURN);
        wait();
    };
    menu.controls.focus.active = false;
    key(SDL_SCANCODE_F3);
    EXPECT_FALSE(search.active());
    menu.controls.focus.active = true;
    auto click = [&](float x, float y) {
        SDL_Event event{};
        event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        event.button.windowID = menu.controls.focus.window;
        event.button.button = SDL_BUTTON_LEFT;
        event.button.x = x;
        event.button.y = y;
        EXPECT_EQ(menu.route(event), Route::Handled);
    };
    auto blur = [&] {
        SDL_Event event{};
        event.type = SDL_EVENT_WINDOW_FOCUS_LOST;
        event.window.windowID = menu.controls.focus.window;
        menu.route(event);
        EXPECT_FALSE(search.active());
        menu.controls.focus.active = true;
    };
    click(150, 400);
    ASSERT_TRUE(search.active());
    skin.sample({.us = 500000}, 1);
    search.checkVisible(skin);
    EXPECT_FALSE(search.active());
    skin.sample({.us = 600000});
    click(150, 400);
    ASSERT_TRUE(search.active());
    editor.devices.add(1, "deck", "Deck");
    editor.active.pad.guid = "deck";
    editor.active.calibrations["deck"].axis = 1;
    SDL_Event axis{};
    axis.type = SDL_EVENT_JOYSTICK_AXIS_MOTION;
    axis.jaxis.which = 1;
    axis.jaxis.timestamp = 1000000;
    EXPECT_EQ(menu.route(axis), Route::Handled);
    EXPECT_TRUE(menu.controls.settling);
    SDL_Event button{};
    button.type = SDL_EVENT_JOYSTICK_BUTTON_DOWN;
    button.jbutton.which = 1;
    EXPECT_EQ(menu.route(button), Route::Handled);
    EXPECT_TRUE(search.active());
    key(SDL_SCANCODE_ESCAPE);
    axis.jaxis.timestamp += 200000000;
    EXPECT_EQ(menu.route(axis), Route::Handled);
    EXPECT_FALSE(menu.controls.settling);
    click(150, 400);
    blur();
    skin.sample({.us = 500000});
    click(40, 450);
    wait();
    ASSERT_FALSE(search.active());
    ASSERT_TRUE(skin.query);
    EXPECT_EQ(skin.query->sort, ChartQuery::Name);
    ASSERT_TRUE(search.begin(window.get(), skin, 1));
    wait();
    ASSERT_EQ(skin.query->cache.size(), 4u);
    auto until = skin.query->reuseUntil;
    ASSERT_TRUE(search.begin(window.get(), skin, 1));
    wait();
    EXPECT_EQ(skin.query->reuseUntil, until);
    key(SDL_SCANCODE_F3);
    EXPECT_TRUE(skin.query->cache.empty());
    key(SDL_SCANCODE_DELETE);
    skin.move(3);
    key(SDL_SCANCODE_F3);
    ASSERT_TRUE(search.active());
    key(SDL_SCANCODE_RIGHT);
    key(SDL_SCANCODE_RIGHT);
    EXPECT_EQ(skin.query->sort, ChartQuery::Artist);
    key(SDL_SCANCODE_ESCAPE);
    EXPECT_EQ(skin.query->sort, ChartQuery::Name);
    key(SDL_SCANCODE_F3);
    key(SDL_SCANCODE_RIGHT);
    apply();
    ASSERT_FALSE(search.active());
    skin.open();
    EXPECT_EQ(skin.confirmed(), a.chart);
    std::ifstream cursor(root / "songs.cursor");
    std::string saved;
    std::getline(cursor, saved);
    EXPECT_TRUE(saved.ends_with("\t2"));
    skin.move(1);
    skin.open();
    EXPECT_EQ(skin.confirmed(), c.chart);
    skin.move(1);
    skin.open();
    EXPECT_EQ(skin.confirmed(), b.chart);
    key(SDL_SCANCODE_F3);
    SDL_Event edit{};
    edit.type = SDL_EVENT_TEXT_EDITING;
    edit.edit.text = "x";
    menu.route(edit);
    key(SDL_SCANCODE_RETURN);
    EXPECT_TRUE(search.active());
    EXPECT_FALSE(search.busy());
    edit.type = SDL_EVENT_TEXT_INPUT;
    edit.text.text = "\u661f";
    menu.route(edit);
    apply();
    ASSERT_FALSE(search.active());
    EXPECT_EQ(skin.highlighted(), c.chart);
    EXPECT_EQ(
        std::ranges::count_if(
            skin.items(), [](const Element &e) { return e.id == "query" && e.text == "\u661f"; }),
        1);
    key(SDL_SCANCODE_F3);
    edit.text.text = "x";
    menu.route(edit);
    apply();
    EXPECT_TRUE(skin.query->text.starts_with("No matches"));
    EXPECT_FALSE(skin.confirmed());
    key(SDL_SCANCODE_ESCAPE);
    EXPECT_EQ(skin.highlighted(), c.chart);
    skin.move(1);
    EXPECT_EQ(skin.highlighted(), c.chart);
    key(SDL_SCANCODE_F3);
    key(SDL_SCANCODE_BACKSPACE);
    EXPECT_EQ(skin.query->text, "|");
    for (int i = 0; i < 8; ++i) {
        skin.sample({.us = 500000});
        auto item = std::ranges::find(skin.items(), "sort", &Element::id);
        ASSERT_NE(item, skin.items().end());
        EXPECT_EQ(item->sy, i * 20);
        key(SDL_SCANCODE_RIGHT);
    }
    key(SDL_SCANCODE_DELETE);
    EXPECT_FALSE(search.active());
    EXPECT_FALSE(skin.visible("query"));
    skin.move(1);
    EXPECT_EQ(skin.highlighted(), b.chart);
    key(SDL_SCANCODE_F3);
    edit.text.text = "#unplayed #noscratch #noln";
    menu.route(edit);
    const auto db = root / "septone" / "history.sqlite3";
    ASSERT_EQ(history::database(), db);
    std::filesystem::create_directories(db.parent_path());
    std::ofstream(db) << "bad database";
    apply();
    EXPECT_EQ(skin.query->text, "History unavailable");
    std::filesystem::remove(db);
    apply();
    ASSERT_FALSE(search.active());
    EXPECT_EQ(skin.query->text, edit.text.text);
    std::ofstream(db) << "bad database";
    ASSERT_TRUE(search.begin(window.get(), skin, 1));
    wait();
    ASSERT_FALSE(search.active());
    EXPECT_EQ(skin.query->text, "History unavailable");
    std::filesystem::remove(db);
    key(SDL_SCANCODE_F3);
    key(SDL_SCANCODE_RETURN);
    blur();
    skin.back();
    search.poll(skin);
    EXPECT_FALSE(skin.query);
    skin.open();
    std::ofstream(root / "other.luaskin") << R"(
local box={{x=0,y=0,w=10,h=20}}
local row={dst=box}
return {type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
text={{id="title",ref=12}},destination={{id="title",dst=box}}}
)";
    Selection other(root / "other.luaskin", root / "songs");
    ASSERT_EQ(other.folderDepth(), 2);
    QueryEditor noField;
    EXPECT_FALSE(noField.begin(window.get(), other));
    EXPECT_FALSE(noField.active());
    ASSERT_TRUE(noField.begin(window.get(), other, 1));
    for (int i = 0; i < 1000 && noField.active(); ++i) {
        SDL_Delay(1);
        noField.poll(other);
    }
    EXPECT_FALSE(noField.active());
    QueryEditor transient;
    ASSERT_TRUE(transient.begin(window.get(), skin, 1));
}
}
