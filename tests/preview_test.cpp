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
} // namespace
