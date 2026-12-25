#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace diagnostics {
// Only literals and numeric measurements may enter the log.
struct Event {
    std::array<char, 80> name{};

    template <std::size_t N> consteval Event(const char (&literal)[N]) {
        static_assert(N <= 80);
        std::copy_n(literal, N, name.begin());
    }
};

struct Context {
    uint64_t session{}, attempt{};
};

// Main thread only. Construct once before SDL or any worker threads.
class SessionLog {
    int child = -1;

public:
    SessionLog() noexcept;
    SessionLog(const SessionLog &) = delete;
    ~SessionLog();
    int status = 1;
};

Context context() noexcept;
void beginAttempt() noexcept;
void selection() noexcept;
// Main and graphics workers may send until joined. Never call from the audio callback.
void record(Event event, int64_t value = 0) noexcept;
void recordFor(uint64_t attempt, Event event, int64_t value = 0) noexcept;
}
