#include "selection.hpp"
#include "window.hpp"
#include <SDL3/SDL.h>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>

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
  void TearDown() override { fs::remove_all(root); }
  fs::path entry() const { return root / "preview.luaskin"; }
};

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
  EXPECT_EQ(skin.items().front().text, "First Light");
  EXPECT_EQ(skin.items().front().x, 5);
  skin.move(1);
  EXPECT_EQ(skin.items().front().text, "Afterglow");
  skin.move(1);
  EXPECT_TRUE(skin.visible("folder"));
  EXPECT_FALSE(skin.visible("title"));
  skin.move(1);
  EXPECT_EQ(skin.items().front().text, "First Light");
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
  SDL_Event event{};
  event.type = SDL_EVENT_KEY_DOWN;
  event.key.key = SDLK_UP;
  EXPECT_TRUE(SDL_PushEvent(&event));
  event.type = SDL_EVENT_QUIT;
  EXPECT_TRUE(SDL_PushEvent(&event));
  EXPECT_EQ(run_window(&skin), 0);
  SDL_Quit();
  EXPECT_EQ(skin.title(), "Favorites");
}
} // namespace

// Opt in locally with the original selection entry. Never ship the fixture.
TEST(LocalSkin, LuxeFlat) {
  const char *entry = std::getenv("SEPTONE_LUXE_FLAT");
  if (!entry)
    GTEST_SKIP();
  Selection skin(entry);
  EXPECT_TRUE(skin.visible("chart_panel"));
  EXPECT_FALSE(skin.visible("help_window"));
  EXPECT_FALSE(skin.visible("score_detail_window"));
  EXPECT_FALSE(skin.visible("chart_count_panel"));
  ASSERT_TRUE(SDL_Init(SDL_INIT_VIDEO));
  for (auto title : {"Afterglow", "Favorites", "First Light"}) {
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.key = SDLK_DOWN;
    EXPECT_TRUE(SDL_PushEvent(&event));
    event.type = SDL_EVENT_QUIT;
    EXPECT_TRUE(SDL_PushEvent(&event));
    EXPECT_EQ(run_window(&skin), 0);
    EXPECT_EQ(skin.title(), title);
    bool folder = skin.title() == "Favorites";
    EXPECT_EQ(skin.visible("chart_panel"), !folder);
    EXPECT_EQ(skin.visible("chart_count_panel"), folder);
    bool renderedTitle = false, selectedRow = false;
    for (const auto &item : skin.items()) {
      if (item.id == "default_info_title" && item.text == title)
        renderedTitle = true;
      if (item.selected && item.text == title && !item.path.empty())
        selectedRow = true;
    }
    EXPECT_TRUE(renderedTitle);
    EXPECT_TRUE(selectedRow);
  }
  SDL_Quit();
}
