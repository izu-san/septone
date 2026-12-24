#include "replay.hpp"
#include "history.hpp"
#include "settings.hpp"
#include <algorithm>
#include <fcntl.h>
#include <fstream>
#include <sstream>
#include <unistd.h>

namespace replay {
namespace fs = std::filesystem;

namespace {
constexpr size_t maxBytes = 64 * 1024 * 1024;

void check(bool ok) {
    if (!ok) {
        throw std::runtime_error("Invalid or incompatible replay");
    }
}

void validate(const Data &d) {
    settings::Options options;
    options.view = d.view;
    check(options.error().empty() && d.utc > 0 && d.utc <= 253402300799LL &&
          d.placement < 16777216 && d.events.size() <= limit && d.choices.size() <= limit);
    for (auto count : d.counts) {
        check(count >= 0);
    }
    int64_t previous = -10000000;
    for (auto e : d.events) {
        check(e.time >= previous && e.time <= 86400000000LL && e.lane >= 0 && e.lane < 8 &&
              (e.direction == 1 || (e.direction == -1 && e.lane == 7)) &&
              (!e.otherHeld || (e.lane == 7 && !e.down)));
        previous = e.time;
    }
}

std::string encode(const std::string &id, const Data &d) {
    validate(d);
    std::ostringstream o;
    auto &v = d.view;
    o << "septone-replay " << id << ' ' << d.utc << ' ' << d.placement << ' ' << d.branch << '\n'
      << v.mode << ' ' << v.duration << ' ' << v.cover << ' ' << v.lift << ' ' << v.sudden << ' '
      << v.lifted << ' ' << v.assist << ' ' << v.offset << ' ' << v.autoTiming << ' ' << v.autoBga
      << ' ' << v.gauge << ' ' << v.shift << ' ' << v.fix << ' ' << v.speed << ' ' << v.bottom
      << '\n';
    for (auto n : d.counts) {
        o << n << ' ';
    }
    o << d.choices.size() << '\n';
    for (auto n : d.choices) {
        o << n << ' ';
    }
    o << d.events.size() << '\n';
    for (auto e : d.events) {
        o << e.time << ' ' << e.lane << ' ' << e.down << ' ' << e.direction << ' ' << e.silent
          << ' ' << e.otherHeld << '\n';
    }
    check(o.good() && o.view().size() + 65 <= maxBytes);
    return o.str();
}
} // namespace

Path path(const Path &root, const std::string &id, int slot) {
    check(id.size() == 64 && id.find_first_not_of("0123456789abcdef") == std::string::npos &&
          slot >= 0 && slot < 4);
    return root / "replays" / (id + "-" + std::to_string(slot + 1) + ".spr");
}

unsigned slots(const Path &root, const std::string &id) {
    unsigned mask = 0;
    for (int i = 0; i < 4; ++i) {
        if (fs::exists(fs::symlink_status(path(root, id, i)))) {
            mask |= 1u << i;
        }
    }

    return mask;
}

int next(unsigned mask, int selected) {
    for (int i = 1; i <= 4; ++i) {
        int slot = (selected + i) % 4;
        if (mask & (1u << slot)) {
            return slot;
        }
    }

    return -1;
}

Data load(const Path &root, const std::string &id, int slot) {
    auto file = path(root, id, slot);
    check(fs::is_regular_file(fs::symlink_status(file)));
    auto size = fs::file_size(file);
    check(size > 65 && size <= maxBytes);
    std::ifstream input(file, std::ios::binary);
    std::string bytes(size, '\0');
    check(bool(input.read(bytes.data(), size)) && input.peek() == EOF);
    auto body = bytes.substr(65);
    check(bytes.substr(0, 65) == history::sha256(body) + "\n");
    std::istringstream in(body);
    std::string format, chart;
    check((in >> format >> chart) && format == "septone-replay" && chart == id);
    Data d;
    auto &v = d.view;
    in >> d.utc >> d.placement >> d.branch >> v.mode >> v.duration >> v.cover >> v.lift >>
        v.sudden >> v.lifted >> v.assist >> v.offset >> v.autoTiming >> v.autoBga >> v.gauge >>
        v.shift >> v.fix >> v.speed >> v.bottom;
    for (auto &n : d.counts) {
        in >> n;
    }
    size_t count{};
    check((in >> count) && count <= limit);
    for (size_t i = 0; i < count; ++i) {
        uint32_t n;
        check(bool(in >> n));
        d.choices.push_back(n);
    }
    check((in >> count) && count <= limit);
    for (size_t i = 0; i < count; ++i) {
        Event e;
        check(bool(in >> e.time >> e.lane >> e.down >> e.direction >> e.silent >> e.otherHeld));
        d.events.push_back(e);
    }
    // Reject noncanonical numbers (including signed unsigned fields) and trailing
    // bytes.
    check(encode(id, d) == body);
    return d;
}

void save(const Path &root, const std::string &id, int slot, const Data &d) {
    auto file = path(root, id, slot);
    auto body = encode(id, d);
    auto bytes = history::sha256(body) + "\n" + body;
    fs::create_directories(file.parent_path());
    auto temp = file.string() + ".XXXXXX";
    int fd = mkstemp(temp.data());
    if (fd < 0) {
        throw std::runtime_error("Cannot create replay");
    }

    struct Pending {
        int fd;
        const char *name;

        ~Pending() {
            if (fd >= 0) {
                close(fd);
            }

            if (name) {
                unlink(name);
            }
        }
    } pending{fd, temp.c_str()};

    size_t pos = 0;
    while (pos < bytes.size()) {
        auto n = write(fd, bytes.data() + pos, bytes.size() - pos);
        if (n <= 0) {
            throw std::runtime_error("Cannot write replay");
        }

        pos += n;
    }

    if (fsync(fd)) {
        throw std::runtime_error("Cannot sync replay");
    }

    pending.fd = -1;
    if (close(fd)) {
        throw std::runtime_error("Cannot close replay");
    }

    fs::rename(temp, file);
    pending.name = nullptr;
    int dir = open(file.parent_path().c_str(), O_DIRECTORY | O_RDONLY);
    if (dir >= 0) {
        fsync(dir);
        close(dir);
    }
}
} // namespace replay
