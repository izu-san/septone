#include "obs.hpp"
#include "obs_pages.hpp"
#include <algorithm>
#include <arpa/inet.h>
#include <cctype>
#include <future>
#include <nlohmann/json.hpp>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace obs {
namespace {
using namespace std::chrono_literals;
using View = std::string_view;
constexpr View historyPrefix = "/api/history?sha256=";

std::string lower(View s) {
    std::string result(s);
    std::ranges::transform(result, result.begin(),
                           [](unsigned char c) { return char(std::tolower(c)); });
    return result;
}

bool allowed(View headers, int port) {
    const auto suffix = ":" + std::to_string(port);
    View host, origin;
    while (!headers.empty()) {
        auto end = headers.find("\r\n");
        auto line = headers.substr(0, end);
        auto colon = line.find(':');
        if (end == View::npos || !colon || colon == View::npos ||
            line.substr(0, colon).find_first_of(" \t") != View::npos) {
            return false;
        }
        auto name = lower(line.substr(0, colon));
        auto value = line.substr(colon + 1);
        value.remove_prefix(std::min(value.size(), value.find_first_not_of(" \t")));
        if (name == "host") {
            if (!host.empty() || (value != "127.0.0.1" + suffix && value != "localhost" + suffix)) {
                return false;
            }
            host = value;
        } else if (name == "origin") {
            if (!origin.empty() || value.empty()) {
                return false;
            }
            origin = value;
        } else if (name == "transfer-encoding" || (name == "content-length" && value != "0") ||
                   (name == "sec-fetch-site" && value != "same-origin" && value != "none")) {
            return false;
        }
        headers.remove_prefix(end + 2);
    }
    return !host.empty() && (origin.empty() || origin == "http://" + std::string(host));
}

struct Socket {
    int fd = -1;
    Socket() = default;
    Socket(const Socket &) = delete;

    ~Socket() {
        reset();
    }

    void reset() {
        if (fd >= 0) {
            close(fd);
            fd = -1;
        }
    }
};

struct Client : Socket {
    std::string input, output;
    Clock::time_point deadline;
    bool stream{}, sent{};
    uint64_t job{};

    void append(const std::string &data) {
        if (output.empty()) {
            deadline = Clock::now() + 5s;
        }
        if (output.size() + data.size() > 1024 * 1024) {
            reset();
            return;
        }
        output += data;
    }

    void reply(int code, std::string body = {}, View type = "application/json") {
        sent = true;
        const auto reason = code == 200   ? "OK"
                            : code == 403 ? "Forbidden"
                            : code == 405 ? "Method Not Allowed"
                            : code == 404 ? "Not Found"
                            : code == 503 ? "Service Unavailable"
                                          : "Bad Request";
        if (code != 200) {
            body = lower(reason);
            type = "text/plain";
        }
        std::string headers = "HTTP/1.1 " + std::to_string(code) + " " + reason +
                              "\r\nCache-Control: no-cache\r\nConnection: close\r\nContent-Type: " +
                              std::string(type) + "; charset=utf-8\r\n";
        if (code == 405) {
            headers += "Allow: GET\r\n";
        }
        if (!stream) {
            headers += "Content-Length: " + std::to_string(body.size()) + "\r\n";
        }
        append(headers + "\r\n" + body);
    }

    void flush() {
        if ((!sent || !output.empty()) && Clock::now() > deadline) {
            reset();
            return;
        }
        if (output.empty()) {
            return;
        }
        auto n = send(fd, output.data(), output.size(), MSG_NOSIGNAL);
        if (n < 0) {
            if (errno != EAGAIN && errno != EINTR) {
                reset();
            }
            return;
        }
        output.erase(0, n);
        if (output.empty() && !stream) {
            reset();
        }
    }
};

struct Network {
    Feed &feed;
    int port;
    Socket listener;
    std::array<Client, 16> clients;
    Status status;
    std::future<std::string> query;
    std::future<std::optional<int>> lookup;
    Clock::time_point retry{};
    std::chrono::milliseconds backoff{250};
    uint64_t bestGeneration{};
    uint64_t id{};
    Clock::time_point tick{};

    void broadcast(const std::string &data) {
        for (auto &c : clients) {
            if (c.fd >= 0 && c.stream) {
                c.append(data);
            }
        }
    }

    void updateBest() {
        if (lookup.valid()) {
            if (lookup.wait_for(0s) != std::future_status::ready) {
                return;
            }
            auto value = lookup.get();
            if (bestGeneration == status.frame.generation) {
                if (value) {
                    status.best = *value;
                    status.bestHash.clear();
                } else {
                    retry = Clock::now() + backoff;
                    backoff = std::min(4000ms, backoff * 2);
                }
            }
        }
        if (!status.bestHash.empty() && !status.frame.result &&
            (bestGeneration != status.frame.generation || Clock::now() >= retry)) {
            if (bestGeneration != status.frame.generation) {
                backoff = 250ms;
            }
            bestGeneration = status.frame.generation;
            try {
                lookup = std::async(std::launch::async, bestScore, feed.database, status.bestHash);
            } catch (const std::system_error &) {
                retry = Clock::now() + 250ms;
            }
        }
    }

    void update() {
        Frame f;
        for (int n = 0; n < 1024 && feed.channel.pop(f); ++n) {
            if (status.accept(feed, f)) {
                broadcast(status.keys);
            }
        }
        updateBest();
        if (Clock::now() >= tick) {
            status.update();
            broadcast("data: " + status.json + "\n\n");
            tick = Clock::now() + 100ms;
        }
        if (query.valid() && query.wait_for(0s) == std::future_status::ready) {
            auto body = query.get();
            for (auto &c : clients) {
                if (c.fd >= 0 && c.job == id) {
                    c.reply(body.empty() ? 503 : 200, body);
                    c.job = 0;
                }
            }
        }
    }

    void history(Client &c, std::string hash) {
        if (query.valid()) {
            return c.reply(503);
        }
        c.job = ++id;
        try {
            query = std::async(std::launch::async, [path = feed.database, hash]() -> std::string {
                try {
                    return historyJson(path, hash).dump();
                } catch (const std::exception &) {
                    return {};
                }
            });
        } catch (const std::exception &) {
            c.job = 0;
            c.reply(503);
        }
    }

    void readRequest(Client &c) {
        std::array<char, 8192> buffer;
        auto n = recv(c.fd, buffer.data(), buffer.size(), 0);
        if (n <= 0 || c.sent || c.job) {
            if (n >= 0 || (errno != EAGAIN && errno != EINTR)) {
                c.reset();
            }
            return;
        }
        c.input.append(buffer.data(), n);
        if (c.input.size() > buffer.size()) {
            return c.reply(400);
        }
        if (!c.input.contains("\r\n\r\n")) {
            return;
        }
        auto [code, path] = route(c.input, port);
        if (code != 200) {
            return c.reply(code);
        }
        if (path == "/api/status") {
            return c.reply(200, status.json);
        }
        if (path.starts_with(historyPrefix)) {
            return history(c, path.substr(historyPrefix.size()));
        }
        if (path == "/events") {
            status.update();
            c.stream = true;
            return c.reply(200, status.keys + "data: " + status.json + "\n\n", "text/event-stream");
        }
        c.reply(200, page(path == "/history.html"), "text/html");
    }

    void connect() {
        Socket incoming;
        incoming.fd = accept4(listener.fd, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (incoming.fd < 0) {
            return;
        }
        // Bound kernel buffering too. Slow readers should reach the application deadline.
        const int capacity = 64 * 1024;
        if (setsockopt(incoming.fd, SOL_SOCKET, SO_SNDBUF, &capacity, sizeof capacity)) {
            return;
        }
        for (auto &c : clients) {
            if (c.fd < 0) {
                c.input.clear();
                c.output.clear();
                c.job = 0;
                c.sent = c.stream = false;
                c.deadline = Clock::now() + 5s;
                std::swap(c.fd, incoming.fd);
                return;
            }
        }
    }

    void pump() {
        update();
        std::array<pollfd, 17> events{};
        events[0] = {listener.fd, POLLIN, 0};
        for (size_t i = 0; i < clients.size(); ++i) {
            auto &c = clients[i];
            events[i + 1] = {c.fd, short(POLLIN | (c.output.empty() ? 0 : POLLOUT)), 0};
        }
        if (poll(events.data(), events.size(), 2) < 0 && errno != EINTR) {
            throw std::runtime_error("OBS poll failed");
        }
        for (size_t i = 0; i < clients.size(); ++i) {
            auto &c = clients[i];
            if (events[i + 1].revents & (POLLERR | POLLHUP | POLLNVAL)) {
                c.reset();
            } else if (events[i + 1].revents & POLLIN) {
                readRequest(c);
            }
            if (c.fd >= 0) {
                c.flush();
            }
        }
        if (events[0].revents & POLLIN) {
            connect();
        }
    }
};
} // namespace

Route route(std::string_view request, int port) {
    if (request.size() < 4 || request.find("\r\n\r\n") != request.size() - 4 ||
        request.contains('\0')) {
        return {400};
    }
    auto end = request.find("\r\n");
    auto line = request.substr(0, end);
    if (!allowed(request.substr(end + 2, request.size() - end - 4), port)) {
        return {403};
    }
    if (!line.starts_with("GET ")) {
        return {405};
    }
    if (line.size() < 14 || !line.ends_with(" HTTP/1.1")) {
        return {400};
    }
    auto path = line.substr(4, line.size() - 13);
    if (path.starts_with("/api/history")) {
        if (!path.starts_with(historyPrefix) || path.size() != historyPrefix.size() + 64 ||
            path.substr(historyPrefix.size()).find_first_not_of("abcdefABCDEF0123456789") !=
                View::npos) {
            return {400};
        }
    } else if (path != "/" && path != "/index.html" && path != "/history.html" &&
               path != "/api/status" && path != "/events") {
        return {404};
    }
    return {200, std::string(path)};
}

void serve(std::stop_token stop, int port, Feed &feed) {
    try {
        Network server{feed, port};
        int fd = socket(AF_INET, SOCK_NONBLOCK | SOCK_CLOEXEC | SOCK_STREAM, 0);
        server.listener.fd = fd;
        const int reuse = 1;
        sockaddr_in address{
            .sin_family = AF_INET, .sin_port = htons(port), .sin_addr = {htonl(INADDR_LOOPBACK)}};
        if (fd < 0 || setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof reuse) ||
            bind(fd, reinterpret_cast<sockaddr *>(&address), sizeof address) || listen(fd, 16)) {
            feed.failed = true;
            return;
        }
        while (!stop.stop_requested() && !feed.failed) {
            server.pump();
        }
    } catch (...) {
        feed.failed = true;
    }
}
} // namespace obs
