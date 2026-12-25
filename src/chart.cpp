#include "time_units.hpp"
#include "chart.hpp"
#include "failure.hpp"
#include "lane_random.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <format>
#include <fstream>
#include <limits>
#include <numeric>
#include <random>
#include <stdexcept>

namespace bms {
namespace {
using View = std::string_view;
constexpr size_t maxBytes = 16 * 1024 * 1024;
constexpr Mapping identity{0, 1, 2, 3, 4, 5, 6, 7};

uint32_t draw(std::mt19937 &rng, uint32_t bound) {
    constexpr uint64_t range = uint64_t{1} << 32;
    const auto limit = range - range % bound;
    for (;;) {
        auto x = rng();
        if (x < limit) {
            return x % bound;
        }
    }
}

[[noreturn]] void fail(size_t line, View reason, failure::Kind kind = failure::Kind::Preparation) {
    throw failure::Error(kind, "line " + std::to_string(line) + ": " + std::string(reason));
}

View trim(View s) {
    constexpr View space = " \t\r";
    auto start = s.find_first_not_of(space);
    if (start == View::npos) {
        return {};
    }

    return s.substr(start, s.find_last_not_of(space) - start + 1);
}

char upper(char c) {
    return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
}

template <typename T> std::optional<T> decimal(View s) {
    if (s.starts_with('+')) {
        s.remove_prefix(1);
        if (s.starts_with('-')) {
            return {};
        }
    }

    if (s.empty()) {
        return {};
    }

    T value;
    auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
    if (ec != std::errc{} || end != s.data() + s.size() || !std::isfinite(value)) {
        return {};
    }

    return value;
}

uint32_t number(View s, size_t line) {
    uint32_t value = 0;
    if (!s.empty()) {
        auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
        if (ec == std::errc{} && end == s.data() + s.size() && value) {
            return value;
        }
    }
    fail(line, "expected a positive integer");
}

View nextLine(View &text) {
    auto nl = text.find('\n');
    auto s = trim(text.substr(0, nl));
    text = nl == View::npos ? View{} : text.substr(nl + 1);
    return s;
}

// BASE is file-wide, even when it follows the objects it governs.
int objectBase(View text) {
    int base = 36;
    size_t line = 0;
    while (!text.empty()) {
        ++line;
        auto s = nextLine(text);
        if (s.size() < 5 || !std::ranges::equal(s.substr(0, 5), View("#BASE"), {}, upper)) {
            continue;
        }
        // Longer directive names such as BASEBPM are independent metadata.
        if (s.size() > 5 && upper(s[5]) >= 'A' && upper(s[5]) <= 'Z') {
            continue;
        }

        if (s.size() == 5 || (s[5] != ' ' && s[5] != '\t')) {
            fail(line, "invalid BASE header");
        }

        auto value = number(trim(s.substr(5)), line);
        if (value != 36 && value != 62) {
            fail(line, "unsupported base");
        }
        base = static_cast<int>(value);
    }

    return base;
}

int id(View s, size_t line, int base) {
    if (s.size() != 2) {
        fail(line, "expected a two-character ID");
    }
    int value = 0;
    for (auto c : s) {
        if (base == 36) {
            c = upper(c);
        }
        value *= base;
        if (c >= '0' && c <= '9') {
            value += c - '0';
        } else if (c >= 'A' && c <= 'Z') {
            value += c - 'A' + 10;
        } else if (c >= 'a' && c <= 'z') {
            value += c - 'a' + 36;
        } else {
            fail(line, "invalid object ID");
        }
    }

    return value;
}

struct Frame {
    bool active = true, matched = false, otherwise = false;
    std::optional<uint32_t> choice;
};

class Branches {
    std::mt19937 rng;
    std::vector<Frame> stack{Frame{}};

public:
    explicit Branches(uint32_t seed) : rng(seed) {
    }

    bool active() const {
        return stack.back().active;
    }

    bool balanced() const {
        return stack.size() == 1;
    }

    bool control(View cmd, View arg, size_t line, std::vector<uint32_t> &choices) {
        auto &f = stack.back();
        if (cmd == "RANDOM") {
            auto bound = number(arg, line);
            f.choice = active() ? draw(rng, bound) + 1 : 0;
            if (active()) {
                choices.push_back(*f.choice);
            }
        } else if (cmd == "ENDRANDOM") {
            if (!arg.empty() || !f.choice) {
                fail(line, "unmatched ENDRANDOM");
            }
            f.choice.reset();
        } else if (cmd == "IF") {
            if (!f.choice || stack.size() > 256) {
                fail(line, "IF without RANDOM or too deep");
            }
            bool match = *f.choice == number(arg, line);
            stack.push_back({f.active && match, match, false, {}});
        } else if (cmd == "ELSEIF" || cmd == "ELSE" || cmd == "ENDIF") {
            if (balanced() || f.choice) {
                fail(line, "unbalanced branch");
            }

            if (cmd != "ELSEIF" && !arg.empty()) {
                fail(line, "unexpected branch argument");
            }

            if (cmd == "ENDIF") {
                stack.pop_back();
                return true;
            }

            if (f.otherwise) {
                fail(line, "branch after ELSE");
            }

            auto &parent = stack[stack.size() - 2];
            f.otherwise = cmd == "ELSE";
            bool match = f.otherwise || *parent.choice == number(arg, line);
            f.active = parent.active && !f.matched && match;
            f.matched |= match;
        } else if (cmd == "SETRANDOM" || cmd == "SWITCH" || cmd == "SETSWITCH" || cmd == "CASE" ||
                   cmd == "SKIP" || cmd == "DEF" || cmd == "ENDSW" || cmd == "ENDSWITCH") {
            fail(line, "unsupported branch directive");
        } else {
            return false;
        }

        return true;
    }
};

struct Object {
    Position pos;
    int lane, sound;
    bool hold;
    size_t line;
};

bool before(const Object &a, const Object &b) {
    auto x = a.pos, y = b.pos;
    if (x.measure != y.measure) {
        return x.measure < y.measure;
    }

    auto left = uint64_t{x.numerator} * y.denominator;
    auto right = uint64_t{y.numerator} * x.denominator;
    return left == right ? a.lane < b.lane : left < right;
}

struct Timing {
    struct Event {
        Position pos;
        char kind;
        int value;
        size_t line;
        std::optional<size_t> note;
        int lane = -1;
        int64_t playbackUs = 0;
    };

    double bpm = 0;
    std::array<double, 1000> scale;
    std::map<int, double> tempos, stops, rates;
    std::vector<Event> events;

    Timing() {
        scale.fill(1);
    }

    static double decimal(View s, size_t line, bool zero = false) {
        double x;
        if (!s.empty()) {
            auto [p, err] = std::from_chars(s.data(), s.data() + s.size(), x);
            if (err == std::errc{} && p == s.end() && std::isfinite(x) &&
                (x > 0 || (zero && x == 0))) {
                return x;
            }
        }
        fail(line, "invalid timing value");
    }

    void header(View cmd, View raw, View arg, int base, size_t line) {
        if (cmd.starts_with("SCROLL")) {
            if (cmd.size() != 8) {
                fail(line, "invalid SCROLL ID");
            }

            auto rate = decimal(arg, line, true);
            if (rate > 100) {
                fail(line, "unsupported SCROLL rate");
            }
            rates[id(raw.substr(6, 2), line, base)] = rate;
        } else if (cmd.starts_with("SPEED")) {
            fail(line, "unsupported SPEED");
        } else if (cmd == "BPM") {
            bpm = decimal(arg, line);
        } else if (cmd.starts_with("BPM") && cmd.size() == 5) {
            tempos[id(raw.substr(3, 2), line, base)] = decimal(arg, line);
        } else if (cmd.starts_with("STOP") && cmd.size() == 6) {
            stops[id(raw.substr(4, 2), line, base)] = decimal(arg, line, true);
        }
    }

    // Called after channel() validates the measure prefix.
    void add(View s, int base, size_t line) {
        auto data = trim(s.substr(6));
        bool rests =
            !data.empty() && data.size() % 2 == 0 && data.find_first_not_of('0') == View::npos;
        char kind = s[4];
        int lane = -1;
        if (upper(s[3]) == 'S' && upper(s[4]) == 'C') {
            kind = 'S';
        } else if (upper(s[3]) == 'S' && upper(s[4]) == 'P') {
            if (rests) {
                return;
            }

            fail(line, "unsupported SP");
        } else if (s[3] == '3' || upper(s[3]) == 'D') {
            if (rests) {
                return;
            }

            auto index = View("12345896").find(s[4]);
            if (index == View::npos) {
                fail(line, "unsupported event lane");
            }
            lane = int(index);
            kind = s[3] == '3' ? 'H' : 'D';
        } else if (s[3] != '0' || !View("12346789").contains(s[4])) {
            return;
        }

        uint32_t bar = 0;
        std::from_chars(s.data(), s.data() + 3, bar);
        if (kind == '2') {
            scale[bar] = decimal(data, line);
            return;
        }

        if (View("467").contains(kind) &&
            (data.empty() || data.size() % 2 ||
             data.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJ"
                                    "KLMNOPQRSTUVWXYZ") != View::npos)) {
            std::fprintf(stderr, "Warning: line %zu: invalid BGA channel omitted\n", line);
            return;
        }

        if (data.empty() || data.size() % 2) {
            fail(line, "invalid timing channel length");
        }
        uint32_t count = data.size() / 2;
        for (uint32_t i = 0; i < count; i++) {
            auto pair = data.substr(i * 2, 2);
            int value = 0;
            if (kind == '3') {
                if (pair.find_first_not_of("0123456789abcdefABCDEF") != View::npos) {
                    fail(line, "invalid hex BPM");
                }

                std::from_chars(pair.data(), pair.data() + 2, value, 16);
            } else {
                value = id(pair, line, kind == 'D' ? 36 : base);
            }

            if (!value) {
                continue;
            }

            if (events.size() >= 1000000) {
                fail(line, "too many timeline events");
            }
            events.push_back({{bar, i, count}, kind, value, line, {}, lane});
        }
    }

    // Section creates timing rows first, then fills objects in channel
    // declaration order. The preceding cached section affects truncation at
    // exact millisecond boundaries. Keep this clock out of audio and judging.
    void shuffleClock(Chart &chart, double initial, const std::vector<Object> &objects) {
        struct Point {
            double us, bpm, stop = 0;
        };

        Point base{0, initial};
        double section = 0;
        size_t next = 0, object = 0;
        for (size_t bar = 0; next < events.size(); ++bar) {
            std::map<double, Point> rows{{section, base}};
            auto point = [&](double at) -> Point & {
                auto it = rows.lower_bound(at);
                if (it != rows.end() && it->first == at) {
                    return it->second;
                }

                auto [start, prev] = *std::prev(it);
                prev.us += prev.stop;
                prev.stop = 0;
                prev.us += (at - start) * 240000000. / prev.bpm;
                return rows.emplace_hint(it, at, prev)->second;
            };
            std::vector<Event *> channels;
            auto position = [&](Position p) {
                return section + scale[bar] * (double(p.numerator) / p.denominator);
            };
            while (next < events.size() && events[next].pos.measure == bar) {
                auto &e = events[next++];
                if (e.note) {
                    e.line = objects.at(object++).line;
                }

                if (!View("389S").contains(e.kind)) {
                    channels.push_back(&e);
                    continue;
                }

                auto &p = point(position(e.pos));
                if (e.kind == '3') {
                    p.bpm = e.value;
                }

                if (e.kind == '8') {
                    p.bpm = tempos.at(e.value);
                }

                if (e.kind == '9') {
                    p.stop = std::trunc(240000000. * (stops.at(e.value) / 192) / p.bpm);
                }
            }

            std::stable_sort(channels.begin(), channels.end(),
                             [](auto a, auto b) { return a->line < b->line; });
            for (auto e : channels) {
                double time = point(position(e->pos)).us;
                if (std::isfinite(time) && time >= 0 && time <= bms::maxDurationUs &&
                    int64_t(time) / 1000 != e->playbackUs / 1000) {
                    chart.shuffleMillis[e->playbackUs] = int64_t(time) / 1000;
                }
            }
            section += scale[bar];
            if (next < events.size()) {
                base = point(section);
            }
        }
    }

    void finish(Chart &chart, const std::vector<Object> &objects) {
        if (!bpm) {
            throw std::runtime_error("missing BPM");
        }

        for (size_t i = 0; i < chart.notes.size(); i++) {
            auto &n = chart.notes[i];
            events.push_back({n.start, 'P', n.sound, 0, i});
            if (n.end) {
                events.push_back({*n.end, 'R', n.release, 0, i});
            }
        }

        std::stable_sort(events.begin(), events.end(), [](auto &a, auto &b) {
            auto x = a.pos, y = b.pos;
            if (x.measure != y.measure) {
                return x.measure < y.measure;
            }

            auto l = uint64_t(x.numerator) * y.denominator,
                 r = uint64_t(y.numerator) * x.denominator;
            auto rank = [](char c) { return c == '9' ? 2 : c == '8' || c == '3' ? 1 : 0; };
            return l == r ? rank(a.kind) < rank(b.kind) : l < r;
        });
        chart.times.resize(chart.notes.size());
        chart.tempo.push_back({0, bpm});
        double us = 0, prev = 0;
        uint32_t bar = 0;
        for (auto &e : events) {
            auto advance = [&](double bars) {
                us += bars * 240000000 / bpm;
                if (!std::isfinite(us) || us > bms::maxDurationUs) {
                    fail(e.line, "timeline exceeds 24 hours");
                }
            };
            while (bar < e.pos.measure) {
                advance((1 - prev) * scale[bar++]);
                prev = 0;
            }
            double pos = double(e.pos.numerator) / e.pos.denominator;
            advance((pos - prev) * scale[bar]);
            prev = pos;
            e.playbackUs = std::llround(us);
            if (e.lane >= 0) {
                bool mine = e.kind == 'D';
                chart.events.push_back(
                    {std::llround(us), e.lane, mine ? 0 : e.value, mine ? double(e.value) : 0.});
            } else if (e.kind == 'S') {
                if (!rates.contains(e.value)) {
                    fail(e.line, "undefined SCROLL ID");
                }
                chart.rates.emplace_back(std::llround(us), rates.at(e.value));
            } else if (e.kind == '3') {
                bpm = e.value;
                chart.tempo.push_back({std::llround(us), bpm});
            } else if (e.kind == '8' || e.kind == '9') {
                auto &table = e.kind == '8' ? tempos : stops;
                if (!table.contains(e.value)) {
                    fail(e.line, "undefined timing ID");
                }

                if (e.kind == '8') {
                    bpm = table.at(e.value);
                } else {
                    chart.tempo.push_back({std::llround(us), 0});
                    advance(table.at(e.value) / 192);
                }
                chart.tempo.push_back({std::llround(us), bpm});
            } else if (auto track = View("476").find(e.kind); track != View::npos) {
                chart.visuals.push_back({std::llround(us), int(track), uint32_t(e.value)});
            } else {
                if (e.note) {
                    auto &times = chart.times[*e.note];
                    if (e.kind == 'R') {
                        times.endUs = std::llround(us);
                    } else {
                        times.startUs = std::llround(us);
                    }
                }

                if (e.value) {
                    chart.timed.push_back(
                        {e.value, e.note, e.kind == 'R', std::llround(us), 0, {}});
                }
            }
        }
        shuffleClock(chart, chart.tempo.front().bpm, objects);
    }
};

void channel(View s, size_t line, int base, std::vector<Object> &objects) {
    if (s.size() < 6 || s[5] != ':') {
        fail(line, "malformed measure");
    }
    uint32_t measure = 0;
    auto result = std::from_chars(s.data(), s.data() + 3, measure);
    if (result.ptr != s.data() + 3 || result.ec != std::errc{}) {
        fail(line, "invalid measure");
    }

    if (View("246E").contains(upper(s[3])) && s[4] >= '1' && s[4] <= '9') {
        auto data = trim(s.substr(6));
        if (data.size() % 2) {
            fail(line, "invalid second player channel length", failure::Kind::UnsupportedMode);
        }

        if (data.find_first_not_of('0') != View::npos) {
            fail(line, "unsupported second player", failure::Kind::UnsupportedMode);
        }

        return;
    }

    if (s[3] != '1' && s[3] != '5') {
        return;
    }

    auto lane = View("12345896").find(s[4]);
    if (lane == View::npos) {
        return;
    }

    auto data = trim(s.substr(6));
    if (data.empty() || data.size() % 2) {
        fail(line, "invalid channel length");
    }
    uint32_t count = data.size() / 2;
    for (uint32_t i = 0; i < count; ++i) {
        auto sound = id(data.substr(i * 2, 2), line, base);
        if (!sound) {
            continue;
        }

        if (objects.size() >= 1000000) {
            fail(line, "too many playable objects");
        }

        auto g = std::gcd(i, count);
        objects.push_back(
            {{measure, i / g, count / g}, static_cast<int>(lane), sound, s[3] == '5', line});
    }
}

std::vector<Note> pairNotes(std::vector<Object> &objects, int marker) {
    std::ranges::sort(objects, before);
    std::vector<Note> notes;
    std::array<const Object *, 8> last{};
    std::array<size_t, 8> index{};
    std::array<bool, 8> open{};
    for (const auto &o : objects) {
        int lane = o.lane;
        auto prev = last[lane];
        if (prev && o.pos == prev->pos) {
            fail(o.line, "lane collision");
        }
        bool tail = !o.hold && o.sound == marker;
        if (open[lane]) {
            if (!o.hold) {
                fail(o.line, "overlapping hold");
            }

            auto &note = notes[index[lane]];
            note.end = o.pos;
            if (note.sound != o.sound) {
                note.release = o.sound;
            }
            open[lane] = false;
        } else if (tail) {
            if (!prev || notes[index[lane]].end) {
                fail(o.line, "unpaired LNOBJ");
            }
            notes[index[lane]].end = o.pos;
        } else {
            index[lane] = notes.size();
            notes.push_back({o.pos, lane, o.sound, {}});
            open[lane] = o.hold;
        }
        last[lane] = &o;
    }

    for (int lane = 0; lane < 8; ++lane) {
        if (open[lane]) {
            fail(last[lane]->line, "unclosed hold");
        }
    }

    if (!last[5] && !last[6]) {
        throw failure::Error(failure::Kind::UnsupportedMode, "no visible seven-key evidence");
    }

    return notes;
}
} // namespace

std::string ChartRules::label() const {
    return std::format("Rank {}%   TOTAL {}", rank, total);
}

void ChartRules::resolve(std::size_t heads, std::size_t rankLine) {
    const double base = std::max(260., 7.605 * heads / (0.01 * heads + 6.5));
    const int value = rawRank.value_or(kind == RankKind::Bmson ? 100 : 2);
    if (kind == RankKind::DefExRank) {
        if (value <= 0 || value > std::numeric_limits<int>::max() / 75) {
            fail(rankLine, "DEFEXRANK exceeds reference arithmetic range");
        }
        rank = value * 75 / 100;
    } else if (value < 0) {
        rank = 75;
    } else {
        rank = value < 5 ? (value + 1) * 25 : value;
    }
    total = rawTotal.value_or(base);
    if (kind == RankKind::Bmson) {
        total = rawTotal && *rawTotal > 0 ? *rawTotal / 100. * base : base;
    }

    if (!std::isfinite(total) || total <= 0) {
        throw std::runtime_error("chart total outside representable range");
    }
}

Chart parse(View text, uint32_t branchSeed, bool playback, Hold fallback) {
    if (text.size() > maxBytes) {
        throw std::runtime_error("chart exceeds 16 MiB");
    }

    while (text.ends_with('\0')) {
        text.remove_suffix(1);
    }

    if (text.contains('\0')) {
        throw std::runtime_error("embedded NUL");
    }

    if (text.starts_with("\xef\xbb\xbf")) {
        text.remove_prefix(3);
    }
    const int base = objectBase(text);
    Chart chart;
    Timing timing;
    Branches branches(branchSeed);
    std::vector<Object> objects;
    int marker = 0;
    Hold type = fallback;
    size_t rankLine = 0, invalidModeLine = 0;
    size_t line = 0;
    while (!text.empty()) {
        ++line;
        auto s = nextLine(text);
        if (!s.starts_with('#')) {
            continue;
        }

        s.remove_prefix(1);
        if (s.empty()) {
            continue;
        }

        if (s.front() >= '0' && s.front() <= '9') {
            if (branches.active()) {
                channel(s, line, base, objects);
                if (playback) {
                    timing.add(s, base, line);
                }
            }
            continue;
        }

        auto split = s.find_first_of(" \t");
        std::string cmd(s.substr(0, split));
        std::ranges::transform(cmd, cmd.begin(), upper);
        auto arg = split == View::npos ? View{} : trim(s.substr(split));
        if (branches.control(cmd, arg, line, chart.choices) || !branches.active()) {
            continue;
        }

        if (cmd == "TITLE") {
            chart.title = arg;
        } else if (cmd == "PREVIEW") {
            chart.preview = arg;
        } else if (cmd == "SUBTITLE") {
            chart.subtitle = arg;
        } else if (cmd == "ARTIST") {
            chart.artist = arg;
        } else if (cmd == "SUBARTIST") {
            chart.subartist = arg;
        } else if (cmd == "GENRE") {
            chart.genre = arg;
        } else if (cmd == "STAGEFILE") {
            chart.stageFile = arg;
        } else if (cmd == "PLAYLEVEL" || cmd == "DIFFICULTY") {
            if (auto n = decimal<int>(arg); n && *n >= 0 && *n <= 999) {
                (cmd == "PLAYLEVEL" ? chart.level : chart.difficulty) = *n;
            }
        } else if (cmd == "RANK" || cmd == "DEFEXRANK") {
            auto rank = decimal<int>(arg);
            if (rank && *rank >= 0 && (cmd == "RANK" ? *rank <= 4 : *rank > 0)) {
                chart.rules.kind = cmd == "RANK" ? RankKind::Rank : RankKind::DefExRank;
                chart.rules.rawRank = rank;
                rankLine = line;
            }
        } else if (cmd == "TOTAL") {
            if (auto total = decimal<double>(arg); total && *total > 0) {
                chart.rules.rawTotal = total;
            }
        } else if (cmd == "LNMODE") {
            if (auto mode = decimal<int>(arg); mode && *mode >= 0 && *mode <= 3) {
                type = *mode == 0 ? fallback : Hold(*mode);
            } else {
                invalidModeLine = line;
            }
        }

        if (playback) {
            timing.header(cmd, s, arg, base, line);
        }

        if (playback && cmd.starts_with("BMP") && cmd.size() == 5) {
            chart.images[id(s.substr(3, 2), line, base)] = arg;
        }
        // WAVCMD and other extended metadata are not two-digit WAV definitions.
        if (cmd.starts_with("WAV") && cmd.size() > 5 &&
            std::ranges::all_of(View(cmd).substr(3), [](char c) { return c >= 'A' && c <= 'Z'; })) {
            continue;
        }

        if (cmd.starts_with("WAV")) {
            int sound = id(s.substr(0, split).substr(3), line, base);
            if (arg.empty()) {
                fail(line, "empty WAV name");
            }
            chart.wav[sound] = arg;
        } else if (cmd == "LNOBJ") {
            marker = id(arg, line, base);
            if (!marker) {
                fail(line, "invalid LNOBJ");
            }
        } else if (cmd == "PLAYER") {
            uint32_t player =
                !arg.empty() && arg.find_first_not_of('0') == View::npos ? 0 : number(arg, line);
            if (player > 3) {
                fail(line, "unsupported PLAYER value");
            }
            chart.playerWarning = player != 1;
        } else if (cmd == "LNTYPE" && number(arg, line) != 1) {
            fail(line, "unsupported hold type");
        }
    }

    if (!branches.balanced()) {
        fail(line, "unterminated IF");
    }
    chart.notes = pairNotes(objects, marker);
    for (auto &note : chart.notes) {
        if (note.end) {
            if (invalidModeLine) {
                fail(invalidModeLine, "invalid LNMODE for a chart with holds");
            }
            note.type = type;
        }
    }
    chart.rules.resolve(chart.rules.count(chart.notes), rankLine);
    if (playback) {
        timing.finish(chart, objects);
    }
    chart.validateEvents();
    return chart;
}

void Chart::validateEvents() {
    if (events.empty()) {
        return;
    }

    auto order = [](auto &e) { return std::tuple(e.timeUs, e.lane, e.damage > 0); };
    std::ranges::sort(events, {}, order);
    std::array<int64_t, 8> occupied;
    occupied.fill(-1);
    size_t next = 0;
    const LaneEvent *previous = nullptr;
    for (auto &event : events) {
        while (next < notes.size() && times.at(next).startUs <= event.timeUs) {
            auto [head, tail] = times[next];
            occupied.at(notes[next++].lane) = tail.value_or(head);
        }

        if ((previous && order(*previous) == order(event)) ||
            (event.damage && occupied.at(event.lane) >= event.timeUs)) {
            throw std::runtime_error(std::format("conflicting lane event on lane {} at {} us",
                                                 event.lane + 1, event.timeUs));
        }
        previous = &event;
    }
}

Source source(const std::filesystem::path &path) {
    auto ext = path.extension().string();
    std::ranges::transform(ext, ext.begin(), upper);
    if (ext != ".BMS" && ext != ".BME" && ext != ".BML" && ext != ".BMSON") {
        throw failure::Error(failure::Kind::UnsupportedMode, "unsupported chart extension");
    }

    std::ifstream input(path, std::ios::binary);
    if (!input) {
        std::error_code ec;
        const bool missing = !std::filesystem::exists(path, ec) && !ec;
        throw failure::Error(missing ? failure::Kind::Missing : failure::Kind::Preparation,
                             "cannot open chart");
    }

    std::string data;
    char block[65536];
    while (input.read(block, sizeof(block)) || input.gcount()) {
        if (data.size() + input.gcount() > maxBytes) {
            throw std::runtime_error("chart exceeds 16 MiB");
        }

        data.append(block, input.gcount());
    }

    if (input.bad() || !input.eof()) {
        throw std::runtime_error("cannot read chart");
    }

    return {std::move(data), ext == ".BMSON"};
}

Chart Source::decode(uint32_t seed, bool playback, Hold fallback) const {
    return bmson ? parseBmson(bytes, fallback) : parse(bytes, seed, playback, fallback);
}

Chart load(const std::filesystem::path &path, uint32_t seed, bool playback) {
    return source(path).decode(seed, playback);
}

Mapping layout(Mode mode, uint32_t laneSeed) {
    auto m = identity;
    if (mode == Mode::Mirror) {
        std::reverse(m.begin(), m.begin() + 7);
    }

    if (mode == Mode::Rotate) {
        LaneRandom random(laneSeed);
        const int step = random.pick(2) ? 1 : 6;
        const int from = random.pick(6) + (step == 1);
        for (int i = 0; i < 7; ++i) {
            m[(from + i * step) % 7] = i;
        }

        return m;
    }

    if (mode == Mode::Random || mode == Mode::RandomEx) {
        const int count = mode == Mode::Random ? 7 : 8;
        LaneRandom rng(laneSeed);
        auto available = identity;
        for (int dest = 0; dest < count; ++dest) {
            int index = rng.pick(count - dest);
            m[available[index]] = dest;
            std::move(available.begin() + index + 1, available.begin() + count - dest,
                      available.begin() + index);
        }
    }

    return m;
}

std::vector<Note> place(const Chart &chart, const Mapping &mapping) {
    if (mapping[7] != 7 || !std::ranges::is_permutation(mapping, identity)) {
        throw std::invalid_argument("invalid lane mapping");
    }

    auto notes = chart.notes;
    for (auto &note : notes) {
        note.lane = mapping.at(note.lane);
    }

    return notes;
}
} // namespace bms
