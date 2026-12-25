#include "diagnostics.hpp"
#include "journal.hpp"
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <string_view>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

namespace diagnostics {
namespace {
using namespace std::chrono;
int channel = -1;
uint64_t session{}, serial{};
std::atomic<uint64_t> current{}, dropped{};
steady_clock::time_point start;

[[noreturn]] void writer(int fd) {
    if (fd != 3 && dup2(fd, 3) < 0) {
        _exit(1);
    }
    if (close_range(0, 2, 0) || close_range(4, ~0u, 0)) {
        _exit(1);
    }
    signal(SIGINT, SIG_IGN);
    signal(SIGTERM, SIG_IGN);
    signal(SIGHUP, SIG_IGN);
    signal(SIGXFSZ, SIG_IGN);
    try {
        writeJournal(3);
    } catch (...) {
        _exit(1);
    }
    _exit(0);
}
}

SessionLog::SessionLog() noexcept {
    const auto *setting = std::getenv("SEPTONE_LOG");
    if (setting && std::string_view(setting) == "0") {
        return;
    }

    start = steady_clock::now();
    uint64_t id{};
    int pair[2];
    if (getrandom(&id, sizeof(id), GRND_NONBLOCK) != sizeof(id) ||
        socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, pair)) {
        return;
    }

    constexpr int bufferBytes = 65536;
    if (setsockopt(pair[0], SOL_SOCKET, SO_SNDBUF, &bufferBytes, sizeof(bufferBytes))) {
        close(pair[0]);
        close(pair[1]);
        return;
    }

    child = fork();
    if (!child) {
        writer(pair[1]);
    }
    close(pair[1]);
    if (child < 0) {
        close(pair[0]);
        return;
    }

    session = id;
    serial = 0;
    current = 0;
    dropped = 0;
    channel = pair[0];
    record("info startup linux");
}

SessionLog::~SessionLog() {
    if (child < 0) {
        return;
    }

    record("info session exit", status);
    close(channel);
    channel = -1;
    session = 0;
    current = 0;
    const auto deadline = steady_clock::now() + milliseconds(150);
    while (waitpid(child, nullptr, WNOHANG) == 0) {
        if (steady_clock::now() >= deadline) {
            kill(child, SIGKILL);
            waitpid(child, nullptr, WNOHANG);
            return;
        }
        usleep(1000);
    }
}

Context context() noexcept {
    return {session, current.load()};
}

void beginAttempt() noexcept {
    current = ++serial;
    record("info play attempt");
}

void selection() noexcept {
    current = 0;
    record("info screen selection");
}

void record(Event event, int64_t value) noexcept {
    recordFor(current, event, value);
}

void recordFor(uint64_t attempt, Event event, int64_t value) noexcept {
    if (channel < 0) {
        return;
    }
    const Packet packet{{session, attempt},
                        duration_cast<microseconds>(system_clock::now().time_since_epoch()).count(),
                        duration_cast<microseconds>(steady_clock::now() - start).count(),
                        dropped.exchange(0),
                        event,
                        value};
    if (send(channel, &packet, sizeof(packet), MSG_DONTWAIT | MSG_NOSIGNAL) < 0) {
        dropped.fetch_add(packet.dropped + 1);
    }
}
}
