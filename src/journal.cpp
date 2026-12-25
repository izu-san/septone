#include "journal.hpp"
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fcntl.h>
#include <string_view>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string>
#include <cerrno>

#ifndef SEPTONE_REVISION
#define SEPTONE_REVISION "unknown"
#endif

namespace diagnostics {
namespace {
using namespace std::string_view_literals;
constexpr auto magic = "# Septone session log\n"sv;
constexpr size_t limit = 1024 * 1024;

struct File {
    int fd = -1;

    File() = default;
    File(const File &) = delete;

    ~File() {
        reset(-1);
    }

    void reset(int next) {
        if (fd >= 0) {
            close(fd);
        }
        fd = next;
    }

    bool append(std::string_view bytes) const {
        return write(fd, bytes.data(), bytes.size()) == ssize_t(bytes.size());
    }
};

bool directory(File &dir) {
    auto state = getenv("XDG_STATE_HOME");
    auto home = getenv("HOME");
    std::filesystem::path path;
    if (state && *state == '/') {
        path = state;
    } else if (home && *home == '/') {
        path = std::filesystem::path(home) / ".local/state";
    } else {
        return false;
    }

    dir.reset(open("/", O_DIRECTORY | O_RDONLY));
    for (auto &part : (path / "septone/logs").relative_path()) {
        if (part == ".." || (mkdirat(dir.fd, part.c_str(), 0700) && errno != EEXIST)) {
            return false;
        }
        dir.reset(openat(dir.fd, part.c_str(), O_DIRECTORY | O_PATH | O_NOFOLLOW));
        if (dir.fd < 0) {
            return false;
        }
    }
    dir.reset(openat(dir.fd, ".", O_DIRECTORY | O_RDONLY));
    struct stat st{};
    return !fstat(dir.fd, &st) && st.st_uid == geteuid() && (st.st_mode & 0777) == 0700;
}

bool recognized(int fd, struct stat &st) {
    char prefix[magic.size()];
    return !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == geteuid() && st.st_nlink == 1 &&
           (st.st_mode & 0777) == 0600 && pread(fd, prefix, sizeof(prefix), 0) == sizeof(prefix) &&
           std::string_view(prefix, sizeof(prefix)) == magic;
}

class Journal {
    File dir, lock, out;
    const char *name = "session.log";
    const char *previous = "previous.log";
    size_t bytes{};

    // Include the last observed settings on every line across file rotation.
    int64_t width{}, height{}, refresh{}, frames{}, sync{}, cap{};

    void configure(const Packet &p) {
        const std::string_view key = p.event.name.data();
        if (key == "info video width") {
            width = p.value;
        }
        if (key == "info video height") {
            height = p.value;
        }
        if (key == "info video refresh_millihz") {
            refresh = p.value;
        }
        if (key == "info audio pipewire_request_frames") {
            frames = p.value;
        }
        if (key == "info video sync") {
            sync = p.value;
        }
        if (key == "info video cap") {
            cap = p.value;
        }
    }

    bool create() {
        // Publish a complete header atomically where anonymous files are supported.
        out.reset(openat(dir.fd, ".", O_RDWR | O_APPEND | O_TMPFILE, 0600));
        if (out.fd >= 0) {
            bytes = magic.size();
            if (!out.append(magic)) {
                return false;
            }
            if (!linkat(out.fd, "", dir.fd, name, AT_EMPTY_PATH)) {
                return true;
            }
            // Older kernels require this reference to our own anonymous descriptor.
            const auto source = std::format("/proc/self/fd/{}", out.fd);
            if (!linkat(AT_FDCWD, source.c_str(), dir.fd, name, AT_SYMLINK_FOLLOW)) {
                return true;
            }
        }
        out.reset(openat(dir.fd, name, O_RDWR | O_APPEND | O_CREAT | O_EXCL, 0600));
        bytes = magic.size();
        if (out.fd < 0) {
            return false;
        }
        if (!out.append(magic)) {
            unlinkat(dir.fd, name, 0);
            return false;
        }
        return true;
    }

    bool rotationTarget() const {
        struct stat st{};
        File old;
        old.reset(openat(dir.fd, previous, O_RDONLY | O_NONBLOCK | O_NOFOLLOW));
        return old.fd < 0 ? errno == ENOENT : recognized(old.fd, st);
    }

    bool rotate() {
        struct stat st{}, current{};
        if (!rotationTarget() || !recognized(out.fd, st) ||
            fstatat(dir.fd, name, &current, AT_SYMLINK_NOFOLLOW) || current.st_ino != st.st_ino ||
            current.st_dev != st.st_dev) {
            return false;
        }
        return !renameat(dir.fd, name, dir.fd, previous) && create();
    }

public:
    bool openLog() {
        if (!directory(dir)) {
            return false;
        }
        if (!flock(dir.fd, LOCK_EX | LOCK_NB) && resume()) {
            return true;
        }
        // Leave foreign or interrupted files untouched. Try the second slot.
        {
            name = "secondary.log";
            previous = "secondary-previous.log";
            if (mkdirat(dir.fd, "secondary", 0700) && errno != EEXIST) {
                return false;
            }
            lock.reset(openat(dir.fd, "secondary", O_RDONLY | O_DIRECTORY | O_NOFOLLOW));
            if (flock(lock.fd, LOCK_EX | LOCK_NB)) {
                return false;
            }
        }
        return resume();
    }

    bool resume() {
        if (!rotationTarget()) {
            return false;
        }
        out.reset(openat(dir.fd, name, O_RDWR | O_APPEND | O_NONBLOCK | O_NOFOLLOW));
        if (out.fd < 0) {
            return errno == ENOENT && create();
        }
        struct stat st{};
        if (!recognized(out.fd, st)) {
            return false;
        }
        bytes = st.st_size;
        char last{};
        return pread(out.fd, &last, 1, st.st_size - 1) == 1 &&
               (last == '\n' || (++bytes <= limit ? out.append("\n") : rotate()));
    }

    bool emit(const Packet &p, uint64_t repeats = 0) {
        configure(p);
        auto line = std::format(
            "utc_us={} elapsed_us={} session={} attempt={} build={} "
            "{} value={} dropped={} repeats={} display={}x{}@{}mHz sync={} cap={} buffer={}\n",
            p.utcUs, p.elapsedUs, p.id.session, p.id.attempt, SEPTONE_REVISION, p.event.name.data(),
            p.value, p.dropped, repeats, width, height, refresh, sync, cap, frames);
        if (bytes + line.size() > limit && !rotate()) {
            return false;
        }
        bytes += line.size();
        return out.append(line);
    }
};
}

void writeJournal(int socket) {
    Journal log;
    if (!log.openLog()) {
        return;
    }

    Packet p{{}, 0, 0, 0, "", 0};
    Packet last = p;
    uint64_t repeats = 0;
    int64_t first = 0;
    while (recv(socket, &p, sizeof(p), 0) == sizeof(p)) {
        if (!p.dropped && p.id.attempt == last.id.attempt && p.event.name == last.event.name &&
            p.value == last.value && p.elapsedUs - first < 1000000) {
            ++repeats;
            last = p;
            continue;
        }
        if ((repeats && !log.emit(last, repeats)) || !log.emit(p)) {
            return;
        }
        repeats = 0;
        first = p.elapsedUs;
        last = p;
        last.dropped = 0;
    }
    if (repeats) {
        log.emit(last, repeats);
    }
}
}
