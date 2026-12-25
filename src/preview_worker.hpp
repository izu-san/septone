#pragma once
#include "audition.hpp"
#include <condition_variable>
#include <mutex>
#include <cstdio>
#include <thread>
#include <utility>

namespace audio {
// A cursor change invalidates immediately. Only starting new work is delayed.
class PreviewCursor {
    std::filesystem::path highlighted;
    std::string digest;
    uint64_t due{};

public:
    bool change(const std::filesystem::path &path, std::string_view identity, uint64_t now) {
        if (highlighted == path && digest == identity) {
            return false;
        }
        highlighted = path;
        digest = identity;
        due = path.empty() ? 0 : now + 350;
        return true;
    }

    bool start(uint64_t now) {
        if (!due || now < due) {
            return false;
        }
        due = 0;
        return true;
    }
};

// Main requests one chart at a time. Each request owns a distinct stop state.
// Worker never touches the device. Join before releasing mailbox storage.
class PreviewWorker {
    std::mutex mutex;
    std::condition_variable_any wake;
    std::filesystem::path pending;
    std::stop_source current;
    std::optional<Audition> ready;

    void run(std::stop_token shutdown) {
        while (!shutdown.stop_requested()) {
            std::unique_lock lock(mutex);
            if (!wake.wait(lock, shutdown, [this] { return !pending.empty(); })) {
                return;
            }
            auto path = std::exchange(pending, {});
            auto token = current.get_token();
            lock.unlock();
            try {
                auto result = previewSong(path, token);
                std::lock_guard guard(mutex);
                if (!token.stop_requested()) {
                    ready.emplace(std::move(result));
                }
            } catch (const std::exception &) {
                if (!token.stop_requested()) {
                    std::fputs("Unable to prepare chart preview. Keeping selection music.\n",
                               stderr);
                }
            }
        }
    }

    std::jthread thread{[this](std::stop_token token) { run(token); }};

public:
    ~PreviewWorker() {
        current.request_stop();
    }

    void request(std::filesystem::path path) {
        std::lock_guard lock(mutex);
        current.request_stop();
        current = std::stop_source{};
        ready.reset();
        pending = std::move(path);
        wake.notify_one();
    }

    std::optional<Audition> take() {
        std::lock_guard lock(mutex);
        return std::exchange(ready, {});
    }
};
}
