#include "storage.hpp"
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <fstream>
#include <stdexcept>
#include <system_error>
#include <unistd.h>
#include <utility>

namespace storage {
namespace fs = std::filesystem;

namespace {
fs::path base(const char *variable, const char *fallback) {
    if (auto value = std::getenv(variable); value && fs::path(value).is_absolute()) {
        return value;
    }

    if (auto home = std::getenv("HOME"); home && fs::path(home).is_absolute()) {
        return fs::path(home) / fallback;
    }

    return {};
}

[[noreturn]] void fail(const char *operation) {
    throw std::system_error(errno, std::generic_category(), operation);
}

class Pending {
    std::string name;
    int fd;

public:
    explicit Pending(const fs::path &file)
        : name(file.string() + ".XXXXXX"), fd(mkostemp(name.data(), O_CLOEXEC)) {
        if (fd < 0) {
            fail("Cannot create temporary file");
        }
    }

    Pending(const Pending &) = delete;
    Pending &operator=(const Pending &) = delete;

    ~Pending() {
        if (fd >= 0) {
            close(fd);
        }
        if (!name.empty()) {
            unlink(name.c_str());
        }
    }

    void finish(std::string_view bytes) {
        while (!bytes.empty()) {
            const auto n = write(fd, bytes.data(), bytes.size());
            if (n < 0 && errno == EINTR) {
                continue;
            }
            if (n < 0) {
                fail("Cannot write temporary file");
            }
            if (n == 0) {
                throw std::runtime_error("Incomplete temporary file write");
            }

            bytes.remove_prefix(n);
        }

        while (fsync(fd) < 0) {
            if (errno != EINTR) {
                fail("Cannot sync temporary file");
            }
        }

        if (close(std::exchange(fd, -1)) < 0) {
            fail("Cannot close temporary file");
        }
    }

    void commit(const fs::path &file, bool existing) {
        if (renameat2(AT_FDCWD, name.c_str(), AT_FDCWD, file.c_str(),
                      existing ? 0 : RENAME_NOREPLACE)) {
            fail("Cannot publish saved file");
        }
        name.clear();
    }
};
}

fs::path configHome() {
    return base("XDG_CONFIG_HOME", ".config");
}

fs::path dataHome() {
    return base("XDG_DATA_HOME", ".local/share");
}

Snapshot snapshot(const fs::path &file, size_t limit) {
    if (file.empty() || limit >= std::string{}.max_size()) {
        throw std::runtime_error("Invalid profile path or size limit");
    }

    const auto status = fs::symlink_status(file);
    if (status.type() == fs::file_type::not_found) {
        return std::nullopt;
    }
    if (!fs::is_regular_file(status)) {
        throw std::runtime_error("Expected a regular profile");
    }

    std::ifstream input(file, std::ios::binary);
    std::string bytes(limit + 1, '\0');
    input.read(bytes.data(), bytes.size());
    if (!input.eof() || input.bad()) {
        throw std::runtime_error("Unreadable or oversized profile");
    }

    bytes.resize(input.gcount());
    return bytes;
}

void replace(const fs::path &file, std::string_view bytes, const std::function<void()> &check) {
    if (file.empty()) {
        throw std::runtime_error("Missing save path");
    }

    Pending pending(file);
    pending.finish(bytes);
    const auto status = fs::symlink_status(file);
    const bool existing = status.type() != fs::file_type::not_found;
    if (existing && (!fs::is_regular_file(status) ||
                     (status.permissions() & fs::perms::owner_write) == fs::perms::none ||
                     access(file.c_str(), W_OK))) {
        throw std::runtime_error("Expected a writable regular file");
    }

    if (check) {
        check();
    }
    pending.commit(file, existing);
}
}
