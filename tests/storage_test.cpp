#include "rival_menu.hpp"
#include "settings.hpp"
#include "storage.hpp"
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <system_error>
#include <thread>
#include <unistd.h>

namespace {
namespace fs = std::filesystem;

std::string contents(const fs::path &path) {
    std::ifstream in(path);
    return {std::istreambuf_iterator<char>(in), {}};
}

struct Storage : testing::Test {
    fs::path root;

    void SetUp() override {
        char temp[] = "/tmp/storage-XXXXXX";
        ASSERT_TRUE(mkdtemp(temp));
        root = temp;
    }

    void TearDown() override {
        fs::remove_all(root);
    }
};

TEST_F(Storage, RivalChangesAndRetry) {
    auto entry = root / "music_select.luaskin";
    std::ofstream(entry) << R"(
local row={dst={{x=0,y=0,w=40,h=10}}}
return {type=5,w=100,h=100,songlist={center=0,clickable={0},liston={row},listoff={row}},
text={{id="title",ref=10}},destination={{id="title",dst=row.dst,op={2}}}}
)";
    Selection skin(entry, {});
    const auto file = root / "rivals.conf";
    const auto other = root / "other";
    std::ofstream(other) << "private";
    fs::create_symlink(other, root / "rivals.conf.tmp");
    rivals::Menu menu(root / "scores", {});
    auto wait = [&] {
        for (int i = 0; i < 500; ++i) {
            menu.update(skin, {});
            if (skin.rivalsAvailable && !menu.lines[3].starts_with("Loading")) {
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
    };
    ASSERT_TRUE(wait());
    menu.select(1);
    menu.press(7, false);
    auto save = [&] {
        menu.press(9, false);
        ASSERT_TRUE(wait());
    };
    std::ofstream(file) << "foreign";
    save();
    EXPECT_EQ(contents(file), "foreign");
    ASSERT_FALSE(menu.notices().items().empty());
    EXPECT_TRUE(menu.notices().items().front().message.contains("restart"));
    EXPECT_FALSE(menu.lines[3].contains("restart"));
    fs::remove(file);
    save();
    auto saved = contents(file);
    ASSERT_TRUE(saved.contains("Pulse"));
    menu.press(8, false);
    for (auto edit : {"invalid", "65\nNova 1 0 0\n"}) {
        std::ofstream(file) << edit;
        save();
        EXPECT_EQ(contents(file), edit);
        ASSERT_FALSE(menu.notices().items().empty());
        EXPECT_TRUE(menu.notices().items().front().message.contains("restart"));
        EXPECT_FALSE(menu.lines[3].contains("restart"));
        EXPECT_TRUE(menu.lines[0].contains("pending"));
        EXPECT_EQ(skin.rivalName, "Pulse");
    }
    fs::remove(file);
    save();
    EXPECT_FALSE(fs::exists(file));
    std::ofstream(file) << saved;
    save();
    EXPECT_TRUE(contents(file).contains("Nova"));
    EXPECT_TRUE(menu.lines[3].empty());
    EXPECT_TRUE(fs::is_symlink(root / "rivals.conf.tmp"));
    EXPECT_EQ(contents(other), "private");
}

TEST_F(Storage, SettingsEditorPreservesExternalEdit) {
    const auto file = root / "settings.conf";
    settings::save(file, {});
    settings::Editor editor(file);
    const auto saved = contents(file);
    auto changed = editor.active;
    changed.volume = 40;
    settings::save(file, changed);
    editor.remember({}, !editor.active.visible);
    EXPECT_EQ(settings::Editor(file).active, changed);
    EXPECT_TRUE(editor.footer().contains("restart"));

    editor.press(SDL_SCANCODE_F2);
    for (int attempt = 0; attempt < 2; ++attempt) {
        editor.press(SDL_SCANCODE_F10);
        EXPECT_TRUE(editor.status().contains("restart"));
        EXPECT_EQ(settings::Editor(file).active, changed);
    }

    std::ofstream(file) << saved;
    editor.press(SDL_SCANCODE_F10);
    EXPECT_EQ(settings::Editor(file).active, editor.active);
}

TEST_F(Storage, SettingsEditorDetectsMissingFinalNewline) {
    const auto file = root / "settings.conf";
    settings::save(file, {});
    settings::Editor editor(file);
    auto bytes = contents(file);
    ASSERT_TRUE(bytes.ends_with('\n'));
    bytes.pop_back();
    std::ofstream(file) << bytes;
    editor.remember({}, !editor.active.visible);
    EXPECT_EQ(contents(file), bytes);
}

TEST(StoragePaths, Environment) {
    // Run in a child so the environment cannot leak into other tests.
    ASSERT_EXIT(
        {
            unsetenv("HOME");
            unsetenv("XDG_CONFIG_HOME");
            unsetenv("XDG_DATA_HOME");
            if (!settings::profile().empty()) {
                _exit(1);
            }
            try {
                history::database();
                _exit(2);
            } catch (const std::runtime_error &) {
            }
            setenv("HOME", "/home/example", 1);
            setenv("XDG_CONFIG_HOME", "", 1);
            setenv("XDG_DATA_HOME", "relative", 1);
            if (settings::profile() != "/home/example/.config/septone/settings.conf" ||
                history::database() != "/home/example/.local/share/septone/history.sqlite3") {
                _exit(3);
            }
            setenv("XDG_CONFIG_HOME", "/config", 1);
            setenv("XDG_DATA_HOME", "/data", 1);
            _exit(settings::profile() == "/config/septone/settings.conf" &&
                          history::database() == "/data/septone/history.sqlite3"
                      ? 0
                      : 4);
        },
        testing::ExitedWithCode(0), "");
}

TEST_F(Storage, PartialWriteThenFailure) {
    const auto file = root / "save";
    std::ofstream(file) << "original";
    ASSERT_EXIT(
        {
            const auto limit = (rlimit{3, 3});
            std::signal(SIGXFSZ, SIG_IGN);
            if (setrlimit(RLIMIT_FSIZE, &limit)) {
                _exit(1);
            }
            try {
                storage::replace(file, "longer");
            } catch (const std::system_error &error) {
                _exit(error.code() == std::errc::file_too_large ? 0 : 3);
            }
            _exit(2);
        },
        testing::ExitedWithCode(0), "");
    EXPECT_EQ(contents(file), "original");
    EXPECT_EQ(std::distance(fs::directory_iterator(root), fs::directory_iterator()), 1);
}

TEST_F(Storage, DestinationAndCommitChecks) {
    const auto file = root / "save";
    const auto other = root / "other";
    auto reject = [&] { EXPECT_THROW(storage::replace(file, "new"), std::runtime_error); };
    fs::create_symlink(other, file);
    reject();
    std::ofstream(other) << "original";
    reject();
    EXPECT_TRUE(fs::is_symlink(file));
    EXPECT_EQ(contents(other), "original");
    fs::remove(file);
    ASSERT_EQ(mkfifo(file.c_str(), 0600), 0);
    reject();
    fs::remove(file);
    EXPECT_THROW(storage::replace(file, "new", [&] { std::ofstream(file) << "late"; }),
                 std::runtime_error);
    EXPECT_EQ(contents(file), "late");
    fs::permissions(file, fs::perms::owner_read);
    reject();
    EXPECT_EQ(contents(file), "late");
    fs::permissions(file, fs::perms::owner_all);
    storage::replace(file, "new");
    EXPECT_EQ(fs::status(file).permissions(), fs::perms::owner_read | fs::perms::owner_write);
    EXPECT_EQ(std::distance(fs::directory_iterator(root), fs::directory_iterator()), 2);
}

TEST_F(Storage, SnapshotLimit) {
    const auto file = root / "save";
    EXPECT_FALSE(storage::snapshot(file, 4096));
    std::string bytes(4096, ' ');
    std::ofstream(file) << bytes;
    EXPECT_EQ(storage::snapshot(file, 4096), bytes);
    std::ofstream(file) << bytes << "x";
    EXPECT_THROW(storage::snapshot(file, 4096), std::runtime_error);
}
}
