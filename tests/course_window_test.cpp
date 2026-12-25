#include "selection_window.hpp"
#include "stage.hpp"
#include "score_saves.hpp"
#include <algorithm>
#include <memory>
#include <string_view>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <gtest/gtest.h>
#include <sqlite3.h>
#include <thread>

namespace {
using namespace std::chrono_literals;
namespace fs = std::filesystem;

class CourseWindow : public testing::Test {
protected:
    fs::path root;
    std::optional<std::string> original;

    void SetUp() override {
        if (const auto *path = std::getenv("XDG_DATA_HOME")) {
            original = path;
        }
        char dir[] = "/tmp/course-window-XXXXXX";
        ASSERT_TRUE(mkdtemp(dir));
        root = dir;
        ASSERT_EQ(setenv("XDG_DATA_HOME", dir, 1), 0);
        ASSERT_TRUE(SDL_Init(SDL_INIT_VIDEO));
        ASSERT_STREQ(SDL_GetCurrentVideoDriver(), "dummy");
        std::ofstream(root / "music_select.luaskin") << R"(
local row={dst={{x=0,y=0,w=10,h=20}}}
return {type=5,w=100,h=100,songlist={center=0,liston={row},listoff={row}},
    text={{id="title",ref=12},{id="first",ref=150},{id="second",ref=151},{id="third",ref=152}},
    destination={{id="title",dst=row.dst},{id="first",dst=row.dst},
        {id="second",dst=row.dst},{id="third",dst=row.dst}}}
)";
        const auto a = song("Alpha"), b = song("Beta"), changed = song("Changed");
        std::ofstream(root / "Changed.bms") << "#TITLE Replacement\n#BPM 120\n#00118:01\n";
        std::ofstream table(root / "songs");
        for (const auto &list : {a + "," + a, b + "," + changed + "," + b}) {
            auto data = "{\"constraint\":[],\"songs\":[" + list + "]}";
            table << "Table\tCourses\tGrade\t" << history::sha256(data) << "\tcourse:" << data
                  << "\n";
        }
    }

    void TearDown() override {
        SDL_Quit();
        if (original) {
            setenv("XDG_DATA_HOME", original->c_str(), 1);
        } else {
            unsetenv("XDG_DATA_HOME");
        }
        fs::remove_all(root);
    }

    std::string song(const std::string &title) const {
        auto path = root / (title + ".bms");
        auto bytes = "#TITLE " + title + "\n#BPM 120\n#00118:01\n";
        std::ofstream(path) << bytes;
        std::string hex;
        for (unsigned char c : path.string()) {
            hex += std::format("{:02x}", c);
        }
        return "[\"" + history::sha256(bytes) + "\",\"" + hex + "\"]";
    }
};

TEST_F(CourseWindow, LocalTitlesDiscardSupersededWorkAndRejectChangedFiles) {
    Selection skin(root / "music_select.luaskin", root / "songs", {}, {.folderDepth = 2});
    auto label = [&](const std::string &id) {
        auto it = std::ranges::find(skin.items(), id, &Element::id);
        return it == skin.items().end() ? std::string{} : it->text;
    };
    skin.move(1);
    EXPECT_EQ(label("first"), "----");
    const auto until = std::chrono::steady_clock::now() + 2s;
    while (label("first") == "----" && std::chrono::steady_clock::now() < until) {
        std::this_thread::yield();
        skin.sample({.us = 300000});
    }
    EXPECT_EQ(label("first"), "Beta");
    EXPECT_EQ(label("second"), "----");
    EXPECT_EQ(label("third"), "Beta");
    skin.back();
    EXPECT_FALSE(skin.visible("third"));
}

class CourseInput : public CourseWindow, public testing::WithParamInterface<SDL_Scancode> {};

void queueInput(SDL_WindowID id, SDL_Scancode cancel) {
    SDL_Event focus{};
    focus.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
    focus.window.windowID = id;
    SDL_PushEvent(&focus);
    auto key = [&](SDL_Scancode code, bool down = true) {
        SDL_Event e{};
        e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        e.key.windowID = id;
        e.key.down = down;
        e.key.scancode = code;
        SDL_PushEvent(&e);
    };
    key(SDL_SCANCODE_RETURN);
    if (cancel == SDL_SCANCODE_UNKNOWN) {
        focus.type = SDL_EVENT_WINDOW_FOCUS_LOST;
        SDL_PushEvent(&focus);
        focus.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
        SDL_PushEvent(&focus);
    } else if (cancel != SDL_SCANCODE_RETURN) {
        key(cancel);
        key(cancel, false);
        if (cancel == SDL_SCANCODE_F2) {
            key(SDL_SCANCODE_ESCAPE);
        }
    }
    key(SDL_SCANCODE_RETURN, false);
}

TEST_P(CourseInput, QueuedCancellationPrecedesLaunch) {
    const auto db = history::database().parent_path() / "courses.sqlite3";
    const auto cancel = GetParam();
    Selection skin(root / "music_select.luaskin", root / "songs", {}, {.folderDepth = 2});
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("Selection", 960, 540, 0), SDL_DestroyWindow);
    ASSERT_TRUE(window);
    settings::Editor editor(root / "settings");
    editor.screen.start(window.get(), editor.active.display);
    std::optional<PreviewRenderer> preview(std::in_place, window.get());
    play::ScoreSaves scores;
    SelectionWindow selection(scores, window.get(), &skin, root.c_str(), nullptr, nullptr, preview,
                              editor);

    queueInput(SDL_GetWindowID(window.get()), cancel);
    std::jthread input([&] {
        const auto deadline = SDL_GetTicks() + 2500;
        while (SDL_GetTicks() < deadline && (SDL_HasEvent(SDL_EVENT_KEY_UP) ||
                                             (cancel == SDL_SCANCODE_RETURN && !fs::exists(db)))) {
            SDL_Delay(5);
        }
        SDL_Delay(100);
        SDL_Event quit{};
        quit.type = SDL_EVENT_QUIT;
        SDL_PushEvent(&quit);
    });
    EXPECT_EQ(selection.run(), 0);
    input.join();
    EXPECT_EQ(skin.folderDepth(), 2);
    EXPECT_TRUE(fs::exists(root / "songs.cursor"));
    if (cancel != SDL_SCANCODE_RETURN) {
        EXPECT_FALSE(fs::exists(db));
        return;
    }

    // Dummy video rejects stage setup after launch. Only that interruption is recorded.
    sqlite3 *raw = nullptr;
    const auto status = sqlite3_open_v2(db.c_str(), &raw, SQLITE_OPEN_READONLY, nullptr);
    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> handle(raw, sqlite3_close);
    ASSERT_EQ(status, SQLITE_OK);
    sqlite3_stmt *stmt = nullptr;
    ASSERT_EQ(sqlite3_prepare_v2(raw, "SELECT payload FROM attempts", -1, &stmt, nullptr),
              SQLITE_OK);
    std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> query(stmt, sqlite3_finalize);
    ASSERT_EQ(sqlite3_step(stmt), SQLITE_ROW);
    EXPECT_TRUE(std::string_view(reinterpret_cast<const char *>(sqlite3_column_text(stmt, 0)))
                    .contains("\"outcome\":\"error\""));
    EXPECT_EQ(sqlite3_step(stmt), SQLITE_DONE);
    EXPECT_FALSE(fs::exists(history::database()));
}

INSTANTIATE_TEST_SUITE_P(Selection, CourseInput,
                         testing::Values(SDL_SCANCODE_BACKSPACE, SDL_SCANCODE_DOWN, SDL_SCANCODE_Q,
                                         SDL_SCANCODE_F2, SDL_SCANCODE_UNKNOWN,
                                         SDL_SCANCODE_RETURN));

TEST_F(CourseWindow, LateConfirmationReleaseCannotSkipDecideOrHoldALane) {
    for (bool pad : {false, true}) {
        play::Flow flow;
        play::Snapshot view;
        view.course = true;
        flow.timing = {100, 5000, 200};
        flow.begin(0);
        flow.edge(view, -1, true, pad, 0);
        EXPECT_EQ(flow.advance(view, 1000), play::Command::None);
        flow.edge(view, settings::Key1, false, pad, 1200);
        EXPECT_EQ(flow.advance(view, 1500), play::Command::None);
        flow.begin(6000);
        EXPECT_FALSE(flow.pressed(settings::Key1));
    }
}
} // namespace
