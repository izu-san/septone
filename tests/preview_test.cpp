#include "preview_frame.hpp"
#include <lua.hpp>
#include <memory>
#include "selection.hpp"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <stdexcept>
#include <string>

namespace {
namespace fs = std::filesystem;

class Preview : public testing::Test {
protected:
    fs::path root;

    void SetUp() override {
        auto path = (fs::temp_directory_path() / "preview-XXXXXX").string();
        ASSERT_NE(mkdtemp(path.data()), nullptr);
        root = path;
    }

    void TearDown() override {
        fs::remove_all(root);
    }
};

TEST_F(Preview, PrivatePassesAndOrderedFrames) {
    std::ofstream(root / "pass.lua") << "return {configured=skin_config~=nil}";
    auto play = root / "play7ac.luaskin";
    auto result = root / "courseResult.luaskin";
    std::ofstream(play) << R"(
assert(not host and not resolve and not emit and not package.loaded)
assert(not pcall(require,"preview.widgets"))
assert(not math.marker)
math.marker=true
local pass=require("pass")
assert(pass==require("pass") and pass.configured==(skin_config~=nil))
if not skin_config then return {} end
local state=require("main_state")
local last
return {w=100,h=100,customTimers={{id=10000,timer=function()
    last=state.time()
    return last
end}}, destination={{id="first",draw=function()
    return last==state.time() and state.timer(10000)==last
end,dst={{x=0,y=0,w=1,h=1}}},{id="second",dst={{x=0,y=0,w=1,h=1}}}}}
)";
    fs::copy_file(play, result);
    Selection first(play), second(result);
    for (auto *skin : {&first, &second, &first}) {
        skin->sample({.us = skin == &second ? 9000 : 3000});
        ASSERT_EQ(skin->items().size(), 2u);
        EXPECT_EQ(skin->items()[0].id, "first");
        EXPECT_EQ(skin->items()[1].id, "second");
    }
}

TEST_F(Preview, SkinErrorLocations) {
    auto entry = root / "result.luaskin";
    std::ofstream(entry) << "local nested = require('nested')";
    for (auto line : {"error('failed')", "local x = )", "print('unsupported')"}) {
        std::ofstream(root / "nested.lua") << "\n" << line;
        try {
            Selection skin(entry);
            FAIL();
        } catch (const std::runtime_error &error) {
            EXPECT_TRUE(std::string(error.what()).contains("nested.lua:2:")) << error.what();
        }
    }
}

TEST_F(Preview, ProfileChecksHeaderBeforeConfiguredPass) {
    auto path = root / "play7ac.luaskin";
    for (auto field : {"", "type=5", "type='7'", "type=7"}) {
        std::ofstream(path) << "if skin_config then return {w=100,h=100,destination={}} end\n"
                            << "return {" << field << "}";
        auto load = [&] { return Selection(path, {}, {}, {.scene = 7, .validateHeader = true}); };
        if (std::string(field) == "type=7") {
            EXPECT_NO_THROW(load());
        } else {
            EXPECT_THROW(load(), std::runtime_error);
        }
    }
}

TEST_F(Preview, RejectUnknownSceneBeforeSkinCode) {
    auto path = root / "broken.luaskin";
    std::ofstream(path) << "error('entry executed')";
    for (int id : {-2, -1, 1, 8, 16, 999}) {
        try {
            Selection skin(path, {}, {}, {.scene = id});
            FAIL();
        } catch (const std::exception &error) {
            std::string message = error.what();
            EXPECT_TRUE(message.contains("broken.luaskin"));
            EXPECT_TRUE(message.contains("unknown scene " + std::to_string(id))) << message;
            EXPECT_TRUE(message.contains("0, 5, 6, 7, 15"));
        }
    }
}

TEST_F(Preview, ExplicitSceneOverridesPathAndValidationIsIndependent) {
    auto path = root / "result.luaskin";
    for (int id : {0, 6, 7, 15}) {
        std::ofstream(path) << "local kind=" << id << R"(
local state=require("main_state")
return {type=kind,w=100,h=100,destination={{id="probe",dst={{x=0.5,y=0,w=1,h=1}},
    draw=function()
        return state.timer_is_on(150)==(kind==7 or kind==15)
            and (state.timer(1)==1000)==(kind==6)
    end}}}
)";
        Selection skin(path, {}, {}, {.scene = id, .validateHeader = true});
        skin.sample({.us = 2000, .inputStart = 1000});
        ASSERT_EQ(skin.items().size(), 1u) << id;
        EXPECT_EQ(skin.items()[0].x, id == 0 ? 0.f : 0.5f);
    }
    std::ofstream(path) << "return {w=100,h=100,\n"
                           "destination={{id=1,dst={{x=0,y=0,w=1,h=1}}}}}";
    EXPECT_NO_THROW(Selection(path, {}, {}, {.scene = 6}));
    EXPECT_THROW(Selection(path, {}, {}, {.scene = 5}), std::runtime_error);

    path = root / "decide.json";
    std::ofstream(path) << R"({"w":100,"h":100,
"destination":[{"id":1,"dst":[{"x":0,"y":0,"w":1,"h":1}]}]})";
    EXPECT_NO_THROW(Selection(path, {}, {}, {.scene = std::nullopt}));
    EXPECT_THROW(Selection(path, {}, {}, {.validateHeader = true}), std::runtime_error);
    EXPECT_THROW(Selection(path, {}, {}, {.scene = 5}), std::runtime_error);
    std::ofstream(path) << R"({"type":6,"w":100,"h":100,
"destination":[{"id":1,"dst":[{"x":0,"y":0,"w":1,"h":1}]}]})";
    EXPECT_NO_THROW(Selection(path, {}, {}, {.scene = 6, .validateHeader = true}));
    EXPECT_THROW(Selection(path, {}, {}, {.scene = 7, .validateHeader = true}), std::runtime_error);
}

TEST_F(Preview, HostDiagnosticIdentifiesModuleAndLine) {
    auto path = root / "decide.json";
    std::ofstream(path) << R"({"w":1 "h":2})";
    try {
        Selection skin(path);
        FAIL();
    } catch (const std::runtime_error &error) {
        EXPECT_TRUE(std::string(error.what())
                        .starts_with("preview/configuration.lua:55: expected Decide separator"))
            << error.what();
    }
}

TEST_F(Preview, ResultFieldsAndCommands) {
    auto file = root / "result.luaskin";
    std::ofstream(file) << R"(
local box={{x=11,y=12,w=13,h=14,r=20.75,g=30.5,b=40.25,a=50}}
return {w=640,h=480,input=1,scene=2,fadeout=3,loadstart=4,loadend=5,
 playstart=6,close=7,finishmargin=8,
 timingdistributiongraph={{id=1,graphColor="ffaa00"}},
 judgegraph={{id=2,type=2,delay=321,orderReverse=1}},
 gaugegraph={{id=3,color={"foo","bar"}}},
 destination={{id=1,dst=box},{id=2,dst=box},{id=3,dst=box}}}
)";
    Selection skin(file);
    EXPECT_EQ(skin.width(), 640);
    EXPECT_EQ(skin.height(), 480);
    EXPECT_EQ(skin.title(), "result.luaskin");
    EXPECT_FALSE(skin.folder());
    EXPECT_FALSE(skin.confirmed());
    EXPECT_EQ(skin.timing.input, 1000);
    EXPECT_EQ(skin.timing.scene, 2000);
    EXPECT_EQ(skin.timing.fade, 3000);
    EXPECT_EQ(skin.timing.load, 9000);
    EXPECT_EQ(skin.timing.play, 6000);
    EXPECT_EQ(skin.timing.close, 7000);
    EXPECT_EQ(skin.timing.margin, 8000);

    const auto &items = skin.items();
    ASSERT_EQ(items.size(), 3u);
    EXPECT_EQ(items[0].kind, ElementKind::Timing);
    EXPECT_EQ(items[1].kind, ElementKind::Distribution);
    EXPECT_EQ(items[2].kind, ElementKind::GaugeGraph);
    EXPECT_TRUE(items[0].text.empty());
    EXPECT_TRUE(items[1].graphColors.empty());
    EXPECT_EQ(items[2].delayMs, 0);
    EXPECT_EQ(items[0].id, "@timing");
    EXPECT_EQ(items[0].graphColors, "ffaa00");
    EXPECT_EQ(items[0].x, 11);
    EXPECT_EQ(items[0].y, 12);
    EXPECT_EQ(items[0].w, 13);
    EXPECT_EQ(items[0].h, 14);
    EXPECT_EQ(items[0].tint.r, 21);
    ASSERT_TRUE(items[0].vertex);
    EXPECT_EQ(items[0].vertex->r, 20);
    EXPECT_EQ(items[1].id, "@distribution");
    EXPECT_EQ(items[1].distributionType, 2);
    EXPECT_EQ(items[1].delayMs, 321);
    EXPECT_TRUE(items[1].reverse);
    EXPECT_EQ(items[2].id, "@gaugegraph");
    EXPECT_EQ(items[2].graphColors, "foo,bar");
}

TEST_F(Preview, RejectMalformedFrameBeforePublication) {
    auto file = root / "result.luaskin";
    std::ofstream(file) << R"(
local skin={w=100,h=200,loadstart=2147483647,loadend=2147483647}
local calls=0
skin.destination={{id="ok",draw=function()
    calls=calls+1
    if calls>1 then skin.h={} end
    return calls==1
end,dst={{x=1,y=2,w=3,h=4}}}}
return skin
)";
    Selection skin(file);
    EXPECT_EQ(skin.timing.load, 4294967294000LL);
    try {
        skin.move(1);
        FAIL();
    } catch (const std::runtime_error &error) {
        EXPECT_TRUE(std::string(error.what()).contains("height")) << error.what();
    }
    EXPECT_EQ(skin.height(), 200);
    EXPECT_TRUE(skin.visible("ok"));
}

TEST(PreviewFrame, ValidateNamedSceneFields) {
    std::unique_ptr<lua_State, decltype(&lua_close)> vm(luaL_newstate(), lua_close);
    auto *L = vm.get();
    ASSERT_NE(L, nullptr);
    luaL_openlibs(L);
    auto check = [&](const char *change, const char *error) {
        SCOPED_TRACE(change);
        std::string source = R"(
local f={width=1,height=65536,title="",depth=0,directory=false,event=-1,
         rowDigest="missing",neighbors={}}
for i=1,128 do f.neighbors[i]="item" end
)";
        lua_pushcfunction(L, [](lua_State *state) {
            auto frame = skins::readFrame(state, true);
            lua_pushinteger(state, frame.neighborCount);
            return 1;
        });
        ASSERT_EQ(luaL_dostring(L, (source + change + "\nreturn f").c_str()), LUA_OK);
        auto status = lua_pcall(L, 1, 1, 0);
        if (error) {
            ASSERT_NE(status, LUA_OK);
            EXPECT_TRUE(std::string(lua_tostring(L, -1)).contains(error)) << lua_tostring(L, -1);
        } else {
            ASSERT_EQ(status, LUA_OK);
            EXPECT_EQ(lua_tointeger(L, -1), 128);
        }
        lua_pop(L, 1);
    };
    check("", nullptr);
    check("f.width='1'", "width");
    check("f.height=0/0", "height");
    check("f.height=1/0", "height");
    check("f.title=123", "title");
    check("f.event=0.5", "event");
    check("f.directory=0", "directory");
    check("f.depth=3", "depth");
    check("f.course=false", "course");
    check("f.ordnal=1", "ordnal");
    check("f.scene=1", "scene");
    check("f.selectedPath='x'", "selectedDigest");
    check("f.rowPath='x' f.rowDigest=nil", "rowDigest");
    check("f.neighbors[1]=nil f.neighbors[2]=nil", "neighbors");
    check("f.neighbors[128]=nil", "neighbors");
    check("f.neighbors[129]='x' f.neighbors[130]='y'", "neighbors");
    check("f.neighbors[4]=1", "neighbors");
    check("f.neighbors=false", "neighbors");
    check("f.cursor=7", "cursor");
    check("f.title=nil setmetatable(f,{__index={title='bad'}})", "title");
}

TEST_F(Preview, RejectInvalidPayloadAfterPartialEmission) {
    auto file = root / "result.luaskin";
    std::ofstream(file) << R"(
local box={{x=11,y=12,w=13,h=14}}
local graph={id="plot",delay=500}
local calls=0
return {w=640,h=480,judgegraph={graph},destination={
    {id="label-with-an-allocated-name",dst=box,draw=function()
        calls=calls+1
        if calls>1 then graph.delay={} end
        return true
    end},
    {id="plot",dst=box}
}}
)";
    Selection skin(file);
    try {
        skin.move(1);
        FAIL();
    } catch (const std::runtime_error &error) {
        EXPECT_TRUE(std::string(error.what()).contains("delayMs")) << error.what();
    }
    ASSERT_EQ(skin.items().size(), 2u);
    EXPECT_EQ(skin.items().back().delayMs, 500);
}

TEST(PreviewFrame, StageSchema) {
    std::unique_ptr<lua_State, decltype(&lua_close)> vm(luaL_newstate(), lua_close);
    auto *L = vm.get();
    ASSERT_NE(L, nullptr);
    auto check = [&](const char *change, const char *error) {
        SCOPED_TRACE(change);
        std::string source = R"(
local f={width=1,height=1,title="",input=2147483647000,scene=0,fade=0,
         load=4294967294000,play=0,close=0,margin=0}
)";
        lua_pushcfunction(L, [](lua_State *state) {
            skins::readFrame(state, false);
            return 0;
        });
        ASSERT_EQ(luaL_dostring(L, (source + change + "\nreturn f").c_str()), LUA_OK);
        auto status = lua_pcall(L, 1, 0, 0);
        if (!error) {
            EXPECT_EQ(status, LUA_OK);
            return;
        }
        ASSERT_NE(status, LUA_OK);
        EXPECT_TRUE(std::string(lua_tostring(L, -1)).contains(error)) << lua_tostring(L, -1);
        lua_pop(L, 1);
    };
    check("", nullptr);
    check("f.input=2147483647001", "input");
    check("f.load=4294967294001", "load");
    check("f.fade=-1", "fade");
    check("f.play=0.5", "play");
    check("f.margin=nil", "margin");
    check("f.directory=false", "directory");
}

TEST(PreviewFrame, ReusedElementRecord) {
    std::vector<Element> items;
    std::unique_ptr<lua_State, decltype(&lua_close)> vm(luaL_newstate(), lua_close);
    auto *L = vm.get();
    ASSERT_NE(L, nullptr);
    lua_pushlightuserdata(L, &items);
    lua_pushcclosure(
        L,
        [](lua_State *state) {
            auto *out =
                static_cast<std::vector<Element> *>(lua_touserdata(state, lua_upvalueindex(1)));
            return skins::emitElement(state, *out);
        },
        1);
    lua_setglobal(L, "emit");
    ASSERT_EQ(luaL_dostring(L, R"(
r={kind="slider",id="test",text="",path="",x=1,y=2,w=3,h=4,sx=5,sy=6,sw=7,sh=8,
   selected=false,fit=false,levelId=0,action=17,transformed=false,clipped=false,
   r=1,g=2,b=3,a=4,styled=false,separateBox=false,relative=false,
   sliderRange=91,sliderPosition=0.75,distributionType=2,delayMs=100,reverse=1}
emit(r)
r.kind="drawable" emit(r)
r.kind="distribution" emit(r)
r.kind="density" emit(r)
r.kind="tempo" emit(r)
r.kind="emptyDensity" emit(r)
)"),
              LUA_OK);
    ASSERT_EQ(items.size(), 6u);
    EXPECT_EQ(items[0].sliderRange, 91);
    EXPECT_EQ(items[0].sliderPosition, .75);
    EXPECT_EQ(items[0].action, 17);
    EXPECT_EQ(items[1].sliderRange, 0);
    EXPECT_EQ(items[1].distributionType, 0);
    EXPECT_EQ(items[2].sliderPosition, 0);
    EXPECT_EQ(items[2].distributionType, 2);
    EXPECT_EQ(items[3].kind, ElementKind::Density);
    EXPECT_EQ(items[4].kind, ElementKind::Tempo);
    EXPECT_EQ(items[5].kind, ElementKind::EmptyDensity);

    auto reject = [&](const char *script, const char *field) {
        SCOPED_TRACE(script);
        ASSERT_NE(luaL_dostring(L, script), LUA_OK);
        EXPECT_TRUE(std::string(lua_tostring(L, -1)).contains(field)) << lua_tostring(L, -1);
        lua_pop(L, 1);
    };
    reject("r.kind='other' emit(r)", "kind");
    reject("r.kind='drawable' r.action=nil emit(r)", "action");
    reject("r.action={} emit(r)", "action");
    reject("r.kind='distribution' r.action=0 r.distributionType=nil emit(r)", "distributionType");
    reject("r.distributionType={} emit(r)", "distributionType");
}

TEST_F(Preview, NormalizeExternalElementIntegers) {
    auto file = root / "result.luaskin";
    std::ofstream(file) << R"(
local box={{x=1,y=2,w=3,h=4}}
return {w=100,h=200,judgegraph={{id=1,type="2"},{id=2,type="bad"}},
        image={{id=1,act="12"},{id=2,act={}}},
        destination={{id=1,dst=box},{id=2,dst=box}}}
)";
    Selection skin(file);
    ASSERT_EQ(skin.items().size(), 2u);
    EXPECT_EQ(skin.items()[0].distributionType, 2);
    EXPECT_EQ(skin.items()[0].action, 12);
    EXPECT_EQ(skin.items()[1].distributionType, 0);
    EXPECT_EQ(skin.items()[1].action, 0);
}
} // namespace
