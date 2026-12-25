#include "session_state.hpp"
#include <sqlite3.h>
#include <fstream>
#include <arpa/inet.h>
#include <unistd.h>
#include "obs.hpp"
#include "history.hpp"
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

TEST(Overlay, ExactLoopbackRequests) {
    auto response = [](std::string headers) {
        return obs::route("GET /api/status HTTP/1.1\r\n" + headers + "\r\n\r\n", 8765).code;
    };
    EXPECT_EQ(response("Host: localhost:8765"), 200);
    EXPECT_EQ(obs::route("POST / HTTP/1.1\r\nHost: localhost:8765\r\n\r\n", 8765).code, 405);
    EXPECT_EQ(obs::route("GET /missing HTTP/1.1\r\nHost: localhost:8765\r\n\r\n", 8765).code, 404);
    EXPECT_EQ(response("Host: localhost:8765\r\nHost: localhost:8765"), 403);
    EXPECT_EQ(response("Host: localhost:8765\r\nOrigin: null"), 403);
    EXPECT_EQ(response("Host: example.net:8765"), 403);
    EXPECT_EQ(response("Host: 127.0.0.1:8765\r\nSec-Fetch-Site: cross-site"), 403);
    EXPECT_EQ(
        obs::route("GET /api/history?sha256=a HTTP/1.1\r\nHost: localhost:8765\r\n\r\n", 8765).code,
        400);
}

TEST(Overlay, LatestHundred) {
    auto path = std::filesystem::temp_directory_path() /
                history::sha256(
                    std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::string hash(64, 'a');
    EXPECT_TRUE(obs::historyJson(path, hash).at("plays").empty());
    for (int i = 0; i < 101; ++i) {
        history::Record record{.id = history::sha256(std::to_string(i)),
                               .chart = hash,
                               .utc = 1,
                               .mapping = "01234567",
                               .ex = i,
                               .bp = 3,
                               .counts = {i / 2, i % 2, 50 - (i + 1) / 2, 0, 2, 1},
                               .rules = "normal-ln-r100-t300"};
        history::save(path, record);
        if (i == 0 || i == 99) {
            EXPECT_EQ(obs::historyJson(path, hash)["plays"].size(), size_t(i + 1));
        }
    }
    auto data = obs::historyJson(path, std::string(64, 'A'));
    sqlite3 *database = nullptr;
    ASSERT_EQ(sqlite3_open(path.c_str(), &database), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(database, "BEGIN EXCLUSIVE", nullptr, nullptr, nullptr), SQLITE_OK);
    EXPECT_EQ(obs::bestScore(path, hash), std::nullopt);
    sqlite3_close(database);
    EXPECT_EQ(obs::bestScore(path, hash), 100);
    std::filesystem::remove(path);
    ASSERT_EQ(data["plays"].size(), 100);
    EXPECT_EQ(data["plays"][0]["exscore"], 1);
    EXPECT_EQ(data["plays"][99]["notes"], 52);
    EXPECT_EQ(data["sha256"], std::string(64, 'A'));
}

TEST(Overlay, OverflowPublishesLatestRelease) {
    obs::Channel channel;
    obs::Frame value;
    for (int i = 1; i <= 2048; ++i) {
        value.serial = i;
        value.keys[8].since = i == 2048 ? -1 : 0;
        channel.push(value);
    }
    obs::Frame latest;
    ASSERT_TRUE(channel.pop(latest));
    EXPECT_EQ(latest.serial, 2048u);
    EXPECT_EQ(latest.keys[8].since, -1);
}

TEST(Overlay, ProfileAndRestart) {
    char name[] = "/tmp/septone-XXXXXX";
    ASSERT_TRUE(mkdtemp(name));
    auto file = std::filesystem::path(name) / "settings";
    settings::Editor editor(file);
    EXPECT_FALSE(editor.active.overlay);
    EXPECT_EQ(editor.active.port, 8765);
    editor.press(SDL_SCANCODE_F2);
    editor.selectTab(4);
    for (int i = 0; i < 3; ++i) {
        editor.press(SDL_SCANCODE_DOWN);
    }
    ASSERT_EQ(editor.selected(), settings::Overlay);
    editor.press(SDL_SCANCODE_RETURN);
    editor.press(SDL_SCANCODE_DOWN);
    editor.press(SDL_SCANCODE_RETURN);
    EXPECT_EQ(editor.overlayInfo()[0], "Disabled");
    EXPECT_EQ(editor.overlayInfo()[2], "http://127.0.0.1:8766/history.html");
    editor.press(SDL_SCANCODE_ESCAPE);
    settings::Editor restored(file);
    EXPECT_TRUE(restored.active.overlay);
    EXPECT_EQ(restored.active.port, 8766);
    std::ifstream input(file);
    std::string raw;
    std::getline(input, raw);
    for (auto port : {"70000", "99999999999", "abc"}) {
        std::ofstream(file) << raw.substr(0, raw.rfind(' ') + 1) << port << "\n";
        settings::Editor fallback(file);
        EXPECT_TRUE(fallback.active.overlay);
        EXPECT_EQ(fallback.active.port, 8765);
    }
    std::filesystem::remove_all(name);
}

namespace {
struct Connection {
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    Connection() = default;
    Connection(const Connection &) = delete;

    ~Connection() {
        close(fd);
    }

    sockaddr_in address{.sin_family = AF_INET, .sin_addr = {htonl(INADDR_LOOPBACK)}};

    int reserve() {
        if (bind(fd, reinterpret_cast<sockaddr *>(&address), sizeof address) || listen(fd, 1)) {
            return -1;
        }
        socklen_t length = sizeof address;
        getsockname(fd, reinterpret_cast<sockaddr *>(&address), &length);
        return ntohs(address.sin_port);
    }

    bool open(int port, std::string path, bool complete = true) {
        address.sin_port = htons(port);
        timeval limit{2, 0};
        const auto deadline = obs::Clock::now() + std::chrono::seconds(2);
        while (connect(fd, reinterpret_cast<sockaddr *>(&address), sizeof address)) {
            if (errno != ECONNREFUSED || obs::Clock::now() >= deadline) {
                return false;
            }
            close(fd);
            fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
        auto request =
            "GET " + path + " HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(port) + "\r\n\r\n";
        if (!complete) {
            request.resize(request.size() - 2);
        }
        return send(fd, request.data(), request.size(), MSG_NOSIGNAL) == ssize_t(request.size());
    }

    std::string buffer;

    nlohmann::json until(const auto &matches) {
        auto limit = obs::Clock::now() + std::chrono::seconds(2);
        do {
            auto data = read();
            if (matches(data)) {
                return data;
            }
        } while (obs::Clock::now() < limit);
        throw std::runtime_error("Overlay state timeout");
    }

    nlohmann::json read(bool keys = false) {
        for (int i = 0; i < 100; ++i) {
            auto end = buffer.find("\n\n");
            if (end == std::string::npos) {
                std::array<char, 4096> block;
                auto n = recv(fd, block.data(), block.size(), 0);
                if (n <= 0) {
                    break;
                }
                buffer.append(block.data(), n);
                continue;
            }
            auto event = buffer.substr(0, end);
            buffer.erase(0, end + 2);
            auto pos = event.find("data: ");
            if (pos != std::string::npos && keys == event.contains("event: keys")) {
                return nlohmann::json::parse(event.substr(pos + 6));
            }
        }
        throw std::runtime_error("Missing overlay event");
    }
};
}

TEST(Overlay, LiveSceneAndAudioParity) {
    int port;
    {
        Connection reserved;
        port = reserved.reserve();
        ASSERT_GT(port, 0);
        obs::Server disabled(false, port);
        EXPECT_FALSE(disabled.running());
        obs::Server conflict(true, port);
        for (int i = 0; i < 100 && conflict.running(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        EXPECT_FALSE(conflict.running());
    }
    char name[] = "/tmp/septone-XXXXXX";
    ASSERT_TRUE(mkdtemp(name));
    const auto db = std::filesystem::path(name) / "scores";
    obs::Server server(true, port, db);
    play::ScoreSaves scores;
    bms::Source source{"#TITLE Example\n#BPM 120\n#00019:01\n#00111:01\n", false};
    const std::filesystem::path path;
    std::string hash(64, '1');
    settings::Options options;
    play::Session session({scores, nullptr, path, path, source, hash, options, 0});
    session.selected.emplace(session.chart, false);
    session.selected->tableLabel = "Level";
    server.menu(false, hash, &*session.selected, 2);
    Connection events;
    ASSERT_TRUE(events.open(port, "/events"));
    auto menu = events.until([](auto &d) { return d["state"] == "MUSICSELECT"; });
    EXPECT_EQ(menu["selected"], hash);
    EXPECT_EQ(menu["selectedSong"]["title"], "Example");
    EXPECT_EQ(menu["live"], nlohmann::json::object());
    session.next.screen = play::Screen::Game;
    session.next.mode = bms::Mode::Random;
    session.mapping = {1, 2, 0, 3, 4, 5, 6, 7};
    session.focus.active = true;
    play::Generation g(session);
    history::save(db, {.id = history::sha256("prior"),
                       .chart = hash,
                       .utc = 1,
                       .mapping = "01234567",
                       .ex = 2,
                       .counts = {1, 0, 1, 0, 0, 0},
                       .rules = "normal-ln-r100-t300"});
    sqlite3 *lock = nullptr;
    ASSERT_EQ(sqlite3_open(db.c_str(), &lock), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(lock, "BEGIN EXCLUSIVE", nullptr, nullptr, nullptr), SQLITE_OK);
    server.begin(g);
    auto ready = events.until([](auto &d) { return d["state"] == "PLAY"; });
    EXPECT_EQ(ready["live"]["randomPattern"], "3124567");
    EXPECT_EQ(ready["live"]["tableLevel"], "Level");
    EXPECT_EQ(ready["live"]["playState"], 3);

    EXPECT_EQ(ready["live"]["best"], 0);
    sqlite3_close(lock);
    auto recovered = events.until([](auto &d) { return d["live"]["best"] == 2; });
    EXPECT_EQ(recovered["live"]["bestNow"], 0);
    auto &song = *session.samples;
    std::array<float, 2> clip{.5, .5}, actual{}, expected{};
    song.keys[6][0].push_back(clip);
    play::Attempt control(g.timeline, song, session.mapping, g.s.options.view);
    g.attempt.overlay = &server;
    auto run = [](play::Attempt &a, std::array<float, 2> &samples) {
        a.engine.mix(samples, 0);
        a.input(6, true, 21);
        a.engine.mix(samples, 21);
        a.input(6, false, 42);
        a.tick(50000);
    };
    run(control, expected);
    run(g.attempt, actual);
    EXPECT_EQ(expected, actual);
    EXPECT_FLOAT_EQ(actual[0], .5f);
    EXPECT_EQ(g.attempt.result().trace, control.result().trace);
    ASSERT_FALSE(control.result().trace.empty());
    EXPECT_GE(events.read(true)["keys"][6][1].get<int>(), 0);
    EXPECT_EQ(events.read(true)["keys"][6][1], -1);
    server.edge(7, true, -1, false);
    EXPECT_GE(events.read(true)["keys"][8][1].get<int>(), 0);
    server.edge(7, false, -1, false);
    EXPECT_EQ(events.read(true)["keys"][8][1], -1);
    server.edge(7, true, 1, false);
    EXPECT_GE(events.read(true)["keys"][7][1].get<int>(), 0);
    server.edge(3, true, 1, false);
    EXPECT_GE(events.read(true)["keys"][3][1].get<int>(), 0);
    server.edge(3, false, 1, true);
    auto silent = events.read(true);
    EXPECT_GE(silent["keys"][7][1].get<int>(), 0);
    EXPECT_EQ(silent["keys"][3][1], -1);
    server.clear();
    EXPECT_EQ(events.read(true)["keys"][7][1], -1);
    server.sample(g);
    auto play = events.until([](auto &d) { return d["live"]["exscore"] == 2; });
    EXPECT_EQ(play["live"]["exscore"], 2);
    g.s.screen = play::Screen::Result;
    server.begin(g);
    auto result = events.until([](auto &d) { return d["state"] == "RESULT"; });
    EXPECT_EQ(result["score"]["exscore"], 2);
    g.s.screen = play::Screen::Game;
    session.mapping = {2, 0, 1, 3, 4, 5, 6, 7};
    server.begin(g);
    Connection again;
    ASSERT_TRUE(again.open(port, "/events"));
    auto retry = again.until([](auto &d) { return d["live"]["randomPattern"] == "2314567"; });
    EXPECT_EQ(retry["live"]["randomPattern"], "2314567");
    EXPECT_EQ(retry["keys"][8][1], -1);
    server.menu(false, "", nullptr, 0);
    auto folder = again.until([](auto &d) { return d["state"] == "MUSICSELECT"; });
    EXPECT_TRUE(folder["selected"].is_null());
    server.menu(true, "", nullptr, 0);
    std::filesystem::remove_all(name);
    EXPECT_TRUE(again.until([](auto &d) { return d["state"] == "CONFIG"; })["live"].empty());
}

TEST(Overlay, HeaderDeadlineAndSlowReaderRecovery) {
    int port;
    {
        Connection reserved;
        port = reserved.reserve();
        ASSERT_GT(port, 0);
    }
    obs::Server server(true, port);
    server.menu(false, "", nullptr, 0);
    std::array<Connection, 16> clients;
    for (auto &c : clients) {
        ASSERT_TRUE(c.open(port, "/", false));
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    Connection excess;
    excess.open(port, "/");
    char byte{};
    const auto denied = recv(excess.fd, &byte, 1, 0);
    EXPECT_TRUE(denied == 0 || (denied < 0 && errno == ECONNRESET));
    std::this_thread::sleep_for(std::chrono::seconds(3));
    for (auto &c : clients) {
        send(c.fd, "x", 1, MSG_NOSIGNAL);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(2400));
    for (auto &c : clients) {
        EXPECT_EQ(recv(c.fd, &byte, 1, 0), 0);
    }
    Connection stalled;
    int small = 1024;
    ASSERT_EQ(setsockopt(stalled.fd, SOL_SOCKET, SO_RCVBUF, &small, sizeof small), 0);
    ASSERT_TRUE(stalled.open(port, "/events"));
    ASSERT_EQ(stalled.read()["state"], "MUSICSELECT");
    for (int n = 0; n < 40000; ++n) {
        server.edge(0, n % 2 == 0, 1, false);
        if (n % 20 == 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    // Sanitizers can make the producer overflow before enough events reach the socket.
    // Keep the reader stalled through the absolute write deadline in that case.
    std::this_thread::sleep_for(std::chrono::milliseconds(5400));
    // Reopen the TCP window for the drain. A tiny window can delay the queued FIN
    // until a persist probe even after the server has closed its socket.
    int drain = 256 * 1024;
    ASSERT_EQ(setsockopt(stalled.fd, SOL_SOCKET, SO_RCVBUF, &drain, sizeof drain), 0);
    std::array<char, 8192> buf;
    ssize_t count;
    const auto deadline = obs::Clock::now() + std::chrono::seconds(4);
    do {
        count = recv(stalled.fd, buf.data(), buf.size(), 0);
    } while (count > 0 && obs::Clock::now() < deadline);
    EXPECT_TRUE(count == 0 || (count < 0 && errno == ECONNRESET));
    Connection next;
    ASSERT_TRUE(next.open(port, "/events"));
    EXPECT_EQ(next.read()["keys"][0][1], -1);
}
