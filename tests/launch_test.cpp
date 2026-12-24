#include "launch.hpp"
#include "selection.hpp"
#include "prism.hpp"
#include <fstream>
#include <gtest/gtest.h>

namespace {
namespace fs = std::filesystem;

struct Launch : testing::Test {
    char folder[40] = "/tmp/septone-launch-XXXXXX";
    fs::path dir, file;

    void SetUp() override {
        ASSERT_NE(mkdtemp(folder), nullptr);
        dir = folder;
        file = dir / "config/launch.conf";
    }

    launch::Paths paths{"/日本 語", "/table", "/root"};

    void TearDown() override {
        if (!dir.empty())
            fs::remove_all(dir);
    }
};

TEST_F(Launch, FirstRestartAndConcurrentEdit) {
    auto first = launch::read(file);
    ASSERT_FALSE(first);
    launch::save(file, first, paths);
    EXPECT_EQ(launch::read(file), paths);
    EXPECT_THROW(launch::save(file, first, paths), std::exception);
    std::ofstream(file) << "foreign";
    EXPECT_THROW(launch::save(file, paths, paths), std::exception);
    EXPECT_EQ(fs::file_size(file), 7u);
    EXPECT_EQ(std::distance(fs::directory_iterator(file.parent_path()),
                            fs::directory_iterator()),
              1);
}

TEST_F(Launch, RejectMalformed) {
    fs::create_directories(file.parent_path());
    for (std::string data : {"a\n/b\n/c\n", "/a\n/b\n/c", "/a\n/b\n/c\n\n",
                             "/a\r\n/b\n/c\n", "/a\xff\n/b\n/c\n"}) {
        std::ofstream(file) << data;
        EXPECT_THROW(launch::read(file), std::exception);
    }
    fs::remove(file);
    fs::create_symlink("missing", file);
    EXPECT_THROW(launch::read(file), std::exception);
}

TEST_F(Launch, EveryStageRequired) {
    paths = {dir / "select", dir / "tables", dir};
    std::ofstream(paths[0]) << "entry";
    std::ofstream(paths[1]) << "snapshot";
    for (auto entry : launch::stages) {
        EXPECT_TRUE(launch::missing(paths).contains(entry));
        fs::create_directories((dir / entry).parent_path());
        std::ofstream(dir / entry) << "stage";
    }
    EXPECT_TRUE(launch::missing(paths).empty());
    fs::remove(paths[1]);
    EXPECT_FALSE(launch::missing(paths).empty());
}
}

TEST(LaunchInput, EditAndRelease) {
    launch::Setup setup;
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_UP;
    event.key.scancode = SDL_SCANCODE_RETURN;
    using enum launch::Action;
    EXPECT_EQ(setup.handle(event), Wait);
    event.type = SDL_EVENT_KEY_DOWN;
    EXPECT_EQ(setup.handle(event), Wait);
    event.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    EXPECT_EQ(setup.handle(event), Wait);
    event.type = SDL_EVENT_KEY_UP;
    EXPECT_EQ(setup.handle(event), Wait);
    event.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
    setup.handle(event);
    event.type = SDL_EVENT_KEY_DOWN;
    EXPECT_EQ(setup.handle(event), Wait);
    event.key.repeat = true;
    EXPECT_EQ(setup.handle(event), Wait);
    event.key.repeat = false;
    event.type = SDL_EVENT_KEY_UP;
    EXPECT_EQ(setup.handle(event), Submit);
    EXPECT_EQ(setup.handle(event), Wait);
    event.type = SDL_EVENT_TEXT_INPUT;
    event.text.text = "/曲";
    setup.handle(event);
    EXPECT_EQ(setup.paths[0], "/曲");
    event = {};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.scancode = SDL_SCANCODE_BACKSPACE;
    setup.handle(event);
    EXPECT_EQ(setup.paths[0], "/");
    event.key.scancode = SDL_SCANCODE_ESCAPE;
    EXPECT_EQ(setup.handle(event), Cancel);
}

TEST_F(Launch, BrokenAssetsNeverCommitAndRetryKeepsDraft) {
    launch::Setup page;
    page.paths = {dir / "preview.luaskin", dir / "tables.tsv", dir};
    for (auto name : launch::stages) {
        fs::create_directories((dir / name).parent_path());
        std::ofstream(dir / name) << "stage";
    }
    std::ofstream(page.paths[0]) << "error('broken')";
    std::ofstream(page.paths[1]) << "Songs\t1\tExample\n";
    auto draft = page.paths;
    EXPECT_FALSE(page.prepare(file, {}, true));
    EXPECT_FALSE(page.error.empty());
    EXPECT_FALSE(fs::exists(file));
    EXPECT_EQ(page.paths, draft);
    std::ofstream(page.paths[0]) << R"(
local row={dst={{x=0,y=0,w=40,h=10}}}
return {type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
text={{id="title",ref=10}},destination={{id="title",dst=row.dst,op={2}}}}
)";
    EXPECT_TRUE(page.prepare(file, {}, false));
    EXPECT_FALSE(fs::exists(file));
    EXPECT_TRUE(page.prepare(file, {}, true));
    EXPECT_EQ(launch::read(file), draft);
    EXPECT_FALSE(page.prepare(file, {}, true));
    EXPECT_TRUE(page.error.contains("Cannot save"));
    EXPECT_EQ(page.paths, draft);
    EXPECT_TRUE(page.prepare(file, {}, false));
    EXPECT_TRUE(page.error.empty());
    std::ofstream(page.paths[1]) << "invalid";
    EXPECT_FALSE(page.prepare(file, draft, true));
    EXPECT_EQ(launch::read(file), draft);
}

TEST(LaunchInput, FocusAndRecoveryNotice) {
    launch::Setup page;
    TextRenderer font;
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> frame(
        SDL_CreateSurface(960, 540, SDL_PIXELFORMAT_XRGB8888),
        SDL_DestroySurface);
    ASSERT_TRUE(frame);
    auto count = [&](int top, int bottom, prism::Color color) {
        int total = 0;
        for (int y = top; y < bottom; y++) {
            auto row =
                static_cast<uint32_t *>(frame->pixels) + y * frame->pitch / 4;
            for (int x = 0; x < 960; x++)
                total += ((row[x] & 0xffffff) == color);
        }
        return total;
    };
    page.render(frame.get(), font);
    EXPECT_GT(count(135, 201, prism::focus), 40000);
    EXPECT_EQ(count(209, 349, prism::focus), 0);
    EXPECT_EQ(count(350, 430, prism::warning), 0);
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.scancode = SDL_SCANCODE_DOWN;
    page.handle(event);
    page.protection = "Invalid launch.conf";
    page.render(frame.get(), font);
    EXPECT_EQ(count(135, 201, prism::focus), 0);
    EXPECT_GT(count(209, 275, prism::focus), 40000);
    EXPECT_GT(count(350, 430, prism::warning), 0);
    event.key.scancode = SDL_SCANCODE_RETURN;
    page.handle(event);
    event.type = SDL_EVENT_KEY_UP;
    EXPECT_EQ(page.handle(event), launch::Action::Once);
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.scancode = SDL_SCANCODE_F6;
    page.handle(event);
    page.render(frame.get(), font);
    EXPECT_EQ(count(135, 349, prism::focus), 0);
    EXPECT_GT(count(350, 430, prism::warning), 0);
    event.key.scancode = SDL_SCANCODE_ESCAPE;
    page.handle(event);
    page.render(frame.get(), font);
    EXPECT_GT(count(209, 275, prism::focus), 40000);
}

TEST(LaunchInput, HeldKeysSuppressRepeatsAndTextUntilRelease) {
    launch::HeldKeys keys;
    keys.held[4] = 1 << 4;
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.raw = 36;
    EXPECT_TRUE(keys.ignore(event));
    event.type = SDL_EVENT_TEXT_INPUT;
    EXPECT_TRUE(keys.ignore(event));
    event.type = SDL_EVENT_KEY_UP;
    EXPECT_TRUE(keys.ignore(event));
    event.type = SDL_EVENT_TEXT_INPUT;
    EXPECT_FALSE(keys.ignore(event));
    keys.held[4] = 1 << 4;
    event.type = SDL_EVENT_KEY_DOWN;
    EXPECT_TRUE(keys.ignore(event));
    event.type = SDL_EVENT_TEXT_INPUT;
    EXPECT_TRUE(keys.ignore(event));
    event.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    EXPECT_FALSE(keys.ignore(event));
    event.type = SDL_EVENT_TEXT_INPUT;
    EXPECT_FALSE(keys.ignore(event));
    event.type = SDL_EVENT_KEY_DOWN;
    EXPECT_FALSE(keys.ignore(event));
    event.type = SDL_EVENT_TEXT_INPUT;
    EXPECT_FALSE(keys.ignore(event));
}

TEST(LaunchInput, LibraryDraft) {
    launch::Setup page;
    SDL_Event e{};
    auto key = [&](SDL_Scancode code) {
        e.type = SDL_EVENT_KEY_DOWN;
        e.key.scancode = code;
        e.key.repeat = false;
        page.handle(e);
    };
    key(SDL_SCANCODE_F6);
    ASSERT_TRUE(page.library);
    key(SDL_SCANCODE_ESCAPE);
    EXPECT_FALSE(page.library);
}

TEST_F(Launch, LibraryJobAndRestart) {
    launch::Setup page;
    page.paths[1] = dir / "data/tables.tsv";
    SDL_Event event{};
    auto key = [&](SDL_Scancode code) {
        event = {};
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.scancode = code;
        page.handle(event);
    };
    auto type = [&](const char *s) {
        event = {};
        event.type = SDL_EVENT_TEXT_INPUT;
        event.text.text = s;
        page.handle(event);
    };
    auto finish = [&] {
        auto deadline = SDL_GetTicks() + 10000;
        while (page.library->busy() && SDL_GetTicks() < deadline) {
            page.library->poll();
            SDL_Delay(5);
        }
        EXPECT_FALSE(page.library->busy());
        EXPECT_TRUE(page.library->ready) << page.library->status;
    };
    key(SDL_SCANCODE_F6);
    finish();
    key(SDL_SCANCODE_F1);
    type("日本");
    key(SDL_SCANCODE_BACKSPACE);
    EXPECT_EQ(page.library->input, "日");
    key(SDL_SCANCODE_ESCAPE);
    key(SDL_SCANCODE_F1);
    type(dir.c_str());
    key(SDL_SCANCODE_RETURN);
    key(SDL_SCANCODE_F2);
    type("https://a.example/header");
    key(SDL_SCANCODE_RETURN);
    key(SDL_SCANCODE_F2);
    type("https://b.example/header");
    key(SDL_SCANCODE_RETURN);
    key(SDL_SCANCODE_LEFT);
    ASSERT_EQ(page.library->tables.size(), 2u);
    EXPECT_EQ(page.library->tables.front().second, "https://b.example/header");
    EXPECT_TRUE(page.library->dirty);
    std::ofstream(dir / "test.bms") << "#TITLE Song";
    key(SDL_SCANCODE_F5);
    key(SDL_SCANCODE_DELETE);
    finish();
    ASSERT_FALSE(page.library->dirty) << page.library->status;
    EXPECT_TRUE(page.library->warning);
    key(SDL_SCANCODE_ESCAPE);
    key(SDL_SCANCODE_F6);
    finish();
    EXPECT_EQ(page.library->roots.size(), 1u);
    EXPECT_EQ(page.library->tables.size(), 2u);
    key(SDL_SCANCODE_DELETE);
    key(SDL_SCANCODE_ESCAPE);
    EXPECT_TRUE(fs::exists(dir / "test.bms"));
    std::ifstream snapshot(page.paths[1]);
    std::string line;
    std::getline(snapshot, line);
    EXPECT_TRUE(line.starts_with("Local songs\t"));
}

TEST(LaunchInput, LibraryTimeoutRequiresInactivity) {
    launch::LibraryTimer timer{0};
    EXPECT_FALSE(timer.expired(590000, true));
    EXPECT_FALSE(timer.expired(700000, false));
    EXPECT_FALSE(timer.expired(900000, true));
    EXPECT_TRUE(timer.expired(1500001, false));
}
