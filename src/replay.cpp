#include "time_units.hpp"
#include "replay.hpp"
#include "failure.hpp"
#include "history.hpp"
#include "settings.hpp"
#include "storage.hpp"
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
        throw failure::Error(failure::Kind::Replay, "Invalid or incompatible replay");
    }
}

void validate(const Data &d) {
    settings::Options options;
    options.view = d.view;
    check(options.error().empty() && d.utcSeconds > 0 && d.utcSeconds <= 253402300799LL &&
          d.placement < 16777216 && d.events.size() <= limit && d.choices.size() <= limit);
    for (auto count : d.counts) {
        check(count >= 0);
    }
    int64_t previous = -10000000;
    for (auto e : d.events) {
        check(e.timeUs >= previous && e.timeUs <= bms::maxDurationUs && e.lane >= 0 && e.lane < 8 &&
              (e.direction == 1 || (e.direction == -1 && e.lane == 7)) &&
              (!e.otherHeld || (e.lane == 7 && !e.down)));
        previous = e.timeUs;
    }
}

std::string encode(const std::string &id, const Data &d) {
    validate(d);
    std::ostringstream o;
    auto &v = d.view;
    o << "septone-replay " << id << ' ' << d.utcSeconds << ' ' << d.placement << ' ' << d.branch
      << '\n'
      << std::to_underlying(v.mode) << ' ' << v.duration << ' ' << v.cover << ' ' << v.lift << ' '
      << v.sudden << ' ' << v.lifted << ' ' << std::to_underlying(v.assist) << ' ' << v.offset
      << ' ' << v.autoTiming << ' ' << v.autoBga << ' ' << v.gauge << ' ' << v.shift << ' ' << v.fix
      << ' ' << v.speed << ' ' << v.bottom << '\n';
    for (auto n : d.counts) {
        o << n << ' ';
    }
    o << d.choices.size() << '\n';
    for (auto n : d.choices) {
        o << n << ' ';
    }
    o << d.events.size() << '\n';
    for (auto e : d.events) {
        o << e.timeUs << ' ' << e.lane << ' ' << e.down << ' ' << e.direction << ' ' << e.silent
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
    std::error_code ec;
    check(fs::is_regular_file(fs::symlink_status(file, ec)));
    auto size = fs::file_size(file, ec);
    check(!ec && size > 65 && size <= maxBytes);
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
    int mode{}, assist{};
    in >> d.utcSeconds >> d.placement >> d.branch >> mode >> v.duration >> v.cover >> v.lift >>
        v.sudden >> v.lifted >> assist >> v.offset >> v.autoTiming >> v.autoBga >> v.gauge >>
        v.shift >> v.fix >> v.speed >> v.bottom;
    v.mode = bms::Mode(mode);
    v.assist = play::Assist(assist);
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
        check(bool(in >> e.timeUs >> e.lane >> e.down >> e.direction >> e.silent >> e.otherHeld));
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
    const auto parent = file.parent_path();
    storage::replace(file, bytes);
    int dir = open(parent.c_str(), O_DIRECTORY | O_RDONLY | O_CLOEXEC);
    if (dir >= 0) {
        fsync(dir);
        close(dir);
    }
}
} // namespace replay
