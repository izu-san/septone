#include "time_units.hpp"
#include "chart.hpp"
#include "failure.hpp"
#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>
#include <nlohmann/json.hpp>
#include <numeric>
#include <set>
#include <stdexcept>

namespace bms {
namespace {
using Json = nlohmann::json;
constexpr uint32_t maxPulse = 2147483647;

[[noreturn]] void invalid(std::string reason) {
    throw std::runtime_error("bmson: " + reason);
}

Json document(std::string_view data) {
    if (data.size() > 16 * 1024 * 1024 || data.contains('\0')) {
        invalid("invalid input size or NUL");
    }

    std::vector<std::set<std::string>> fields;
    size_t values = 0;
    return Json::parse(data, [&](int depth, Json::parse_event_t event, Json &value) {
        using E = Json::parse_event_t;
        if (event == E::object_start || event == E::array_start || event == E::value) {
            if (depth >= 32 || ++values > 1000000) {
                invalid("JSON nesting or value limit exceeded");
            }
        }

        if (event == E::object_start) {
            fields.emplace_back();
        }

        if (event == E::object_end) {
            fields.pop_back();
        }

        if (event == E::key && !fields.back().insert(value.get<std::string>()).second) {
            invalid("duplicate JSON field");
        }

        if (value.is_string() && value.get_ref<const std::string &>().contains('\0')) {
            invalid("embedded NUL");
        }

        return true;
    });
}

const Json &array(const Json &obj, const char *name, bool required = false) {
    static const Json empty = Json::array();
    if (!obj.is_object()) {
        invalid(std::string("expected object containing ") + name);
    }

    if (!required && (!obj.contains(name) || obj.at(name).is_null())) {
        return empty;
    }

    const auto &a = obj.at(name);
    if (!a.is_array()) {
        invalid(std::string("expected array: ") + name);
    }

    return a;
}

uint32_t integer(const Json &obj, const char *name) {
    const auto &v = obj.at(name);
    if (!v.is_number_integer() || v < 0 || v > maxPulse) {
        invalid(std::string("invalid integer: ") + name);
    }

    return v.get<uint32_t>();
}

int signedField(const Json &obj, const char *name) {
    const auto &v = obj.at(name);
    if (!v.is_number_integer() || v.get<double>() < -2147483648. || v.get<double>() > 2147483647.) {
        invalid(std::string("expected signed 32-bit integer: ") + name);
    }

    return v.get<int>();
}

bool flag(const Json &obj, const char *name) {
    if (!obj.contains(name)) {
        return false;
    }

    if (!obj.at(name).is_boolean()) {
        invalid(std::string("expected boolean: ") + name);
    }

    return obj.at(name).get<bool>();
}

double tempo(const Json &obj, const char *name) {
    const auto &v = obj.at(name);
    if (!v.is_number() || v < 1 || v > 10000) {
        invalid(std::string("invalid tempo: ") + name);
    }

    return v.get<double>();
}

std::string asset(const Json &obj) {
    auto s = obj.at("name").get<std::string>();
    std::replace(s.begin(), s.end(), '\\', '/');
    if (s.empty() || s.front() == '/' || s.contains(':') || ("/" + s + "/").contains("/../")) {
        invalid("invalid asset name");
    }

    return s;
}

struct PulsePoint {
    std::optional<double> bpm;
    std::optional<uint32_t> stop;
    int64_t timeUs = 0;
};

enum class VisualKind { Main, Layer, Poor };

struct Visual {
    uint32_t pulse, id;
    VisualKind kind;
};

struct PulseTimeline {
    uint32_t resolution;
    double initialBpm;
    bool implicitLines;
    std::vector<uint32_t> lines;
    std::map<uint32_t, PulsePoint> points;

    struct Rate {
        uint32_t pulse;
        double multiplier;
    };

    struct Event {
        uint32_t pulse;
        int lane, sound;
        double damage;
    };

    std::vector<Rate> rates;
    std::vector<Event> events;
    std::map<uint32_t, std::string> images;
    std::vector<Visual> visuals;
};

void timing(const Json &root, PulseTimeline &p) {
    const auto &info = root.at("info");
    p.initialBpm = tempo(info, "init_bpm");
    p.resolution = 240;
    if (info.contains("resolution") && !info.at("resolution").is_null()) {
        auto value = integer(info, "resolution");
        if (value > 1000000) {
            invalid("resolution too large");
        }

        if (value) {
            p.resolution = value;
        }
    }
    p.points[0];
    p.implicitLines = !root.contains("lines") || root.at("lines").is_null();
    for (auto &line : array(root, "lines")) {
        auto pulse = integer(line, "y");
        p.points[pulse];
        p.lines.push_back(pulse);
    }

    std::ranges::sort(p.lines);
    if (std::adjacent_find(p.lines.begin(), p.lines.end()) != p.lines.end()) {
        invalid("duplicate line");
    }

    for (auto &event : array(root, "bpm_events")) {
        auto &point = p.points[integer(event, "y")];
        if (point.bpm) {
            invalid("duplicate BPM event");
        }
        point.bpm = tempo(event, "bpm");
    }

    for (auto &event : array(root, "stop_events")) {
        auto &point = p.points[integer(event, "y")];
        if (point.stop) {
            invalid("duplicate stop event");
        }
        point.stop = integer(event, "duration");
    }
}

void visuals(const Json &root, PulseTimeline &p) {
    if (!root.contains("bga") || root.at("bga").is_null()) {
        return;
    }

    const auto &bga = root.at("bga");
    for (auto &header : array(bga, "bga_header")) {
        if (!p.images.emplace(integer(header, "id"), asset(header)).second) {
            invalid("duplicate BGA id");
        }
    }

    auto add = [&](const char *key, VisualKind kind) {
        for (auto &event : array(bga, key)) {
            auto y = integer(event, "y"), id = integer(event, "id");
            if (!p.images.contains(id)) {
                invalid("unknown BGA id " + std::to_string(id));
            }
            p.points[y];
            p.visuals.push_back({y, id, kind});
        }
    };
    add("bga_events", VisualKind::Main);
    add("layer_events", VisualKind::Layer);
    add("poor_events", VisualKind::Poor);
    std::ranges::stable_sort(p.visuals, {}, &Visual::pulse);
}

void extras(const Json &root, PulseTimeline &p, Chart &chart) {
    if (!array(root, "speed_events").empty()) {
        invalid("unsupported speed_events");
    }

    for (auto &event : array(root, "scroll_events")) {
        auto y = integer(event, "y");
        auto &rate = event.at("rate");
        if (!rate.is_number() || rate < 0 || rate > 100) {
            invalid("unsupported scroll rate");
        }
        p.points[y];
        p.rates.emplace_back(y, rate.get<double>());
    }

    std::ranges::stable_sort(p.rates, {}, &PulseTimeline::Rate::pulse);
    for (bool mine : {false, true}) {
        for (auto &sc : array(root, mine ? "mine_channels" : "key_channels")) {
            int channel = int(chart.wav.size()) + 1;
            chart.wav.emplace(channel, asset(sc));
            for (auto &note : array(sc, "notes", true)) {
                auto x = integer(note, "x"), y = integer(note, "y");
                if (!x || x > 8) {
                    invalid("unsupported event lane");
                }
                double damage = 0;
                if (mine) {
                    auto &d = note.at("damage");
                    if (!d.is_number() || d <= 0 || d > 1295) {
                        invalid("invalid mine damage");
                    }
                    damage = d.get<double>();
                }
                p.points[y];
                p.events.push_back({y, int(x) - 1, channel, damage});
            }
        }
    }
}

void publish(PulseTimeline &p, Chart &chart) {
    auto &info = chart.bmson.emplace(p.resolution, p.implicitLines, std::vector<int64_t>{});
    for (auto pulse : p.lines) {
        info.linesUs.push_back(p.points.at(pulse).timeUs);
    }
    chart.images = std::move(p.images);
    for (auto v : p.visuals) {
        chart.visuals.push_back({p.points.at(v.pulse).timeUs, int(v.kind), v.id});
    }
    for (auto e : p.events) {
        chart.events.push_back({p.points.at(e.pulse).timeUs, e.lane, e.sound, e.damage});
    }
    for (auto r : p.rates) {
        chart.rates.emplace_back(p.points.at(r.pulse).timeUs, r.multiplier);
    }

    double bpm = p.initialBpm;
    chart.tempo.push_back({0, bpm});
    for (auto it = p.points.begin(); it != p.points.end(); ++it) {
        const auto &point = it->second;
        if (point.bpm) {
            bpm = *point.bpm;
            chart.tempo.push_back({point.timeUs, bpm});
        }

        if (point.stop) {
            chart.tempo.push_back({point.timeUs, 0});
            int64_t resumeUs =
                point.timeUs + std::llround(60000000.L * *point.stop / (bpm * p.resolution));
            if (auto next = std::next(it); next != p.points.end()) {
                resumeUs = std::min(resumeUs, next->second.timeUs);
            }
            chart.tempo.push_back({resumeUs, bpm});
        }
    }
}

void stamp(PulseTimeline &p) {
    double bpm = p.initialBpm;
    long double elapsed = 0;
    uint32_t prev = 0;
    auto duration = [&](uint32_t pulses) { return 60000000.L * pulses / (bpm * p.resolution); };
    for (auto &[y, point] : p.points) {
        elapsed += duration(y - prev);
        point.timeUs = std::llround(elapsed);
        if (point.bpm) {
            bpm = *point.bpm;
        }

        if (point.stop) {
            elapsed += duration(*point.stop);
        }

        if (elapsed > bms::maxDurationUs) {
            invalid("timeline exceeds 24 hours");
        }
        prev = y;
    }
}

struct Trigger {
    uint32_t y, end;
    int lane, channel;
    bool continuation, release;
    Hold hold;
};

std::vector<Trigger> triggers(const Json &root, PulseTimeline &p, Chart &chart, Hold fallback) {
    std::vector<Trigger> result;
    const auto &info = root.at("info");
    int channel = 0;
    for (auto &sc : array(root, "sound_channels", true)) {
        chart.wav.emplace(++channel, asset(sc));
        for (auto &note : array(sc, "notes", true)) {
            auto y = integer(note, "y");
            auto x = note.at("x").is_null() ? 0 : integer(note, "x");
            auto length = note.contains("l") ? integer(note, "l") : 0;
            Hold hold = Hold::LN;
            if (length) {
                const int type = note.contains("t") ? signedField(note, "t") : 0;
                int effective = type;
                if ((type < 1 || type > 3) && info.contains("ln_type")) {
                    effective = signedField(info, "ln_type");
                }
                hold = effective >= 1 && effective <= 3 ? Hold(effective) : fallback;
            }

            auto tail = uint64_t{y} + length;
            bool up = flag(note, "up");
            if (x > 8 || tail > maxPulse || (up && length) || (!x && (up || length))) {
                invalid("invalid note at pulse " + std::to_string(y));
            }
            p.points[y];
            p.points[tail];
            result.push_back({y, static_cast<uint32_t>(tail), static_cast<int>(x) - 1, channel,
                              flag(note, "c"), up, hold});
        }
    }
    // Input is channel-major. Stability keeps each simultaneous group contiguous.
    std::ranges::stable_sort(result, {}, &Trigger::y);
    return result;
}

Position grid(uint32_t y, uint32_t resolution) {
    uint32_t width = 4 * resolution, g = std::gcd(y, width);
    return {y / width, (y % width) / g, width / g};
}

void assemble(const std::vector<Trigger> &input, const PulseTimeline &p, Chart &chart) {

    struct Lane {
        uint32_t start, end;
        size_t note;
    };

    std::array<std::optional<Lane>, 8> lanes{};

    struct Channel {
        size_t first;
        bool continuation;
    };

    std::vector<std::optional<Channel>> channels(chart.wav.size() + 1);
    for (const auto &t : input) {
        SoundEvent e{t.channel, {}, t.release, p.points.at(t.y).timeUs, 0, {}};
        if (t.lane >= 0) {
            auto &lane = lanes[t.lane];
            if (t.release) {
                if (!lane || lane->start == lane->end || lane->end != t.y) {
                    invalid("unmatched release at pulse " + std::to_string(t.y));
                }

                auto &n = chart.notes[lane->note];
                if (!n.release) {
                    n.release = t.channel;
                }
            } else if (!lane || t.y > lane->end) {
                lane = Lane{t.y, t.end, chart.notes.size()};
                Note n{grid(t.y, p.resolution), t.lane, t.channel, {}};
                if (t.end > t.y) {
                    n.end = grid(t.end, p.resolution);
                }
                n.type = t.hold;
                chart.notes.push_back(n);
                chart.times.emplace_back(e.timeUs, n.end ? std::optional(p.points.at(t.end).timeUs)
                                                         : std::nullopt);
            } else if (t.y != lane->start || t.end != lane->end ||
                       chart.notes[lane->note].type != t.hold) {
                invalid("overlapping notes at pulse " + std::to_string(t.y));
            }
            e.note = lane->note;
        }

        auto &last = channels[t.channel];
        if (!last && t.continuation) {
            invalid("continuation without predecessor");
        }

        if (last && input[last->first].y == t.y) {
            if (last->continuation != t.continuation) {
                invalid("conflicting continuations");
            }
            e.offsetUs = chart.timed[last->first].offsetUs;
        } else {
            if (t.continuation) {
                const auto &prev = chart.timed[last->first];
                auto span = e.timeUs - prev.timeUs;
                e.offsetUs = prev.offsetUs + span;
                for (size_t i = last->first;
                     i < chart.timed.size() && input[i].y == input[last->first].y &&
                     chart.timed[i].channel == t.channel;
                     ++i) {
                    chart.timed[i].durationUs = span;
                }
            }
            last = Channel{chart.timed.size(), t.continuation};
        }
        chart.timed.push_back(e);
    }

    if (chart.notes.empty()) {
        invalid("no playable notes");
    }
}
} // namespace

Chart parseBmson(std::string_view text, Hold fallback) {
    try {
        auto root = document(text);
        if (root.at("version") != "1.0.0") {
            invalid("expected version 1.0.0");
        }

        const auto &info = root.at("info");
        if (info.value("mode_hint", std::string("beat-7k")) != "beat-7k") {
            throw failure::Error(failure::Kind::UnsupportedMode,
                                 "bmson: unsupported mode_hint (expected beat-7k)");
        }
        Chart chart;
        PulseTimeline p;
        timing(root, p);
        visuals(root, p);
        auto input = triggers(root, p, chart, fallback);
        extras(root, p, chart);
        stamp(p);
        publish(p, chart);
        assemble(input, p, chart);
        chart.validateEvents();
        auto text = [&](const char *key, std::string &field) {
            auto it = info.find(key);
            if (it != info.end() && it->is_string()) {
                field = it->get<std::string>();
            }
        };
        text("title", chart.title);
        text("preview_music", chart.preview);
        text("subtitle", chart.subtitle);
        text("artist", chart.artist);
        text("genre", chart.genre);
        text("eyecatch_image", chart.stageFile);
        if (info.contains("level") && info["level"].is_number_integer()) {
            auto value = info["level"].get<int64_t>();
            if (value >= 0 && value <= 999) {
                chart.level = value;
            }
        }
        chart.rules.kind = RankKind::Bmson;
        if (info.contains("judge_rank")) {
            chart.rules.rawRank = signedField(info, "judge_rank");
        }

        if (info.contains("total")) {
            if (!info.at("total").is_number()) {
                invalid("expected numeric info.total");
            }
            chart.rules.rawTotal = info.at("total").get<double>();
        }
        chart.rules.resolve(chart.rules.count(chart.notes));
        return chart;
    } catch (const Json::exception &e) {
        invalid(e.what());
    }
}
} // namespace bms
