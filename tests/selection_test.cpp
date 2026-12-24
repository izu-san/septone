#include "menu.hpp"
#include "menu_records.hpp"
#include "preview_renderer.hpp"
#include "selection.hpp"
#include "stage.hpp"
#include "window.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cairo.h>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <gtest/gtest.h>
#include <sstream>

namespace {
namespace fs = std::filesystem;

class SelectionTest : public testing::Test {
protected:
    fs::path root = fs::temp_directory_path() / "septone-XXXXXX";

    void SetUp() override {
        auto name = root.string();
        ASSERT_NE(mkdtemp(name.data()), nullptr);
        root = name;
    }

    void TearDown() override {
        fs::remove_all(root);
    }

    fs::path entry() const {
        return root / "preview.luaskin";
    }
};

TEST_F(SelectionTest, UnsortedClipFramesAndNumericAttributes) {
    for (auto name : {"play7ac.luaskin", "result.luaskin"}) {
        auto file = root / name;
        std::ofstream(file) << R"(
return {type=0,w=1920,h=1080,destination={
 {id="background",center=5.0,filter="bad",loop=-1,dst={
  {time=10,x=10,y=0,w=10,h=20},
  {time=0,x=0,clip_x=1,clip_y=2,clip_w=3,clip_h=4}}}}}
)";
        testing::internal::CaptureStderr();
        Selection skin(file);
        EXPECT_TRUE(
            testing::internal::GetCapturedStderr().contains("invalid filter for background"));
        skin.sample({.us = 5000});
        ASSERT_TRUE(skin.visible("background"));
        const auto &item = skin.items().front();
        EXPECT_EQ(item.center, 5);
        EXPECT_FALSE(item.filter);
        EXPECT_EQ(item.x, 5);
        EXPECT_EQ(item.clip.w, 3);
        skin.sample({.us = 10000});
        EXPECT_EQ(skin.items().front().clip.w, 0);
    }
}

TEST_F(SelectionTest, SpriteCellsAndSignedDigits) {
    std::ofstream(root / "sheet.png") << "metadata only";
    std::ofstream(entry()) << R"(
local box={{x=0,y=0,w=10,h=20}}
local row={dst=box}
return {type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
source={{id=1,path="sheet.png"}},
image={{id="anim",src=1,w=40,h=20,divx=2,divy=2,cycle=40,timer=21}},
imageset={{id="set",ref=42,images={"anim"}}},
value={{id="signed",ref=12,src=1,w=120,h=20,divx=12,divy=2,digit=4,space=1},
       {id="absent",ref=71,src=1,w=120,h=20,divx=12,divy=2,digit=4}},
text={{id="title",ref=12}},destination={{id="title",dst=box},
{id="set",dst=box},{id="signed",dst=box},{id="absent",dst=box}}}
)";
    Selection skin(entry());
    auto check = [&](int ms, int panel, int x, int y, int value) {
        skin.sample({.us = ms * 1000}, panel, {.mode = bms::Mode::Random, .offset = value});
        auto cell = std::ranges::find(skin.items(), "set", &Element::id);
        ASSERT_NE(cell, skin.items().end());
        EXPECT_EQ(cell->sx, x);
        EXPECT_EQ(cell->sy, y);
        EXPECT_EQ(cell->sw, 20);
        EXPECT_FALSE(skin.visible("absent"));
        std::vector<float> digits;
        for (auto &item : skin.items()) {
            if (item.id == "signed") {
                EXPECT_EQ(item.sy, value < 0 ? 10 : 0);
                EXPECT_EQ(item.x, 11 * (digits.size() + 1));
                digits.push_back(item.sx);
            }
        }
        EXPECT_EQ(digits, (std::vector<float>{110, 10, 20}));
    };
    check(15, 0, 0, 0, -12);
    check(20, 1, 0, 0, 12);
    check(29, 1, 0, 0, 12);
    check(30, 1, 20, 0, -12);
    check(50, 1, 20, 10, 12);
    check(60, 1, 0, 0, -12);
    check(70, 0, 0, 0, 12);
    check(80, 1, 0, 0, 12);
    for (int panel : {1, 2, 3}) {
        skin.sample({.us = 100000}, panel);
        std::vector<float> cells;
        for (auto &item : skin.items()) {
            if (item.id == "signed") {
                cells.push_back(item.sx);
            }
        }
        EXPECT_EQ(cells, (std::vector<float>{110, 0}));
    }
}

TEST_F(SelectionTest, SkinTrace) {
    std::ofstream(entry()) << R"(
local row={dst={{x=0,y=0,w=1,h=1}}}
local skin={type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
text={{id="title",ref=12}},destination={
{id="title",loop=-1,dst={{time=10,x=0,y=0,w=10,h=20,a=55,acc=1},{time=20,x=40,a=255}}}}}
for _,loop in ipairs({0,5,10,15}) do
 table.insert(skin.destination,{id=tostring(loop),op={2},loop=loop,
 dst={{x=0,y=0,w=10,h=20},{time=10,x=10}}})
end
return skin
)";
    Selection skin(entry());
    std::ostringstream trace;
    for (int loop : {-1, 0, 5, 10, 15}) {
        auto id = loop == -1 ? "title" : std::to_string(loop);
        for (int ms : {0, 9, 10, 11, 15, 16, 20, 21}) {
            skin.sample({.us = ms * 1000});
            trace << loop << " " << ms << " ";
            auto it = std::ranges::find(skin.items(), id, &Element::id);
            if (it == skin.items().end()) {
                trace << "hidden";
            } else {
                trace << std::lround(it->x) << " " << int(it->style.color.a);
            }
            trace << "\n";
        }
    }
    for (int type = 0; type < 4; ++type) {
        std::ofstream(entry()) << R"(
local row={dst={{x=0,y=0,w=10,h=20}}}
local value=0
return {type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
image={{id="button",act=function(n) value=n end,click=)"
                               << type << R"(}},
text={{id="title",ref=12}},destination={
{id="title",dst=row.dst,draw=function() return value==1 end},
{id="negative",dst=row.dst,draw=function() return value==-1 end},
{id="button",dst=row.dst}}}
)";
        for (int side : {0, 1}) {
            for (auto [x, y] : {std::pair{0, 0}, {5, 10}, {10, 20}, {11, 22}, {5, 0}, {0, 15}}) {
                Selection sample(entry());
                sample.click(x, y, side);
                trace << "click " << type << " " << side << " " << x << " " << y << " "
                      << (int(sample.visible("title")) - int(sample.visible("negative"))) << "\n";
            }
        }
    }
    std::ifstream expected(fs::path(REFERENCE_DIR) / "skin.txt");
    ASSERT_TRUE(expected);
    EXPECT_EQ(trace.str(), std::string(std::istreambuf_iterator<char>(expected), {}));
}

TEST_F(SelectionTest, SkinClock) {
    std::ofstream(entry()) << R"(
local s=require("main_state")
local row={dst={{x=0,y=0,w=1,h=1}}}
return {type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
text={{id="title",ref=12}},destination={
{id="title",loop=-1,dst={{time=10,x=0,y=0,w=10,h=20,a=55,acc=1},{time=20,x=40,a=255}}},
{id="wrap",op={2},loop=5,dst={{x=0,y=0,w=1,h=1},{time=10,x=10}}},
{id="zero",op={2},loop=-1,dst=row.dst},
{id="off",op={2},timer=31,dst=row.dst},
{id="state",draw=function() return s.number(101)==-2147483648 and s.number(99999)==0
 and s.event_index(42)==3 and s.timer_elapsed_ms(21)==1 end,dst=row.dst}}}
)";
    Selection skin(entry());
    EXPECT_FALSE(skin.visible("title"));
    skin.sample({.us = 0});
    EXPECT_TRUE(skin.visible("zero"));
    skin.sample({.us = 9999});
    EXPECT_FALSE(skin.visible("title"));
    EXPECT_FALSE(skin.visible("zero"));
    skin.sample({.us = 10000});
    ASSERT_TRUE(skin.visible("title"));
    EXPECT_EQ(skin.items()[1].x, 5);
    skin.sample({.us = 15000});
    EXPECT_EQ(skin.items()[0].x, 10);
    EXPECT_EQ(skin.items()[0].style.color.a, 105);
    skin.sample({.us = 20999});
    EXPECT_EQ(skin.items()[0].x, 40);
    skin.sample({.us = 21000});
    EXPECT_FALSE(skin.visible("title"));
    skin.sample({.us = 22000}, 1, {.mode = bms::Mode::Rotate});
    skin.sample({.us = 23000}, 1, {.mode = bms::Mode::Rotate});
    EXPECT_TRUE(skin.visible("state"));
    skin.sample({.us = 24000});
    EXPECT_TRUE(skin.visible("off"));
    skin.sample({.us = 25000}, 1);
    EXPECT_FALSE(skin.visible("off"));
}

TEST_F(SelectionTest, FutureTimerIsNotOff) {
    std::ofstream(entry()) << R"(
local state=require("main_state")
local row={dst={{x=0,y=0,w=1,h=1}}}
return {type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
customTimers={{id=10001,timer=function() return 2000 end}},
text={{id="title",ref=12}},destination={{id="title",dst=row.dst,draw=function()
 local delta=2000-state.time()
 return state.timer_is_on(10001) and not state.timer_is_off(10001)
    and state.timer_elapsed(10001)==-delta
    and state.timer_elapsed_ms(10001)==-(delta//1000)
end}}}
)";
    Selection skin(entry());
    for (int ahead : {1999, 1000, 999, 1, 0}) {
        skin.sample({.us = 2000 - ahead});
        EXPECT_TRUE(skin.visible("title"));
    }
}

TEST_F(SelectionTest, OrderedPanelAndAnimatedHitBounds) {
    std::ofstream(entry()) << R"(
local row={id="row",dst={{x=0,y=0,w=1,h=1}}}
local box={{x=10,y=10,w=20,h=10,angle=90},{time=10,x=30}}
return {type=5,w=100,h=100,songlist={id="list",center=0,liston={row},listoff={row}},
image={{id="panel",act=40},{id="front",act=42}},
text={{id="title",ref=12}},destination={
{id="panel",timer=21,center=1,loop=10,dst=box},
{id="list",dst=row.dst},
{id="title",dst=row.dst},
{id="front",center=1,loop=10,dst=box}}}
)";
    Selection skin(entry());
    skin.sample({.us = 0}, 1);
    skin.sample({.us = 10000}, 1);
    ASSERT_EQ(skin.items().size(), 4);
    EXPECT_EQ(skin.items()[0].id, "panel");
    EXPECT_EQ(skin.items()[1].id, "row");
    EXPECT_EQ(skin.items()[3].id, "front");
    EXPECT_EQ(skin.click(25, 25), 0);
    EXPECT_EQ(skin.click(50, 20), 42);
}

TEST_F(SelectionTest, ListDestinationsRespectTheirConditions) {
    std::ofstream(entry()) << R"(
local row={id="row",dst={{x=0,y=0,w=1,h=1}}}
return {type=5,w=100,h=100,songlist={id="list",center=0,liston={row},listoff={row}},
text={{id="title",ref=12}},destination={
{id="list",draw=function() return false end,dst=row.dst},
{id="list",timer=21,dst=row.dst},
{id="title",dst=row.dst},
{id="list",op={22},dst=row.dst}}}
)";
    Selection skin(entry());
    skin.sample({}, 0);
    ASSERT_EQ(skin.items().size(), 1);
    skin.sample({}, 1);
    ASSERT_EQ(skin.items().size(), 2);
    EXPECT_EQ(skin.items()[0].id, "row");
}

TEST_F(SelectionTest, RepeatedListDrawsEachLayerButClicksOnce) {
    std::ofstream(entry()) << R"(
local row={id="row",dst={{x=0,y=0,w=10,h=10}}}
local count=0
return {type=5,w=100,h=100,songlist={id="list",center=0,liston={row},listoff={row}},
image={{id="row",act=function() count=count+1 end}},
text={{id="title",ref=12}},destination={
{id="list",dst=row.dst},
{id="title",draw=function() return count==1 end,dst=row.dst},
{id="list",dst=row.dst}}}
)";
    Selection skin(entry());
    ASSERT_EQ(skin.items().size(), 2);
    skin.click(5, 5);
    ASSERT_EQ(skin.items().size(), 3);
    EXPECT_EQ(skin.items()[1].id, "title");
}

TEST_F(SelectionTest, ImplicitRowsStayBehindPanelButtons) {
    std::ofstream(entry()) << R"(
local row={id="row",dst={{x=0,y=0,w=10,h=10}}}
return {type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
image={{id="row",act=40},{id="button",act=42}},
text={{id="title",ref=12}},destination={
{id="title",dst=row.dst},
{id="button",timer=21,dst=row.dst}}}
)";
    Selection skin(entry());
    skin.sample({}, 1);
    ASSERT_EQ(skin.items().size(), 3);
    EXPECT_EQ(skin.items().back().id, "button");
    EXPECT_EQ(skin.click(5, 5), 42);
}

TEST_F(SelectionTest, EventBounds) {
    std::ofstream(entry()) << R"(
local s=require("main_state")
local row={dst={{x=0,y=0,w=1,h=1}}}
local count=0
return {type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
customEvents={{id=1000,action=function(n) count=count+n s.set_timer(10000,s.time()) end}},
image={{id="hit",act=1000,click=2}},text={{id="title",ref=12}},
destination={{id="title",dst=row.dst,draw=function() return count==1 end,timer=10000},
{id="hit",loop=10,dst={{x=0,y=0,w=10,h=10},{time=10,x=10}}}}}
)";
    Selection skin(entry());
    skin.sample({.us = 10000});
    skin.click(9, 10);
    EXPECT_FALSE(skin.visible("title"));
    skin.click(20, 10);
    EXPECT_TRUE(skin.visible("title"));
    skin.click(10, 0);
    EXPECT_FALSE(skin.visible("title"));
}

TEST_F(SelectionTest, DecideComposition) {
    auto file = root / "decide.json";
    std::ofstream(root / "alternative.png") << "placeholder";
    std::ofstream(file) << R"({
"type":6,"w":1920,"h":1080,"input":700,
"source":[{"id":9,"path":"alternative.png"}],
"image":[{"id":"bg","src":9},{"id":"badge","src":9}],
"text":[{"id":"name","ref":12,"size":40,"overflow":1}],
"destination":[
{"id":"bg","dst":[{"x":0,"y":0,"w":20,"h":10}]},
{"id":"name","timer":1,"dst":[{"x":10,"y":10,"w":30}]},
{"id":"badge","op":[154],"dst":[{"x":2,"y":0,"w":10,"h":20}]}]})";
    Selection skin(file);
    bms::Chart chart =
        bms::parse("#TITLE Long title\n#SUBTITLE Extra\n#BPM 120\n#00019:01\n", 0, true);
    chart.difficulty = 4;
    skin.record.details.emplace(chart, false);
    skin.sample({.us = 700000});
    ASSERT_EQ(skin.items().size(), 2u);
    EXPECT_EQ(skin.items()[0].path, root / "alternative.png");
    skin.sample({.us = 701000});
    EXPECT_FALSE(skin.visible("name"));
    skin.sample({.us = 701000, .inputStart = 701000});
    ASSERT_EQ(skin.items().size(), 3u);
    EXPECT_EQ(skin.items()[1].text, "Long title Extra");
    EXPECT_EQ(skin.items()[1].style.overflow, 1);
    EXPECT_EQ(skin.items()[2].id, "badge");
    chart.stageFile = "alternative.png";
    chart.title = "Next";
    chart.subtitle.clear();
    chart.difficulty = 2;
    skin.record.details.emplace(chart, false);
    skin.record.details->loadStage(chart, root);
    EXPECT_FALSE(skin.record.details->stage);
    skin.sample({.us = 702000, .inputStart = 701000});
    ASSERT_EQ(skin.items().size(), 2u);
    EXPECT_EQ(skin.items()[1].text, "Next");
    skin.record.details.reset();
    skin.sample({.us = 703000, .inputStart = 701000});
    EXPECT_EQ(skin.items().size(), 1u);
}

TEST_F(SelectionTest, DecideReturnAndCarry) {
    std::ofstream(entry()) << R"(
local row={dst={{x=0,y=0,w=40,h=10}}}
return {type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
text={{id="title",ref=10}},destination={{id="title",dst=row.dst,op={2}}}}
)";
    auto file = root / "tables.tsv";
    for (auto title : {"First", "Second"}) {
        auto chart = root / (std::string(title) + ".bms");
        std::ofstream(chart) << "#TITLE " << title << "\n#BPM 120\n#00019:01\n";
        std::string path;
        for (unsigned char c : chart.string()) {
            path += std::format("{:02x}", c);
        }
        std::ofstream(file, std::ios::app)
            << "Songs\t1\t" << title << "\t" << std::string(64, 'a') << "\t" << path << "\n";
    }
    auto decide = root / "decide.json";
    std::ofstream(decide) << R"({"type":6,"w":1920,"h":1080,"input":700,"scene":3000,"fadeout":500,
"text":[{"id":"title","ref":12,"size":40}],
"destination":[{"id":"title","dst":[{"x":0,"y":70,"w":200}]}]})";
    Selection menu(entry(), file);
    menu.open();
    menu.open();
    play::Flow flow;
    for (bool cancel : {true, false}) {
        menu.open();
        ASSERT_TRUE(menu.confirmed());
        auto row = *menu.confirmed();
        Selection scene(decide);
        scene.record.details.emplace(bms::source(row.path).decode(0, true), false);
        flow.begin(0);
        flow.timing = scene.timing;
        play::Snapshot s;
        flow.edge(s, settings::Key1, true, false, 0);

        for (int ms : {0, 700, 701, 1201, 1202}) {
            s.skin.us = ms * 1000;
            if (ms == 700) {
                flow.edge(s, cancel ? settings::Leave : settings::Start, true, false, 700000);
            }
            auto command = flow.advance(s, s.skin.us);
            if (ms == 1202) {
                EXPECT_EQ(command, cancel ? play::Command::Leave : play::Command::Play);
                break;
            }

            EXPECT_EQ(command, play::Command::None);
            scene.sample(s.skin);
            ASSERT_EQ(scene.items().size(), 1u);
            EXPECT_EQ(scene.items().front().text, menu.title());
        }
        if (cancel) {
            menu.resume({}, true);
            EXPECT_EQ(menu.highlighted(), row);
            menu.move(1);
            EXPECT_EQ(menu.title(), "Second");
        }
    }
    flow.begin(1202000);
    play::Snapshot loading{play::Screen::Game};
    EXPECT_EQ(flow.advance(loading, 6000000), play::Command::None);
    EXPECT_TRUE(loading.adjusting);
    EXPECT_FALSE(flow.pressed(settings::Key1));
    EXPECT_FALSE(loading.ready);
}

TEST_F(SelectionTest, DecideReload) {
    auto file = root / "decide.json";
    auto write = [&](int ms) {
        std::ofstream(file) << R"({
"scene":)" << ms << R"(,
"input":5,
"w":1920,"h":1080,"source":[{"id":1,"path":"base.png"}],
"image":[{"id":"bg","src":1}],
"destination":[{"id":"bg","center":5.0,"blend":"bad","timer":1,"loop":-1,"dst":[
{"time":0,"x":0,"y":1,"w":20,"h":10,"r":50}
// ignored frame
{"time":10,"r":150}]}]})";
    };
    std::ofstream(root / "base.png") << "placeholder";
    write(30);
    Selection first(file);
    EXPECT_EQ(first.timing.scene, 30000);
    first.sample({.us = 5000});
    EXPECT_FALSE(first.visible("bg"));
    first.sample({.us = 6000, .inputStart = 6000});
    first.sample({.us = 11000, .inputStart = 6000});
    ASSERT_TRUE(first.visible("bg"));
    EXPECT_EQ(first.items()[0].style.color.r, 100);
    Selection delayed(file);
    delayed.sample({.us = 11999, .inputStart = 6999});
    ASSERT_TRUE(delayed.visible("bg"));
    EXPECT_EQ(delayed.items()[0].style.color.r, 100);
    first.sample({.us = 17000, .inputStart = 6000});
    EXPECT_FALSE(first.visible("bg"));
    write(40);
    Selection second(file);
    EXPECT_EQ(second.timing.scene, 40000);
    auto command = [](SkinTiming timing, int64_t us) {
        play::Snapshot state{play::Screen::Decide};
        play::Flow flow;
        flow.begin(0);
        flow.timing = timing;
        flow.advance(state, us);
        return flow.advance(state, us + 1000);
    };
    EXPECT_EQ(command(first.timing, 30000), play::Command::None);
    EXPECT_EQ(command(first.timing, 31000), play::Command::Play);
    EXPECT_EQ(command(second.timing, 31000), play::Command::None);
    EXPECT_EQ(command(second.timing, 40000), play::Command::None);
    EXPECT_EQ(command(second.timing, 41000), play::Command::Play);
    fs::remove(root / "base.png");
    EXPECT_THROW({ Selection missing(file); }, std::runtime_error);
    write(-1);
    EXPECT_THROW({ Selection bad(file); }, std::runtime_error);
}

TEST_F(SelectionTest, PlayState) {
    auto file = root / "play7ac.luaskin";
    std::ofstream(file) << R"(
local s=require("main_state")
local box={{x=0,y=10,w=20,h=30}}
return {w=100,h=100,note={dst={{x=0,y=0,w=10,h=100}}},
destination={{id="background",timer=40,offsets={3,4,3},dst=box,
draw=function() return s.number(101)==4 and s.number(104)==2 and s.number(107)==80 end},
{id="songinfobar",timer=41,loop=10,dst={{x=0,y=0,w=1,h=1},{time=10,x=20}}}}}
)";
    Selection skin(file);
    EXPECT_FALSE(skin.visible("background"));
    skin.sample({.us = 12000, .ready = 0, .play = 1000, .ex = 4, .combo = 2, .gauge = 80}, 0,
                {.cover = 500, .lift = 200, .sudden = true, .lifted = true});
    ASSERT_TRUE(skin.visible("background"));
    EXPECT_EQ(skin.items()[0].y, -10);
    EXPECT_EQ(skin.items()[1].x, 20);
}

TEST_F(SelectionTest, RepeatedUnsupportedCalls) {
    std::ofstream(entry()) << R"(
local s=require("main_state")
local row={dst={{x=0,y=0,w=10,h=10}}}
return {type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
image={{id="button",act=function() s.event_exec(330) end}},text={{id="title",ref=12}},
destination={{id="title",dst=row.dst,draw=function() return s.absent() end},
{id="button",dst=row.dst}}}
)";
    testing::internal::CaptureStderr();
    Selection skin(entry());
    for (int i = 0; i < 10; ++i) {
        skin.sample({.us = i * 1000});
    }
    int action = skin.click(0, 0);
    auto log = testing::internal::GetCapturedStderr();
    EXPECT_EQ(action, 0);
    ASSERT_TRUE(log.contains("main_state.absent"));
    EXPECT_EQ(log.find("main_state.absent"), log.rfind("main_state.absent"));
}

TEST_F(SelectionTest, DiagnosticLimit) {
    std::ofstream(entry()) << R"(
local s=require("main_state")
local row={dst={{x=0,y=0,w=10,h=10}}}
return {type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
text={{id="title",ref=12}},destination={{id="title",dst=row.dst,draw=function()
  for i=1,300 do local unused=s["missing"..i] end
  return true
end}}}
)";
    testing::internal::CaptureStderr();
    Selection skin(entry());
    auto log = testing::internal::GetCapturedStderr();
    ASSERT_TRUE(log.contains("further diagnostics suppressed"));
    EXPECT_EQ(log.find("suppressed"), log.rfind("suppressed"));
    EXPECT_FALSE(log.contains("missing257"));
}

TEST_F(SelectionTest, TimerAndEventLimits) {
    std::ofstream(entry()) << R"(
local s=require("main_state")
local row={dst={{x=0,y=0,w=10,h=10}}}
local count,auto,after=0,0,0
return {type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
customTimers={{id=10001,timer=function() return 1999 end}},
customEvents={{id=1000,action=function() count=count+1 s.event_exec(1000) after=after+1 end},
{id=1001,minInterval=2,condition=function() return true end,action=function() auto=auto+1 end}},
image={{id="button",act=1000}},text={{id="title",ref=12}},
destination={{id="title",dst=row.dst,draw=function()
 return after==0 and count==16 and auto==2 and s.timer_elapsed(10001)==1 and s.timer_is_off(10000)
end},{id="future",dst=row.dst,draw=function()
 return s.timer_elapsed(10001)==-1 and s.timer_is_on(10001) and s.timer_elapsed(10000)==-1
end},{id="edge",loop=1,timer=10001,op={2},dst={{time=1,x=0,y=0,w=10,h=10}}},
{id="button",dst=row.dst}}}
)";
    Selection skin(entry());
    skin.sample({.us = 1998});
    EXPECT_TRUE(skin.visible("future"));
    EXPECT_FALSE(skin.visible("edge"));
    skin.sample({.us = 2000});
    EXPECT_TRUE(skin.visible("edge"));
    testing::internal::CaptureStderr();
    skin.click(1, 1);
    EXPECT_TRUE(testing::internal::GetCapturedStderr().contains("recursion limit"));
    EXPECT_TRUE(skin.visible("title"));
}

TEST_F(SelectionTest, Navigate) {
    std::ofstream(entry()) << R"(
local state = require("main_state")
local box = {{x=1,y=2,w=20,h=10},{x=5}}
local row = {dst=box}
return {type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
text={{id="title",ref=12}},destination={
{id="title",dst=box,op={-1},timer=11},
{id="bad",dst=box,op={"x"}},
{id="overlay",dst=box,op={2},timer=10001},
{id="dynamic",dst=box,op={2},timer=function() error("inactive") end},
{id="transparent",dst={{x=1,y=2,w=20,h=10},{a=0}},op={2}},
{id="folder",dst=box,draw=function() return state.option(1) end}}}
)";
    Selection skin(entry());
    EXPECT_TRUE(skin.visible("title"));
    EXPECT_FALSE(skin.visible("bad"));
    EXPECT_FALSE(skin.visible("overlay"));
    EXPECT_FALSE(skin.visible("dynamic"));
    EXPECT_FALSE(skin.visible("transparent"));
    EXPECT_FALSE(skin.visible("folder"));
    EXPECT_EQ(skin.items().front().text, "First Light \u671d");
    EXPECT_EQ(skin.items().front().x, 5);
    skin.move(1);
    EXPECT_EQ(skin.items().front().text, "Afterglow \u5915");
    skin.move(1);
    EXPECT_TRUE(skin.visible("folder"));
    EXPECT_FALSE(skin.visible("title"));
    skin.move(1);
    EXPECT_EQ(skin.items().front().text, "First Light \u671d");
    skin.move(-1);
    EXPECT_TRUE(skin.visible("folder"));
}

TEST_F(SelectionTest, SeparatePassesAndDefaultOptions) {
    std::ofstream(root / "mode.lua") << "return {ready=skin_config~=nil}";
    std::ofstream(root / "lines") << "one\r\n\nthree";
    std::ofstream(entry()) << R"(
local f=assert(io.open("lines"))
assert(f:read()=="one" and f:read("l")=="" and f:read()=="three" and f:read()==nil)
f:close()
local mode=require("mode")
if not skin_config then
    header_only=true
    return {property={{name="Style",item={{op=910},{op=911}}}}}
end
assert(mode.ready and not header_only and skin_config.option.Style==910)
local row={id="title",dst={{x=0,y=0,w=40,h=10}},op={910,-911}}
return {type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row,{dst={{x=0}}},5}},
text={{id="title",ref=10}},destination={row,{id="partial",op={2},dst={{time=0}}}}}
)";
    Selection skin(entry());
    EXPECT_TRUE(skin.visible("title"));
    EXPECT_FALSE(skin.visible("partial"));
}

TEST_F(SelectionTest, RestrictedFilesAndCaughtErrors) {
    fs::create_symlink("/etc/passwd", root / "link");
    std::ofstream(entry()) << R"(
assert(not io.open("link"))
assert(not io.open("/etc/passwd"))
assert(not io.open("../outside"))
assert(not io.open("preview.luaskin","r+"))
io.open("log","w"):write("ignored")
assert(not pcall(function() require("main_state").missing() end))
assert(not pcall(function() os.execute("false") end))
assert(not pcall(function() print("missing") end))
assert(not xpcall(function() coroutine.wrap(print) end, function() end))
assert(not xpcall(function() error("swallowed") end, function() end))
assert(not pcall(function() io.open("log","w"):flush() end))
error("finished")
)";
    testing::internal::CaptureStderr();
    try {
        Selection skin(entry());
        ADD_FAILURE();
    } catch (const std::exception &e) {
        EXPECT_NE(std::string(e.what()).find("finished"), std::string::npos);
    }
    auto errors = testing::internal::GetCapturedStderr();
    EXPECT_NE(errors.find("preview.luaskin"), std::string::npos);
    EXPECT_NE(errors.find("main_state.missing"), std::string::npos);
    EXPECT_NE(errors.find("os.execute"), std::string::npos);
    EXPECT_NE(errors.find("unsupported call print"), std::string::npos);
    EXPECT_NE(errors.find("coroutine.wrap"), std::string::npos);
    EXPECT_NE(errors.find("swallowed"), std::string::npos);
    EXPECT_NE(errors.find("file.flush"), std::string::npos);
    EXPECT_FALSE(fs::exists(root / "log"));
}

TEST_F(SelectionTest, RejectMissingLayout) {
    std::ofstream(entry()) << "return {type=5,w=100,h=100}";
    EXPECT_THROW({ Selection skin(entry()); }, std::runtime_error);
}

TEST_F(SelectionTest, WindowNavigation) {
    std::ofstream(entry()) << "return require('layout')";
    std::ofstream(root / "layout.lua") << R"(
local row = {id="title",dst={{x=0,y=0,w=80,h=10}}}
return {type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
text={{id="title",ref=10}},destination={row}}
)";
    Selection skin(entry());
    ASSERT_TRUE(SDL_Init(SDL_INIT_VIDEO));
    auto original = skin.title();
    for (auto exit : {SDL_SCANCODE_ESCAPE, SDL_SCANCODE_F10}) {
        SDL_Event action{};
        for (auto code : {SDL_SCANCODE_F2, SDL_SCANCODE_DOWN, exit}) {
            action.type = SDL_EVENT_KEY_DOWN;
            action.key.scancode = code;
            ASSERT_TRUE(SDL_PushEvent(&action));
        }
        action.type = SDL_EVENT_QUIT;
        ASSERT_TRUE(SDL_PushEvent(&action));
        EXPECT_EQ(run_window(&skin, nullptr, root / "profile"), 0);
        EXPECT_EQ(skin.title(), original);
        EXPECT_EQ(fs::exists(root / "profile"), exit == SDL_SCANCODE_F10);
    }
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_DOWN;
    for (auto code : {SDL_SCANCODE_F2, SDL_SCANCODE_DOWN, SDL_SCANCODE_ESCAPE}) {
        event.key.scancode = code;
        event.key.key = SDL_GetKeyFromScancode(code, SDL_KMOD_NONE, false);
        EXPECT_TRUE(SDL_PushEvent(&event));
    }
    event.key.repeat = true;
    event.key.scancode = SDL_SCANCODE_DOWN;
    event.key.key = SDLK_DOWN;
    EXPECT_TRUE(SDL_PushEvent(&event));
    event.key.repeat = false;
    event.key.scancode = SDL_SCANCODE_UP;
    event.key.key = SDLK_UP;
    EXPECT_TRUE(SDL_PushEvent(&event));
    event.type = SDL_EVENT_QUIT;
    EXPECT_TRUE(SDL_PushEvent(&event));
    EXPECT_EQ(run_window(&skin, nullptr, root / "profile"), 0);
    SDL_Quit();
    EXPECT_EQ(skin.title(), "Favorites \u661f");
}
} // namespace

// Opt in locally with the original selection entry. Never ship the fixture.
TEST(LocalSkin, PanelOptions) {
    const char *entry = std::getenv("SEPTONE_LUXE_FLAT");
    if (!entry) {
        GTEST_SKIP();
    }
    Selection skin(entry);
    // Cover each enum and assist mask, plus numeric extremes. The panel
    // clock advances past the opening animation before examining cells.
    int64_t time = 1000000;
    for (int panel = 1; panel <= 3; ++panel) {
        skin.sample({.us = time}, panel);
        time += 500000;
        for (int i = 0; i < (panel == 2 ? 128 : 12); ++i) {
            settings::LaneView v;
            v.mode = bms::Mode(i % 10);
            v.gauge = i % 6;
            v.shift = i % 5;
            v.fix = (i / 2) % 5;
            v.assist = play::Assist(i);
            v.offset = i % 3 == 0 ? -500 : i % 3 == 1 ? 0 : 500;
            v.autoTiming = i & 1;
            v.autoBga = i % 3 == 0;
            v.sudden = i & 1;
            v.lifted = i & 2;
            v.lift = v.cover = (i & 4) ? 1000 : 0;
            v.duration = i & 1 ? 1 : 10000;
            v.speed = i & 1 ? 2000 : 1;
            skin.sample({.us = time}, panel, v, i % 3 != 1);
            ASSERT_TRUE(skin.visible("chart_panel"));
            for (const auto &e : skin.items()) {
                if (e.path.empty()) {
                    continue;
                }

                ASSERT_GE(e.sx, 0);
                ASSERT_GE(e.sy, 0);
                ASSERT_TRUE(e.sw == -1 || e.sw > 0);
                ASSERT_TRUE(e.sh == -1 || e.sh > 0);
            }
            time += 16000;
        }
        skin.sample({.us = time}, 0);
        time += 500000;
    }
}

TEST_F(SelectionTest, LuxeFlatPlayOptions) {
    const char *entryPoint = std::getenv("SEPTONE_LUXE_FLAT");
    if (!entryPoint) {
        GTEST_SKIP();
    }
    Selection skin(entryPoint);
    auto file = root / "settings.conf";
    settings::Editor editor(file);
    int64_t time = 1000000;
    auto sample = [&] {
        skin.sample({.us = time}, 3, editor.active.view, editor.active.visible);
        time += 600000;
    };

    auto apply = [&](int event) {
        auto view = editor.active.view;
        bool visible = editor.active.visible;
        settings::optionEvent(view, visible, event);
        editor.remember(view, visible);
        sample();
    };
    sample();
    sample();
    for (int action : {330, 331, 341}) {
        auto button = std::ranges::find(skin.items(), action, &Element::action);
        ASSERT_NE(button, skin.items().end());
        int event = skin.click(button->x + button->w / 2, button->y + button->h / 2);
        ASSERT_EQ(event, action);
        apply(event);
    }
    apply(settings::panelEvent(3, settings::Key1));
    apply(settings::panelEvent(3, settings::Key3));
    EXPECT_TRUE(settings::Editor(file).active.view.autoTiming);
    apply(settings::panelEvent(3, settings::Key5));
    auto saved = settings::Editor(file).active.view;
    EXPECT_TRUE(saved.autoBga);
    EXPECT_FALSE(saved.autoTiming);
    EXPECT_EQ(saved.offset, -1);
    EXPECT_EQ(saved.bottom, 1);
    EXPECT_FALSE(saved.sudden);
    EXPECT_TRUE(saved.lifted);
    EXPECT_EQ(saved.cover, 200);
    EXPECT_EQ(saved.lift, 100);
}

TEST(LocalSkin, LuxeFlat) {
    const char *entry = std::getenv("SEPTONE_LUXE_FLAT");
    if (!entry) {
        GTEST_SKIP();
    }
    Selection skin(entry);
    EXPECT_TRUE(skin.visible("chart_panel"));
    auto original = skin.title();
    skin.record = {5, 123, 0};
    skin.sample({.us = 1000000});
    // The lamp predicate precedes the score callback in destination order.
    EXPECT_FALSE(skin.visible("default_playerdata_state_clear"));
    skin.sample({.us = 1016000});
    EXPECT_TRUE(skin.visible("default_playerdata_state_clear"));
    EXPECT_TRUE(skin.visible("default_playerdata_miss_count"));
    EXPECT_TRUE(skin.visible("default_playerdata_score_count"));
    auto random =
        std::ranges::find(skin.items(), "default_stateplayoption_option_random", &Element::id);
    ASSERT_NE(random, skin.items().end());
    EXPECT_EQ(std::abs(skin.click(random->x + random->w / 2, random->y + random->h / 2)), 42);
    skin.sample({.us = 0}, 1, {.mode = bms::Mode::Random});
    skin.sample({.us = 1000000}, 1, {.mode = bms::Mode::Random});
    EXPECT_TRUE(skin.visible("default_optionpanel_option_random"));
    skin.sample({.us = 1000000}, 2, {.assist = play::Assist::WidenJudgment});
    skin.sample({.us = 1300000}, 2, {.assist = play::Assist::WidenJudgment});
    EXPECT_TRUE(skin.visible("default_optionpanel_option_exjudge"));
    skin.sample({.us = 1000000}, 3, {.mode = bms::Mode::Random});
    EXPECT_FALSE(skin.visible("default_liftcover_button"));
    skin.sample({.us = 1300000}, 3, {.mode = bms::Mode::Random});
    EXPECT_TRUE(skin.visible("default_liftcover_button"));
    EXPECT_TRUE(skin.visible("default_optionpanel_duration_green"));
    auto button = std::ranges::find(skin.items(), "default_liftcover_button", &Element::id);
    ASSERT_NE(button, skin.items().end());
    EXPECT_EQ(skin.click(button->x + button->w / 2, button->y + button->h / 2), 331);
    skin.move(0);
    EXPECT_EQ(skin.title(), original);
    EXPECT_FALSE(skin.visible("default_liftcover_button"));
    {
        std::vector<uint32_t> pixels(960 * 540);
        TextRenderer text;
        std::string title;
        for (int i = 0; i < 10; ++i) {
            title += "A1+\u65e5\u304b\u306a";
        }
        int checked = 0;
        for (const auto &item : skin.items()) {
            if (item.id != "default_info_title" && !item.selected) {
                continue;
            }

            auto style = item.style;
            EXPECT_EQ(style.overflow, 1);
            auto draw = [&] {
                return text.draw(
                    title, style,
                    {pixels.data(), 960, 540, 960, 960 / skin.width(), 540 / skin.height()});
            };
            EXPECT_FLOAT_EQ(draw().width, style.box.w);
            style.overflow = 0;
            EXPECT_GT(draw().width, style.box.w);
            ++checked;
        }
        EXPECT_EQ(checked, 2);
    }
    EXPECT_FALSE(skin.visible("help_window"));
    EXPECT_FALSE(skin.visible("score_detail_window"));
    EXPECT_FALSE(skin.visible("chart_count_panel"));
    ASSERT_TRUE(SDL_Init(SDL_INIT_VIDEO));
    for (auto title : {"Afterglow \u5915", "Favorites \u661f", "First Light \u671d"}) {
        SDL_Event event{};
        event.type = SDL_EVENT_KEY_DOWN;
        for (auto key : {SDL_SCANCODE_F2, SDL_SCANCODE_DOWN, SDL_SCANCODE_ESCAPE}) {
            event.key.scancode = key;
            EXPECT_TRUE(SDL_PushEvent(&event));
        }
        event.key.scancode = SDL_SCANCODE_DOWN;
        event.key.key = SDLK_DOWN;
        EXPECT_TRUE(SDL_PushEvent(&event));
        event.type = SDL_EVENT_QUIT;
        EXPECT_TRUE(SDL_PushEvent(&event));
        EXPECT_EQ(run_window(&skin, nullptr, {}), 0);
        EXPECT_EQ(skin.title(), title);
        // Navigation starts the title animation on the live selection clock.
        skin.sample({.us = skin.frameTimeUs() + 3'000'000});
        bool folder = skin.title() == "Favorites \u661f";
        EXPECT_EQ(skin.visible("chart_panel"), !folder);
        EXPECT_EQ(skin.visible("chart_count_panel"), folder);
        bool renderedTitle = false, selectedRow = false;
        for (const auto &item : skin.items()) {
            if (item.id == "default_info_title" && item.text == title) {
                renderedTitle = true;
            }
            if (item.selected && item.text == title && !item.path.empty()) {
                selectedRow = true;
            }
        }
        EXPECT_TRUE(renderedTitle);
        EXPECT_TRUE(selectedRow);
    }
    SDL_Quit();
}

TEST_F(SelectionTest, RelativeTextStyle) {
    std::ofstream(root / "font.ttf") << "invalid";
    std::ofstream(entry()) << R"(
local row={dst={{x=20,y=10,w=80,h=20}}}
local function label(x) return {id=42,dst={{x=x,y=2,w=45,h=12,r=34,a=128}}} end
return {type=5,w=100,h=100,font={{id=1,path="font.ttf"}},
text={{id=42,ref=10,font=1,size=24,align=1,overflow=2}},
songlist={center=0,liston={row},listoff={row},text={label(1),label(2),label(3),label(4),label(5)}},
destination={label(7)}}
)";
    Selection skin(entry());
    auto style = skin.items().back().style;
    EXPECT_EQ(style.font, root / "font.ttf");
    EXPECT_EQ(style.size, 24);
    EXPECT_EQ(style.align, 1);
    EXPECT_EQ(style.overflow, 2);
    EXPECT_EQ(style.box.x, 23);
    EXPECT_EQ(style.box.y, 12);
    EXPECT_EQ(style.color.r, 34);
    EXPECT_EQ(style.color.a, 128);
    EXPECT_EQ(skin.items().front().style.box.x, 7);
    skin.move(-1);
    EXPECT_EQ(skin.items().back().style.box.x, 25);
    std::ifstream source(entry());
    std::string script((std::istreambuf_iterator<char>(source)), {});
    script.replace(script.find("size=24"), 7, "size=true");
    std::ofstream(entry()) << script;
    EXPECT_EQ(Selection(entry()).items().front().style.size, 0);
}

TEST(Text, SmallPunctuationAtHalfScale) {
    TextRenderer text;
    std::array<uint32_t, 64 * 32> pixels{};
    skin::Target target{pixels.data(), 64, 32, 64, .5, .5};
    TextStyle style{"", 36, 0, 0, {255, 255, 255, 255}, {10, 10, 90, 10}};
    for (auto label : {"A", ".", "!"}) {
        pixels.fill(0);
        text.draw(label, style, target);
        EXPECT_TRUE(std::ranges::any_of(pixels, [](auto p) { return p & 255; })) << label;
    }
}

TEST(Text, LayoutAndPixels) {
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface(
        SDL_CreateSurface(400, 100, SDL_PIXELFORMAT_XRGB8888), SDL_DestroySurface);
    ASSERT_TRUE(surface);
    TextRenderer text;
    skin::Target target{
        static_cast<uint32_t *>(surface->pixels), 400, 100, surface->pitch / 4, 1, 1};
    TextStyle style{"/missing.ttf", 32, 0, 0, {255, 0, 0, 255}, {200, 30, 50, 40}};
    auto draw = [&](std::string s = "A1+\u65e5\u304b\u306a") {
        return text.draw(s, style, target);
    };
    auto full = draw();
    if (full.boxes && !std::getenv("GITHUB_ACTIONS") &&
        !fs::exists("/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc") &&
        !fs::exists("/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc")) {
        GTEST_SKIP() << "Install Noto Sans CJK JP for mixed-script checks";
    }
    EXPECT_EQ(full.glyphs, 6);
    EXPECT_EQ(full.boxes, 0);
    EXPECT_GT(full.width, 50);
    EXPECT_EQ(full.left, 200);
    EXPECT_EQ(text.cachedGlyphs(), 6);
    int ink = 0;
    for (int y = 0; y < 100; ++y) {
        for (int x = 0; x < 400; ++x) {
            Uint8 r, g, b, a;
            ASSERT_TRUE(SDL_ReadSurfacePixel(surface.get(), x, y, &r, &g, &b, &a));
            if (r) {
                EXPECT_EQ(g + b, 0);
                EXPECT_GE(x, 200);
                EXPECT_GE(y, 28);
                EXPECT_LT(y, 73);
                ++ink;
            }
        }
    }
    EXPECT_GT(ink, 100);
    style.align = 1;
    style.overflow = 1;
    EXPECT_FLOAT_EQ(draw().left, 175);
    EXPECT_FLOAT_EQ(draw("A1+\u65e5\u304b\u306aA1+\u65e5\u304b\u306a").width, 50);
    EXPECT_EQ(text.cachedGlyphs(), 6);
    style.align = 2;
    style.overflow = 2;
    auto prefix = draw();
    EXPECT_GE(prefix.left, 150);
    EXPECT_FLOAT_EQ(prefix.left + prefix.width, 200);
    EXPECT_GT(prefix.glyphs, 0);
    EXPECT_LT(prefix.glyphs, 6);
    style.overflow = 0;
    EXPECT_EQ(draw("\U0010ffff").boxes, 1);
    EXPECT_EQ(draw("\xff").glyphs, 1);
    EXPECT_EQ(draw("A\u200b\u304b").boxes, 0);
    EXPECT_FLOAT_EQ(draw("A\u200b\u304b").width, draw("A\u304b").width);
    EXPECT_EQ(draw("\u845b\U000e0100").boxes, 0);
    EXPECT_EQ(draw("A\ufe0f").boxes, 0);
    style.box.h = 0;
    EXPECT_EQ(draw().glyphs, 0);
    style.box.h = 40;
    for (auto path : {"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
                      "/usr/share/fonts/TTF/DejaVuSans.ttf"}) {
        if (!fs::exists(path)) {
            continue;
        }

        style.font = path;
        auto count = text.cachedGlyphs();
        auto mixed = draw("A\u304b\U0010ffff");
        EXPECT_EQ(mixed.boxes, 1);
        // Only the Latin glyph needs a new raster. Kana reuses the fallback.
        EXPECT_EQ(text.cachedGlyphs(), count + 1);
        return;
    }

    ASSERT_FALSE(std::getenv("GITHUB_ACTIONS")) << "CI requires DejaVu Sans";
    GTEST_SKIP() << "Install DejaVu Sans for mixed-face checks";
}

TEST_F(SelectionTest, BrowseTables) {
    std::ofstream(entry()) << R"(
local row={dst={{x=0,y=0,w=40,h=10}}}
return {type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
text={{id="title",ref=10}},destination={{id="title",dst=row.dst,op={2}}}}
)";
    auto file = root / "tables";
    std::string path;
    for (unsigned char c : entry().string()) {
        path += std::format("{:02x}", c);
    }
    std::ofstream(file) << "Old\t0\tOne\t0123456789abcdef0123456789abcdef\t" << path
                        << "\nNew\t0\tTwo\t0123456789abcdef0123456789abcdef\t" << path
                        << "\nNew\t0\t[Missing] Three\t0123456789abcdef0123456789abcdef\t" << path
                        << "\n";
    Selection skin(entry(), file);
    EXPECT_EQ(skin.title(), "Old");
    skin.move(-1);
    skin.open();
    EXPECT_EQ(skin.title(), "0");
    skin.open();
    EXPECT_EQ(skin.title(), "Two");
    skin.move(1);
    EXPECT_TRUE(skin.visible("title"));
    EXPECT_EQ(skin.title(), "[Missing] Three");
    skin.back();
    skin.back();
    EXPECT_EQ(skin.title(), "New");
    const std::string suffix = "\t0123456789abcdef0123456789abcdef\t-";
    for (const auto &bad : std::vector<std::string>{
             "invalid", "A\tB\tC\n", "A\tB\tC" + suffix + "\r\n", "A\tB\t\xff" + suffix + "\n",
             "A\tB\t" + std::string(503, 'c') + suffix + "\n",
             "A\tB\t" + std::string(513, 'c') + suffix + "\n"}) {
        std::ofstream(file) << bad;
        EXPECT_THROW(Selection(entry(), file), std::runtime_error);
    }
}

TEST(LocalSkin, SpTables) {
    const char *entry = std::getenv("SEPTONE_LUXE_FLAT");
    const char *tables = std::getenv("SEPTONE_SP_TABLES");
    if (!entry || !tables) {
        GTEST_SKIP();
    }
    Selection skin(entry, tables);
    // Resume may start at a chart or level. Navigate to the table list without
    // touching the player's cursor and verify a full cycle from that table.
    skin.back();
    skin.back();
    const auto firstTable = skin.title();
    auto center = std::ranges::find(skin.items(), true, &Element::selected);
    ASSERT_NE(center, skin.items().end());
    ASSERT_EQ(skin.click(center->x + center->w / 2, center->y + center->h / 2), 1);
    for (int i = 0; i < 16; ++i) {
        auto table = skin.title();
        EXPECT_FALSE(skin.visible("chart_panel"));
        skin.open();
        skin.open();
        EXPECT_TRUE(skin.visible("chart_panel"));
        EXPECT_FALSE(skin.title().empty());
        skin.move(1);
        skin.back();
        skin.back();
        EXPECT_EQ(skin.title(), table);
        skin.move(1);
    }
    EXPECT_EQ(skin.title(), firstTable);
}

TEST_F(SelectionTest, ConfirmAndRestore) {
    std::ofstream(entry()) << R"(
local row={dst={{x=0,y=0,w=40,h=10}}}
return {type=5,w=100,h=100,songlist={center=0,clickable={0,1},liston={row},
    listoff={row,{dst={{x=0,y=20,w=40,h=10}}}}},
text={{id="title",ref=10}},destination={{id="title",dst=row.dst,op={2}}}}
)";
    const auto file = root / "tables.tsv";
    const auto chart = root / "example.bms";
    std::ofstream(chart) << "#TITLE Example\n";
    std::string path;
    for (unsigned char c : chart.string()) {
        constexpr char hex[] = "0123456789abcdef";
        path += hex[c / 16];
        path += hex[c % 16];
    }
    const std::string hash(64, 'a');
    const auto first = "First\t1\tOther\t" + hash + "\t-\n";
    const auto missing = "Second\t2\tAbsent\t" + std::string(32, 'b') + "\t-\n";
    const auto track = "Second\t2\tExample\t" + hash + "\t" + path + "\n";
    std::ofstream(file) << first << missing << track;
    Selection skin(entry(), file);
    skin.panel(1, {}, true);
    EXPECT_EQ(skin.click(40, 30), 0);
    skin.panel(0, {}, true);
    EXPECT_EQ(skin.click(40, 30), 1);
    EXPECT_EQ(skin.title(), "Second");
    skin.open();
    skin.open();
    skin.open();
    EXPECT_FALSE(skin.confirmed());
    EXPECT_EQ(skin.title(), "[Missing] Absent");
    EXPECT_FALSE(skin.highlighted());
    skin.move(1);
    EXPECT_EQ(skin.title(), "Example");
    skin.open();
    ASSERT_TRUE(skin.confirmed());
    EXPECT_EQ(skin.confirmed()->path, chart);
    EXPECT_EQ(skin.confirmed()->digest, hash);
    EXPECT_EQ(skin.tableLabel(), "2Second");
    skin.resume({}, true);
    ASSERT_TRUE(skin.highlighted());
    EXPECT_EQ(skin.highlighted()->path, chart);
    EXPECT_FALSE(skin.confirmed());
    EXPECT_EQ(skin.title(), "Example");
    skin.record = {5, 123, 0, 2, 1};
    skin.panel(0, {}, true);
    EXPECT_EQ(skin.record.ex, 123);
    skin.move(1);
    EXPECT_EQ(skin.record.ex, -1);
    EXPECT_EQ(skin.record.lamp, 0);
    EXPECT_EQ(skin.record.plays, 0);
    EXPECT_FALSE(skin.confirmed());
    skin.move(-1);
    skin.open();
    skin.record = {5, 123, 0, 2, 1};
    EXPECT_EQ(skin.click(1, 1, true), 2);
    skin.back();
    EXPECT_EQ(skin.record.bp, -1);
    EXPECT_EQ(skin.record.clears, 0);
    EXPECT_FALSE(skin.confirmed());
    std::ofstream(file) << track << missing << first;
    Selection restored(entry(), file);
    EXPECT_EQ(restored.title(), "Example");
    ASSERT_TRUE(restored.highlighted());
    EXPECT_EQ(restored.highlighted()->digest, hash);
    EXPECT_FALSE(restored.confirmed());
    std::ofstream(chart) << "#TITLE Edited\n";
    restored.open();
    ASSERT_TRUE(restored.confirmed());
    EXPECT_EQ(restored.confirmed()->digest, hash);
    fs::remove(chart);
    fs::create_symlink(file, chart);
    restored.open();
    EXPECT_FALSE(restored.confirmed());
    fs::remove(chart);
    restored.open();
    EXPECT_FALSE(restored.confirmed());
    restored.move(1);
    restored.save();
    EXPECT_EQ(Selection(entry(), file).title(), "[Missing] Absent");
    std::ofstream(file) << track << first;
    EXPECT_EQ(Selection(entry(), file).title(), "Example");
    std::ofstream(file) << first;
    EXPECT_EQ(Selection(entry(), file).title(), "First");
    std::ofstream(file) << track << track;
    std::ofstream(file.string() + ".cursor") << "corrupt";
    Selection duplicate(entry(), file);
    EXPECT_EQ(duplicate.title(), "Second");
    duplicate.open();
    duplicate.open();
    duplicate.move(1);
    duplicate.save();
    const auto renamed = "Second\t2\tRenamed\t" + hash + "\t" + path + "\n";
    std::ofstream(file) << track << renamed;
    EXPECT_EQ(Selection(entry(), file).title(), "Renamed");
    const auto state = file.string() + ".cursor";
    fs::remove(state);
    fs::create_directory(state);
    std::ofstream(chart) << "#TITLE Present\n";
    EXPECT_NO_THROW(duplicate.open());
    EXPECT_TRUE(duplicate.confirmed());
    EXPECT_TRUE(fs::is_directory(state));
    const auto tagged = "Second\t2\tLong\t" + hash + "\ttable:";
    std::ofstream(file) << tagged << "-\n";
    EXPECT_THROW(Selection(entry(), file), std::runtime_error);
    std::ofstream(file) << tagged << "2f" << std::string(8188, 'a') << '\n';
    EXPECT_NO_THROW(Selection(entry(), file));
    const auto prefix = "Second\t2\tLong\t" + hash + "\t2f";
    std::ofstream(file) << prefix << std::string(8188, 'a') << '\n';
    EXPECT_NO_THROW(Selection(entry(), file));
    for (const auto &bad : {std::string(8190, 'a'), std::string("a"), std::string("00")}) {
        std::ofstream(file) << prefix << bad << '\n';
        EXPECT_THROW(Selection(entry(), file), std::runtime_error);
    }
}

TEST_F(SelectionTest, ResultValuesUsePreviousBestAndCurrentScores) {
    auto file = root / "result.luaskin";
    std::ofstream(root / "sheet.png") << "geometry only";
    std::ofstream(file) << R"(
local state = require("main_state")
assert(state.number(101)==23 and state.number(177)==0)
local skin={w=1920,h=1080,source={{id=1,path="sheet.png"}},value={},destination={}}
for _,ref in ipairs({101,170,176,177}) do
  local id = tostring(ref)
  table.insert(skin.value,{id=id,ref=ref,src=1,x=5,y=10,w=110,h=12,divx=11,digit=4})
  table.insert(skin.destination,{id=id,dst={{x=20,y=100,w=10,h=12}}})
end
return skin
)";
    EXPECT_THROW(Selection(file, {}, {23, 0}, {.folderDepth = 1}), std::invalid_argument);
    Selection first(file, {}, {23, 0});
    ASSERT_EQ(first.items().size(), 12u);
    EXPECT_EQ(first.items()[7].sx, 5);
    EXPECT_FALSE(first.visible("176"));
    EXPECT_EQ(first.items()[0].x, 20);
    EXPECT_EQ(first.items()[0].sx, 105);
    EXPECT_EQ(first.items()[1].sx, 105);
    EXPECT_EQ(first.items()[2].x, 40);
    EXPECT_EQ(first.items()[2].sx, 25);
    EXPECT_EQ(first.items()[3].sx, 35);
    Selection next(file, {}, {23, 0, 0, 42});
    ASSERT_EQ(next.items().size(), 16u);
    EXPECT_EQ(next.items()[7].sx, 5);
    EXPECT_EQ(next.items()[10].sx, 45);
    next.sample({.unsaved = true});
    EXPECT_FALSE(next.visible("170"));
    EXPECT_FALSE(next.visible("176"));
    EXPECT_TRUE(next.visible("177"));
}

TEST_F(SelectionTest, ResultDrawsAllSupportedDigitDestinations) {
    auto file = root / "result.luaskin";
    std::ofstream(root / "sheet.png") << "geometry only";
    std::ofstream(file) << R"(
local function value(id,src,rows,x)
  return {id=id,ref=101,src=src,x=x or 0,y=0,w=110,h=12,divx=11,divy=rows,digit=4}
end
local rect={{x=10,y=20,w=10,h=12}}
return {w=1920,h=1080,source={{id=1,path="sheet.png"}},
value={value("missing",2,1,800),value("stack",1,2,600),
{id="ten",ref=101,src=1,x=200,y=0,w=100,h=12,divx=10,digit=4},
{id="zero",ref=101,src=1,x=400,y=0,w=110,h=12,divx=11,digit=4,zeropadding=1},
value("ex",1)},
destination={{id="missing",dst=rect},{id="stack",dst=rect},
{id="ten",dst=rect},{id="zero",dst=rect},
{id="ex",dst={{x=80,y=20,w=10,h=12}},op={1}},
{id="ex",dst=rect},{id="ex",dst={{x=90,y=20,w=10,h=12}}}}}
)";
    Selection skin(file, {}, {12, 0});
    ASSERT_EQ(skin.items().size(), 18u);
    EXPECT_EQ(skin.items()[0].sx, 700);
    EXPECT_EQ(skin.items()[3].sx, 620);
    EXPECT_EQ(skin.items()[4].sx, 210);
    EXPECT_EQ(skin.items()[10].x, 10);
    EXPECT_EQ(skin.items()[14].x, 90);
    EXPECT_EQ(skin.items()[17].sx, 20);
}

TEST_F(SelectionTest, DirectOptionClick) {
    std::ofstream(entry()) << R"(
local row={dst={{x=0,y=0,w=10,h=10}}}
return {type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
image={{id="button",act=42}},text={{id="title",ref=12}},
destination={{id="title",dst=row.dst},{id="button",dst=row.dst}}}
)";
    Selection skin(entry());
    EXPECT_EQ(skin.click(5, 5), 42);
    EXPECT_EQ(skin.click(5, 5, true), -42);
}

TEST_F(SelectionTest, WrappedBarsAndPanelText) {
    std::ofstream(entry()) << R"(
local row={id="bars",dst={{x=0,y=0,w=100,h=20}}}
return {type=5,w=100,h=100,
songlist={id="list",center=0,liston={row},listoff={row,row,row},
lamp={{id="empty",dst=row.dst},{id="failed",dst=row.dst}}},
imageset={{id="bars",images={"song","folder","table"}}},
text={{id="title",ref=12},{id="path",ref=1000},{id="target",ref=3}},
destination={{id="list",dst=row.dst},{id="title",dst=row.dst},
{id="path",dst=row.dst},{id="target",op={21},dst=row.dst}}}
)";
    auto file = root / "table";
    std::string path;
    for (unsigned char c : entry().string()) {
        path += std::format("{:02x}", c);
    }
    std::ofstream(file) << "Pack\tLevel\tOne\t0123456789abcdef0123456789abcdef\t" << path
                        << "\nPack\tLevel\tTwo\t0123456789abcdef0123456789abcdef\t" << path << "\n";
    Selection skin(entry(), file);
    EXPECT_TRUE(skin.visible("table"));
    skin.open();
    skin.open();
    skin.record.lamp = 1;
    skin.sample({.us = 1000}, 1);
    EXPECT_EQ(std::ranges::count(skin.items(), "empty", &Element::id), 1);
    EXPECT_EQ(std::ranges::count(skin.items(), "failed", &Element::id), 2);
    EXPECT_EQ(skin.items().back().text, "MAX");
    skin.sample({.us = 2000}, 0, {}, true, -1);
    EXPECT_FALSE(skin.visible("target"));
    EXPECT_FALSE(skin.visible("failed"));
    EXPECT_EQ(skin.items().back().text, "Root > Pack > Level > ");
}

TEST_F(SelectionTest, LateChartDetailsAndHistoryReset) {
    std::ofstream(entry()) << R"(
local row={id="row",dst={{x=0,y=0,w=40,h=10}}}
return {type=5,w=100,h=100,songlist={id="list",center=0,liston={row},listoff={row,row},
lamp={{id="empty",dst=row.dst},{id="failed",dst=row.dst}}},
text={{id="title",ref=10}},judgegraph={{id="graph",type=0}},
image={{id="hover"}},destination={{id="list",dst=row.dst},{id="title",dst=row.dst},
{id=-100,dst=row.dst},{id="graph",op={2},dst=row.dst},
{id="hover",mouseRect={x=1,y=72,w=9,h=9},dst=row.dst}}}
)";
    auto file = root / "songs";
    auto chart = root / "example.bms";
    std::ofstream(chart) << "#STAGEFILE cover.png\n#PLAYLEVEL 7\n#DIFFICULTY 3\n"
                         << std::ifstream(fs::path(REFERENCE_DIR) / "taps.bms").rdbuf();
    auto *cover = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 2, 2);
    auto saved = cairo_surface_write_to_png(cover, (root / "cover.png").c_str());
    cairo_surface_destroy(cover);
    ASSERT_EQ(saved, CAIRO_STATUS_SUCCESS);
    std::string encoded;
    for (unsigned char c : chart.string()) {
        encoded += std::format("{:02x}", c);
    }
    std::string digest = "02b7f1f2e07f4d9d8aec40c2b80bde7b184743b75a824b621b57425e7d163358";
    std::ofstream(file) << "Pack\tLevel\tTrack\t" << digest << "\t" << encoded << "\n"
                        << "Pack\tLevel\tAbsent\t" << std::string(64, 'b') << "\t-\n";
    Selection skin(entry(), file, {}, {.folderDepth = 2});
    MenuRecords records;
    auto poll = [&] {
        records.poll(skin.highlighted(), root / "db");
        records.updateBars(skin, root / "db");
        skin.record = records.current;
    };
    poll();
    skin.move(1);
    poll();
    EXPECT_FALSE(skin.highlighted());
    ASSERT_EQ(skin.neighbors.size(), 1);
    for (auto until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
         skin.summaries.empty() && std::chrono::steady_clock::now() < until;) {
        poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ASSERT_EQ(skin.summaries.size(), 1);
    EXPECT_EQ(skin.summaries.front().level, 7);
    EXPECT_FALSE(skin.record.details);
    EXPECT_FALSE(skin.visible("-100"));
    skin.move(-1);
    for (auto until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
         !skin.record.details && std::chrono::steady_clock::now() < until;) {
        poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ASSERT_TRUE(skin.record.details);
    auto &info = *skin.record.details;
    EXPECT_EQ(info.difficulty, 3);
    EXPECT_EQ(info.notes, 8);
    EXPECT_EQ(info.mainBpm, 120);
    EXPECT_EQ(info.seconds, 4);
    ASSERT_TRUE(info.stage);
    ASSERT_TRUE(info.distribution);
    ASSERT_TRUE(info.tempo);
    skin.pointer = SDL_FPoint{5, 77};
    skin.sample({.us = 2000000});
    EXPECT_TRUE(skin.visible("-100"));
    EXPECT_TRUE(skin.visible("hover"));
    skin.pointer.reset();
    skin.sample({.us = 2001000}, 0, {}, true, 1);
    EXPECT_FALSE(skin.visible("-100"));
    EXPECT_FALSE(skin.visible("hover"));
    EXPECT_FALSE(skin.record.details);
    records.reset();
    poll();
    EXPECT_TRUE(skin.summaries.empty());

    fs::remove(root / "cover.png");
    auto *bitmap = SDL_CreateSurface(4, 2, SDL_PIXELFORMAT_XRGB8888);
    ASSERT_NE(bitmap, nullptr);
    ASSERT_TRUE(SDL_FillSurfaceRect(bitmap, nullptr, 0xff336699));
    ASSERT_TRUE(SDL_SaveBMP(bitmap, (root / "cover.bmp").c_str()));
    SDL_DestroySurface(bitmap);
    skin.move(-1);
    for (auto until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
         !skin.record.details && std::chrono::steady_clock::now() < until;) {
        poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ASSERT_TRUE(skin.record.details && skin.record.details->stage);
    EXPECT_EQ(skin.record.details->stage->pixels.front(), 0xff336699u);
}

TEST(LocalSkin, SelectedChartDetails) {
    auto entry = std::getenv("SEPTONE_LUXE_FLAT");
    auto path = std::getenv("SEPTONE_PLAY_CHART");
    auto digest = std::getenv("SEPTONE_PLAY_DIGEST");
    if (!entry || !path || !digest) {
        GTEST_SKIP();
    }
    MenuRecords records;
    for (int i = 0; i < 3000 && !records.current.details; i++) {
        records.poll(ConfirmedChart{path, digest}, ":memory:");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ASSERT_TRUE(records.current.details);
    Selection skin(entry);
    skin.record = records.current;
    skin.sample({.us = 500000});
    skin.sample({.us = 1000000});
    EXPECT_FALSE(skin.visible("no_chart"));
    EXPECT_TRUE(skin.visible("totalnote_count"));
    EXPECT_TRUE(skin.visible("default_info_notes_graph"));
    EXPECT_EQ(skin.visible("-100"), bool(skin.record.details->stage));
    settings::Frame frame(SDL_CreateSurface(2560, 1440, SDL_PIXELFORMAT_XRGB8888),
                          SDL_DestroySurface);
    ASSERT_TRUE(frame);
    PreviewRenderer renderer(*frame);
    EXPECT_TRUE(renderer.present(skin));
}

TEST_F(SelectionTest, IndexedRowsKeepIndependentMetadata) {
    std::ofstream(entry()) << R"(
local row={id="bars",dst={{x=0,y=0,w=40,h=10}}}
local normal={id="old",dst=row.dst}
local fresh={id="fresh",dst={{x=0,y=0,w=40,h=10,b=99}}}
return {type=5,w=100,h=100,songlist={id="list",center=0,liston={row},listoff={row,row,row},
text={normal,normal,normal,fresh}},
imageset={{id="bars",images={"song","folder","table","grade","missing","command"}}},
text={{id="title",ref=10},{id="artist",ref=16},{id="old"},{id="fresh"}},
destination={{id="list",dst=row.dst},{id="title",dst=row.dst},{id="artist",dst=row.dst}}}
)";
    std::ofstream(root / "songs") << "Group\tLevel\tOne\t0123456789abcdef0123456789abcdef\t-\n"
                                     "Group\tLevel\tTwo\t0123456789abcdef0123456789abcdef\t-\n"
                                     "Table\tSolo\tSingle\t0123456789abcdef0123456789abcdef\t-\n";
    auto details = [](std::string fields) {
        return SongDetails(bms::parse("#BPM 120\n#00019:01\n" + fields, 0, true));
    };
    for (int rank = 0; rank < 5; ++rank) {
        EXPECT_EQ(details("#RANK " + std::to_string(rank) + "\n").rank, rank);
    }
    EXPECT_EQ(details("#DEFEXRANK 100\n").rank, 2);
    auto first = details("#PLAYLEVEL 3\n#ARTIST One\n");
    auto second = details("#PLAYLEVEL 9\n#ARTIST Two\n#SUBTITLE [ANOTHER]\n");
    EXPECT_EQ(second.difficulty, 4);
    Selection skin(
        entry(), root / "songs", {},
        {.catalog = {{first, true}, {second, false}, {first, false}}, .containerPaths = {"Group"}});
    EXPECT_TRUE(skin.visible("command"));
    EXPECT_TRUE(skin.visible("table"));
    skin.open();
    EXPECT_FALSE(skin.visible("command"));
    skin.open();
    ASSERT_TRUE(skin.media());
    EXPECT_EQ(skin.media()->level, 3);
    EXPECT_EQ(skin.items().back().text, "One");
    EXPECT_EQ(skin.items()[0].style.color.b, 99);
    EXPECT_EQ(skin.items()[1].style.color.b, 255);
    skin.move(1);
    ASSERT_TRUE(skin.media());
    EXPECT_EQ(skin.media()->level, 9);
    EXPECT_EQ(skin.items().back().text, "Two");
    skin.back();
    skin.back();
    skin.move(1);
    skin.open();
    skin.open();
    EXPECT_EQ(std::ranges::count(skin.items(), "Single", &Element::text), 4);
}

TEST_F(SelectionTest, PresentChartWithChangedDigestKeepsSongStyle) {
    std::ofstream(entry()) << R"(
local row={id="bars",dst={{x=0,y=0,w=40,h=10}}}
return {type=5,w=100,h=100,songlist={id="list",center=0,liston={row},listoff={row,row}},
imageset={{id="bars",images={"song","folder","table","grade","missing"}}},
text={{id="title",ref=12}},destination={{id="list",dst=row.dst},{id="title",dst=row.dst}}}
)";
    auto chart = root / "changed.bms";
    std::ofstream(chart) << "changed";
    std::string encoded;
    for (unsigned char c : chart.string()) {
        encoded += std::format("{:02x}", c);
    }
    auto file = root / "table";
    std::ofstream(file) << "Set\tLevel\tAbsent\t" << std::string(64, 'a') << "\t-\n"
                        << "Set\tLevel\tPresent\t" << std::string(64, 'b') << "\t" << encoded
                        << "\n";
    Selection skin(entry(), file, {}, {.folderDepth = 2});
    MenuRecords records;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (skin.summaries.empty() && std::chrono::steady_clock::now() < deadline) {
        records.updateBars(skin, root / "db");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ASSERT_EQ(skin.summaries.size(), 1);
    EXPECT_EQ(skin.summaries.front().level, -1);
    skin.move(0);
    EXPECT_EQ(std::ranges::count(skin.items(), "song", &Element::id), 1);
    skin.move(1);
    EXPECT_EQ(std::ranges::count(skin.items(), "song", &Element::id), 1);
    EXPECT_FALSE(skin.media());
}

TEST(Details, RejectInvalidTempoBeforeGraphGeneration) {
    auto chart = bms::parse("#BPM 120\n#00019:01\n", 0, true);
    for (double bpm : {0., -1., std::numeric_limits<double>::quiet_NaN()}) {
        chart.tempo.front().bpm = bpm;
        EXPECT_THROW(SongDetails{chart}, std::runtime_error);
    }
    chart.tempo.clear();
    EXPECT_THROW(SongDetails{chart}, std::runtime_error);
}

TEST(Details, HoldSpansSecondsAndTempoChangesAfterTheLeadIn) {
    SongDetails song(bms::load(fs::path(REFERENCE_DIR) / "frames/variation.bms", 42, true));
    EXPECT_EQ(song.seconds, 5);
    EXPECT_EQ(song.peak, 3);
    EXPECT_EQ(song.ending, 2);
    EXPECT_EQ(song.types[1], 1);
    ASSERT_TRUE(song.distribution);
    EXPECT_TRUE(std::ranges::contains(song.distribution->pixels, 0xff222288u));
}

TEST_F(SelectionTest, LevelLampDistributionWaitsForCurrentGeneration) {
    std::ofstream(entry()) << R"(
local row={id="row",dst={{x=0,y=0,w=40,h=10}}}
return {type=5,w=100,h=100,songlist={id="list",center=0,liston={row},listoff={row},
graph={id="status",dst={{x=1,y=0,w=30,h=2}}}},
source={{id=1,path="sheet.png"}},
graph={{id="status",type=-1,src=1,w=11,h=1,divx=11}},
text={{id="title",ref=12}},
destination={{id="list",dst=row.dst},{id="title",dst=row.dst}}}
)";
    auto file = root / "songs";
    auto digest = std::string(64, 'a');
    std::ofstream(file) << "Pack\tLevel\tFirst\t" << digest << "\t2f61\nPack\tLevel\tSecond\t"
                        << digest << "\t2f62\n";
    Selection skin(entry(), file, {}, {.folderDepth = 1});
    EXPECT_FALSE(skin.visible("status"));
    skin.summaries = {{{"/a", digest}, 5, 0, 0, true}};
    skin.move(0);
    EXPECT_FALSE(skin.visible("status"));
    skin.summaries = {{{"/b", digest}, 0, 0, 0, true}};
    skin.move(0);
    ASSERT_EQ(std::ranges::count(skin.items(), "status", &Element::id), 2);
    auto bar = std::ranges::find(skin.items(), "status", &Element::id);
    EXPECT_EQ(bar->sx, 5);
    EXPECT_EQ(bar->w, 15);
    skin.summaries.clear();
    ++skin.generation;
    skin.move(0);
    EXPECT_FALSE(skin.visible("status"));
}

TEST_F(SelectionTest, ScoreRateAndRankBoundaries) {
    std::ofstream(entry()) << R"(
local row={dst={{x=0,y=0,w=10,h=10}}}
local skin={type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
source={{id=1,path="sheet.png"}},text={{id="title",ref=10}},
value={},destination={{id="title",dst=row.dst}}}
for i=102,103 do
  table.insert(skin.value,{id=i,ref=i,src=1,w=100,h=10,divx=10,digit=3})
  table.insert(skin.destination,{id=i,dst=row.dst})
end
for i=200,207 do
  table.insert(skin.destination,{id="rank"..i,op={i},dst=row.dst})
end
return skin
)";
    Selection skin(entry());
    skin.trace.emplace();
    skin.record.details.emplace(bms::load(fs::path(REFERENCE_DIR) / "taps.bms", 42, true));
    auto check = [&](int score, int notes, int whole, int fraction, int rank) {
        skin.record.ex = score;
        skin.record.details->notes = notes;
        skin.move(0);
        ASSERT_EQ(skin.trace->size(), 3);
        EXPECT_EQ(skin.trace->at(1).value, std::to_string(whole));
        EXPECT_EQ(skin.trace->at(2).value, std::to_string(fraction));
        for (int i = 200; i <= 207; ++i) {
            EXPECT_EQ(skin.visible("rank" + std::to_string(i)), i == rank);
        }
    };
    check(29, 50, 29, 0, 206);
    check(14, 9, 77, 77, 201);
    check(16, 9, 88, 88, 200);
    check(4, 9, 22, 22, 206);
    check(3, 9, 16, 66, 207);
    auto blank = [](Selection &scene) {
        EXPECT_FALSE(scene.visible("102"));
        EXPECT_FALSE(scene.visible("103"));
        for (int i = 200; i <= 207; ++i) {
            EXPECT_FALSE(scene.visible("rank" + std::to_string(i)));
        }
    };
    auto details = *skin.record.details;
    skin.record.details->notes = 0;
    skin.move(0);
    blank(skin);
    auto file = root / "catalog";
    std::ofstream(file) << "Pack\tLevel\tRated\t0123456789abcdef0123456789abcdef\t-\n"
                           "Pack\tLevel\tUnplayed\t0123456789abcdef0123456789abcdef\t-\n"
                           "Pack\tLevel\tAbsent\t0123456789abcdef0123456789abcdef\t-\n";
    Selection indexed(entry(), file, {},
                      {.folderDepth = 2, .catalog = {{details, false, {.ex = 16}}, {details}, {}}});
    EXPECT_TRUE(indexed.visible("rank200"));
    EXPECT_TRUE(indexed.visible("102"));
    indexed.move(1);
    blank(indexed);
    indexed.move(1);
    blank(indexed);
}

TEST(Sprites, ClippedDiagonal) {
    // Column-coded synthetic atlas sampled by #82 on Mesa llvmpipe.
    skin::Sheet atlas(0u);
    atlas.width = 1920;
    atlas.pixels.clear();
    for (int i = 0; i < atlas.width; i++) {
        atlas.pixels.push_back(0xff000000u | i);
    }
    std::vector<uint32_t> pixels(2560 * 1440);
    skin::Target target{pixels.data(), 2560, 1440, 2560, 4. / 3, 4. / 3};
    Element image{};
    image.x = -138.49091f;
    image.y = -37.201817f;
    image.w = 2166.982f;
    image.h = 1129.8937f;
    image.sw = image.sh = -1;
    target.draw(atlas, image);
    auto col = [&](int x, int y) { return pixels[y * 2560 + x] & 65535u; };
    EXPECT_EQ(col(790, 980), 648u);
    EXPECT_EQ(col(790, 990), 647u);
    EXPECT_EQ(col(790, 1013), 648u);
    EXPECT_EQ(col(789, 990), 647u);
    EXPECT_EQ(col(791, 990), 648u);
}

TEST_F(SelectionTest, StageDispatchPreservesRepeatedLayersAndClocks) {
    for (auto entry : {"result.luaskin", "play7ac.luaskin"}) {
        auto file = root / entry;
        std::ofstream(file) << R"(
local box={{x=1,y=2,w=3,h=4}}
return {w=1920,h=1080,destination={
{id="back",dst=box},{id="front",dst=box,timer=2},
{id="back",dst=box},{id="rank",dst=box,timer=152}}}
)";
        Selection skin(file);
        skin.sample({.us = 19000, .fade = 18000});
        ASSERT_EQ(skin.items().size(), file.filename() == "result.luaskin" ? 4u : 3u);
        EXPECT_EQ(skin.items()[1].id, "front");
        skin.sample({.us = 20000});
        EXPECT_FALSE(skin.visible("front"));
        EXPECT_EQ(skin.visible("rank"), file.filename() == "result.luaskin");
    }
}

TEST_F(SelectionTest, ResultUpdatesRespectMissingHistoryAndTies) {
    auto file = root / "result.luaskin";
    std::ofstream(file) << R"(
local state=require("main_state")
local r={{x=0,y=0,w=1,h=1}}
return {w=1920,h=1080,destination={
{id="score",op={330},dst=r},{id="bp",op={332},dst=r},
{id="lamp",draw=function() return state.number(370)>state.number(371) end,dst=r},
{id="break",draw=function() return state.number(425)==1 end,dst=r}}}
)";
    Selection first(file, {}, {0, 4});
    first.sample({.lamp = 1, .counts = {0, 0, 0, 1}});
    EXPECT_TRUE(first.visible("break"));
    EXPECT_FALSE(first.visible("score"));
    EXPECT_TRUE(first.visible("bp"));
    EXPECT_TRUE(first.visible("lamp"));
    Selection tie(file, {}, {4, 0, 4, 0});
    tie.sample({.lamp = 5, .bestLamp = 5});
    EXPECT_TRUE(tie.items().empty());
    Selection improved(file, {}, {6, 0, 4, 1});
    improved.sample({.lamp = 6, .bestLamp = 5});
    EXPECT_EQ(improved.items().size(), 3u);
    improved.sample({.lamp = 6, .unsaved = true});
    EXPECT_TRUE(improved.items().empty());
}

TEST_F(SelectionTest, LaneArtAndCoverUseSkinGeometry) {
    auto file = root / "play7ac.luaskin";
    std::ofstream(root / "sheet.png") << "geometry only";
    std::ofstream(file) << R"(
return {w=1920,h=1080,source={{id=1,path="sheet.png"}},
 image={{id="cap",src=1,x=42,y=0,w=20,h=10}},
 note={id="notes",dst={{x=70,y=40,w=60,h=800}},size={17},
       note={"cap"},lnstart={"cap"},lnend={"cap"},lnbody={"cap"}},
 slider={{id="shade",src=1,w=60,h=800,type=5,range=800,angle=2}},
 destination={{id="notes"},{id="shade",dst={{x=70,y=840,w=60,h=800}}}}}
)";
    Selection scene(file);
    scene.sample({}, 0, {.cover = 500, .lift = 250, .sudden = true, .lifted = true});
    auto &items = scene.items();
    ASSERT_EQ(items.size(), 7u);
    EXPECT_EQ(items.front().id, "@notes");
    EXPECT_EQ(items[1].y, 540);
    EXPECT_EQ(items[2].h, 800);
    for (int i = 3; i < 7; ++i) {
        EXPECT_EQ(items[i].sx, 42);
        EXPECT_EQ(items[i].h, 17);
    }
}

TEST_F(SelectionTest, ResultComboAndRankUseFrozenHistory) {
    auto file = root / "result.luaskin";
    std::ofstream(file) << R"(
local state=require("main_state")
local r={{x=0,y=0,w=1,h=1}}
return {w=1920,h=1080,destination={
{id="combo",op={331},dst=r},{id="rank",op={335},dst=r},
{id="prior",op={324},dst=r},
{id="delta",draw=function() return state.number(173)==5
    and state.number(174)==6 and state.number(175)==1 end,dst=r}}}
)";
    Selection improved(file, {}, {.ex = 12, .bestEx = 8, .bestCombo = 5});
    improved.sample({.notes = 8, .maxCombo = 6});
    EXPECT_EQ(improved.items().size(), 4u);
    improved.sample({.notes = 8, .maxCombo = 6, .unsaved = true});
    EXPECT_TRUE(improved.items().empty());
    Selection tie(file, {}, {.ex = 8, .bestEx = 8, .bestCombo = 5});
    tie.sample({.notes = 8, .maxCombo = 5});
    EXPECT_FALSE(tie.visible("combo"));
    EXPECT_FALSE(tie.visible("rank"));
    EXPECT_TRUE(tie.visible("prior"));
}

TEST_F(SelectionTest, ReplayButton) {
    std::ofstream(entry()) << R"(
local row={id="row",dst={{x=0,y=0,w=10,h=10}}}
return {type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
image={{id="row"},{id="button",act=317}},
text={{id="title",ref=12}},destination={{id="title",dst=row.dst},{id="button",
    dst={{x=40,y=40,w=10,h=10}}}}}
)";
    Selection skin(entry());
    EXPECT_EQ(skin.click(45, 45), 317);
}

TEST_F(SelectionTest, ReplayResultStatus) {
    auto file = root / "result.luaskin";
    std::ofstream(file) << R"(
local r={{x=50,y=60,w=30,h=20}}
return {w=1920,h=1080,image={{id="exists",act=316}},destination={
{id="empty",op={1196},dst=r},{id="exists",op={1197},dst=r},
{id="saved",op={1198},dst=r}}}
)";
    Selection skin(file, {}, {.ex = 12});
    skin.sample({.notes = 8});
    EXPECT_TRUE(skin.visible("empty"));
    skin.sample({.notes = 8, .slots = 2});
    ASSERT_EQ(skin.items().size(), 1u);
    EXPECT_EQ(skin.items().front().action, 316);
    skin.sample({.notes = 8, .slots = 2, .saved = 2});
    ASSERT_EQ(skin.items().size(), 1u);
    EXPECT_TRUE(skin.visible("saved"));
}

TEST_F(SelectionTest, EffectiveSpeedNumbers) {
    auto file = root / "play7ac.luaskin";
    std::ofstream(file) << R"(
local state=require("main_state")
local r={{x=0,y=0,w=1,h=1}}
return {w=1920,h=1080,destination={
{id="speed",draw=function() return state.number(310)==1 and state.number(311)==60 end,dst=r},
{id="green",draw=function() return state.number(312)==444 and state.number(313)==266 end,dst=r}}}
)";
    Selection skin(file);
    skin.sample({.speed = 160, .laneDuration = 444});
    EXPECT_TRUE(skin.visible("speed"));
    EXPECT_TRUE(skin.visible("green"));
    skin.sample({.speed = 200, .laneDuration = 500});
    EXPECT_FALSE(skin.visible("speed"));
    EXPECT_FALSE(skin.visible("green"));
}

TEST_F(SelectionTest, CoverNumbers) {
    auto file = root / "play7ac.luaskin";
    std::ofstream(file) << R"(
local s=require("main_state")
local r={{x=0,y=0,w=1,h=1}}
return {w=1920,h=1080,destination={
{id="both",draw=function() return s.number(14)==800 and s.number(314)==500
    and s.number(316)==400 end,dst=r},
{id="off",draw=function() return s.number(14)==999 and s.number(314)==0
    and s.number(316)==0 end,dst=r}}}
)";
    Selection skin(file);
    settings::LaneView v{.cover = 999, .lift = 500, .lifted = true};
    skin.sample({.adjusting = true}, 0, v);
    EXPECT_TRUE(skin.visible("both"));
    v.sudden = v.lifted = false;
    skin.sample({.adjusting = true}, 0, v);
    EXPECT_TRUE(skin.visible("off"));
    skin.sample({}, 0, v);
    EXPECT_FALSE(skin.visible("off"));
}

TEST(SelectionInput, PlatterTarget) {
    using namespace settings;
    EXPECT_EQ(panelEvent(1, Scratch), 77);
    EXPECT_EQ(panelEvent(1, SecondScratch), -77);
    for (unsigned panel : {0, 2, 3}) {
        EXPECT_EQ(panelEvent(panel, Scratch), 0);
        EXPECT_EQ(panelEvent(panel, SecondScratch), 0);
    }
    EXPECT_EQ(navigation(Scratch, false), Down);
    EXPECT_EQ(navigation(SecondScratch, false), Up);
}

TEST_F(SelectionTest, OfflineRivalSelector) {
    std::ofstream(entry()) << R"(
local row={dst={{x=0,y=0,w=10,h=10}}}
local s={type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
image={{id="button",act=79,click=2},{id="network"},{id="offline"}},
text={{id="title",ref=12},{id="name",ref=1}},
destination={{id="title",dst=row.dst},{id="button",op={51},dst=row.dst},
{id="network",op={51},dst=row.dst},{id="offline",op={50},dst=row.dst},
{id="name",op={625},dst=row.dst}}}
for i=-10,10 do
  local id="label"..i
  table.insert(s.text,{id=id,ref=i==0 and 3 or i<0 and 210+i or 209+i})
  table.insert(s.destination,{id=id,op={21},timer=21,loop=300,dst={{time=300,x=0,y=0,w=10,h=10}}})
end
return s
)";
    Selection skin(entry());
    EXPECT_FALSE(skin.visible("button"));
    EXPECT_EQ(skin.click(5, 5), 0);
    skin.rivalsAvailable = true;
    skin.sample({.us = 100});
    EXPECT_TRUE(skin.visible("offline"));
    EXPECT_FALSE(skin.visible("network"));
    EXPECT_EQ(skin.click(4, 5), -79);
    EXPECT_EQ(skin.click(5, 5), 79);
    skin.rivalName = "Pulse";
    skin.sample({.us = 1000}, 1);
    EXPECT_FALSE(skin.visible("label0"));
    EXPECT_TRUE(skin.visible("name"));
    std::vector<std::string> labels{"RANK A-",  "RANK A",    "RANK A+",    "RANK AA-",  "RANK AA",
                                    "RANK AA+", "RANK AAA-", "RANK AAA",   "RANK AAA+", "RANK MAX-",
                                    "MAX",      "NEXT RANK", "RIVAL Pulse"};
    for (int i = 0; i < 13; i++) {
        skin.sample({.us = 301000 + i}, 1);
        for (int j = -10; j <= 10; j++) {
            auto it = std::ranges::find(skin.items(), "label" + std::to_string(j), &Element::id);
            ASSERT_NE(it, skin.items().end()) << i << " " << j;
            EXPECT_EQ(it->text, labels[(10 + i + j) % 13]);
        }
        skin.target.turn(1, true);
    }
    skin.sample({.us = 500000});
    EXPECT_FALSE(skin.visible("label0"));
}

TEST(SelectionInput, OrdinaryGoals) {
    ScoreTarget target{ScoreTarget::next};
    EXPECT_EQ(target.score(54), 30);
    target.best = 30;
    EXPECT_EQ(target.score(54), 32);
    EXPECT_EQ(target.score(27), 27);
    for (int best : {53, 54}) {
        target.best = best;
        EXPECT_EQ(target.score(54), 54);
    }
    target.turn(1, false);
    EXPECT_EQ(target.rank, 17);
    target.turn(-1, false);
    EXPECT_EQ(target.rank, ScoreTarget::next);
}

TEST_F(SelectionTest, DecideTarget) {
    auto file = root / "decide.json";
    std::ofstream(file) << R"({"type":6,"w":1920,"h":1080,
"text":[{"id":"goal","ref":3,"size":18}],
"destination":[{"id":"goal","dst":[{"x":0,"y":0,"w":200,"h":18}]}]})";
    Selection skin(file);
    skin.sample({.us = 1000000});
    ASSERT_FALSE(skin.items().empty());
    EXPECT_EQ(skin.items().front().text, "MAX");
    skin.target.rank = 24;
    skin.sample({.us = 1100000});
    EXPECT_EQ(skin.items().front().text, "RANK AAA");
    skin.rival = history::Match{"Pulse", 10};
    skin.sample({.us = 1200000});
    EXPECT_EQ(skin.items().front().text, "Pulse");
}

TEST_F(SelectionTest, PlayOptionCells) {
    std::ofstream(root / "sheet.png") << "metadata only";
    std::ofstream(entry()) << R"(
local box={{x=0,y=0,w=10,h=10}}
local row={dst=box}
local skin={type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
    source={{id=1,path="sheet.png"}},image={},text={{id="title",ref=12}},
    destination={{id="title",dst=box}}}
for _,ref in ipairs{42,301,302,303,304,305,306,307} do
    local count=ref==42 and 10 or 2
    local id="option"..ref
    table.insert(skin.image,{id=id,src=1,ref=ref,w=count*10,h=10,divx=count,len=count})
    table.insert(skin.destination,{id=id,dst=box})
end
return skin
)";
    Selection skin(entry());
    for (int mask = 0; mask < 128; ++mask) {
        skin.sample({.us = mask * 16000}, 2,
                    {.mode = bms::Mode(mask % 10), .assist = play::Assist(mask)});
        auto check = [&](int ref, int index) {
            auto cell =
                std::ranges::find(skin.items(), "option" + std::to_string(ref), &Element::id);
            ASSERT_NE(cell, skin.items().end());
            EXPECT_EQ(cell->sx, index * 10) << ref << " mask " << mask;
        };
        check(42, mask % 10);
        for (int bit = 0; bit < 7; ++bit) {
            check(301 + bit, (mask >> bit) & 1);
        }
    }
}
