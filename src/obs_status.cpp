#include "obs.hpp"
#include "session_state.hpp"
#include "time_units.hpp"
#include <algorithm>
#include <cmath>

#include <nlohmann/json.hpp>

namespace obs {
using Json = nlohmann::json;
using namespace std::chrono_literals;

struct Metadata {
    uint64_t generation{};
    Json song, selection, live = Json::object();
    std::string hash;
    int mode{}, notes{};
    uint32_t seed{};
    bool config{}, playing{};
};

void Channel::push(const Frame &frame) {
    auto h = head.load(std::memory_order_relaxed);
    if (h - tail.load(std::memory_order_acquire) == queue.size()) {
        overflow[back] = frame;
        back = middle.exchange(back | dirty) & ~dirty;
        return;
    }
    queue[h % queue.size()] = frame;
    head.store(h + 1, std::memory_order_release);
}

bool Channel::pop(Frame &f) {
    if (middle.load() & dirty) {
        front = middle.exchange(front) & ~dirty;
        f = overflow[front];
        return true;
    }
    auto t = tail.load(std::memory_order_relaxed);
    if (t == head.load(std::memory_order_acquire)) {
        return false;
    }
    f = queue[t % queue.size()];
    tail.store(t + 1, std::memory_order_release);
    return true;
}

Server::Server(bool enabled, int port, const std::filesystem::path &database) {
    if (!enabled || port < 1024 || port > 65535) {
        return;
    }
    try {
        feed = std::make_unique<Feed>();
        feed->database = database.empty() ? history::database() : database;
        worker = std::jthread(serve, port, std::ref(*feed));
    } catch (const std::exception &) {
        feed.reset();
    }
}

bool Server::running() const {
    return feed && !feed->failed;
}

void Server::publish() {
    ++frame.serial;
    feed->channel.push(frame);
}

void Server::replace(std::shared_ptr<Metadata> value) {
    frame = {
        .serial = frame.serial, .generation = frame.generation + 1, .sequence = frame.sequence + 1};
    value->generation = frame.generation;
    feed->metadata.store(std::move(value));
    publish();
}

void Server::menu(bool settings, std::string hash, const SongDetails *d, int random) {
    if (!running()) {
        return;
    }
    if (settings || !d) {
        hash.clear();
    }
    if (selected == hash && config == settings && mode == random) {
        return;
    }
    selected = hash;
    config = settings;
    mode = random;
    auto m = std::make_shared<Metadata>();
    m->mode = mode;
    m->config = config;
    if (!hash.empty()) {
        m->hash = hash;
        m->selection = {{"title", d->title},    {"subtitle", d->subtitle}, {"artist", d->artist},
                        {"bpmMin", d->minimum}, {"bpmMax", d->maximum},    {"notes", d->notes}};
    }
    replace(std::move(m));
}

namespace {
void describe(Metadata &m, const play::Generation &g) {
    const auto &chart = g.session.chart;
    const SongDetails d(chart, false);
    m.playing = true;
    m.hash = g.request.chartId;
    m.seed = g.session.seeds.placement;
    m.mode = int(g.s.mode);
    m.notes = g.timeline.judgments;
    m.song = {{"sha256", m.hash},   {"title", d.title},          {"subtitle", d.subtitle},
              {"artist", d.artist}, {"subartist", d.subartist},  {"genre", d.genre},
              {"level", d.level},   {"difficulty", d.difficulty}};
    std::vector<int> density(1);
    int64_t last = 0;
    auto count = [&](int64_t us) {
        if (us < 0 || us > bms::maxDurationUs) {
            return;
        }
        const size_t second = us / 1000000;
        if (second >= density.size()) {
            density.resize(second + 1);
        }
        ++density[second];
    };
    for (const auto &n : g.timeline.notes) {
        count(n.startUs);
        last = std::max(last, n.endUs.value_or(n.startUs));
    }
    for (const auto &mine : g.timeline.mines) {
        count(mine.timeUs);
    }
    density.resize(std::max(density.size(), size_t(d.seconds) + 1));
    m.live = {{"mainBpm", d.mainBpm},
              {"bpmMin", d.minimum},
              {"bpmMax", d.maximum},
              {"total", d.total},
              {"averageDensity", double(m.notes) / density.size()},
              {"density", density},
              {"peakDensity", std::ranges::max(density)},
              {"tableLevel", g.session.selected ? g.session.selected->tableLabel : ""},
              {"totalNotes", m.notes},
              {"randomOption", option(m.mode)},
              {"playtime", last / 1000 + 5000}};
    if (g.s.mode == bms::Mode::Random || g.s.mode == bms::Mode::Rotate) {
        std::string layout(7, ' ');
        for (int i = 0; i < 7; ++i) {
            layout.at(g.session.mapping[i]) = char('1' + i);
        }
        m.live["randomPattern"] = layout;
    }
}

int64_t millis() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch())
        .count();
}

Json keysJson(const Frame &f) {
    Json keys = Json::array();
    const auto now = millis();
    for (auto &k : f.keys) {
        keys.push_back({k.count, k.since < 0 ? -1 : now - k.since,
                        k.releases ? (k.sum + k.releases / 2) / k.releases : -1});
    }
    return {{"keySeq", f.sequence}, {"keys", keys}};
}
}

void Server::begin(const play::Generation &g) {
    if (!running()) {
        return;
    }
    mode = -1;
    settled = g.s.screen == play::Screen::Result;
    if (settled) {
        clear();
        sample(g);
        return;
    }
    auto m = std::make_shared<Metadata>();
    try {
        describe(*m, g);
    } catch (const std::exception &) {
        replace(std::make_shared<Metadata>());
        return;
    }
    replace(std::move(m));
    next = {};
    sample(g);
}

void Server::sample(const play::Generation &g) {
    if (!running()) {
        return;
    }
    const auto &s = g.s;
    const bool result = settled;
    const bool failed = g.attempt.result().stopped;
    if (failed || result || g.attempt.flow.closing || !g.session.focus.active) {
        clear();
    }
    const auto now = Clock::now();
    if (now < next && frame.result == result) {
        return;
    }
    next = now + 10ms;
    frame.result = result;
    frame.course = s.course;
    frame.lamp = int(s.lamp);
    frame.bp = s.bp;
    frame.maximum = s.skin.maxCombo;
    frame.counts = s.skin.counts;
    frame.combo = result ? s.skin.maxCombo : s.last ? s.last->combo : 0;
    frame.time = s.now / 1000;
    frame.state = failed                             ? 5
                  : s.screen == play::Screen::Decide ? 0
                  : s.now < 0                        ? 3
                  : g.attempt.flow.closing           ? 6
                                                     : 4;
    auto type = s.gaugeTick ? int(s.gaugeTick->active)
                : s.last    ? int(s.last->active)
                            : s.options.view.gauge;
    frame.type = type;
    frame.gauge = s.gaugeTick ? s.gaugeTick->levels[type]
                  : s.last    ? s.last->levels[type]
                  : type < 3  ? 20
                              : 100;
    publish();
}

void Server::clear() {
    bool changed = false;
    for (auto &key : frame.keys) {
        if (key.since >= 0) {
            key.since = -1;
            changed = true;
        }
    }
    if (changed) {
        ++frame.sequence;
        publish();
    }
}

void Server::edge(int lane, bool down, int direction, bool focus) {
    if (!running()) {
        return;
    }
    const auto now = millis();
    auto &key = frame.keys[lane == 7 && direction < 0 ? 8 : lane];
    if (focus) {
        if (key.since >= 0) {
            key.since = -1;
            ++frame.sequence;
            publish();
        }
        return;
    }
    if (lane == 7 && down) {
        frame.keys[direction < 0 ? 7 : 8].since = -1;
    }
    if (down && key.since < 0) {
        key.since = now;
        ++key.count;
    } else if (!down && key.since >= 0) {
        key.sum += now - key.since;
        ++key.releases;
        key.since = -1;
    } else {
        return;
    }
    ++frame.sequence;
    publish();
}

bool Status::accept(Feed &feed, const Frame &f) {
    if (f.serial <= frame.serial) {
        return false;
    }
    if (f.generation != frame.generation) {
        auto current = feed.metadata.load();
        if (!current || current->generation != f.generation) {
            return false;
        }
        bestHash = current->playing ? current->hash : "";
        best = 0;
        meta = std::move(current);
        differences.clear();
        seconds.clear();
        last = -500;
        frame.counts = {};
    }
    if (!f.result && f.counts != frame.counts) {
        size_t second = std::clamp<int64_t>(f.time / 1000, 0, 86400);
        seconds.resize(std::max(seconds.size(), second + 1));
        for (int i = 0; i < 6; ++i) {
            seconds[second][i] += f.counts[i] - frame.counts[i];
        }
    }
    bool changed = f.sequence != frame.sequence;
    frame = f;
    if (changed) {
        keys = "event: keys\ndata: " + keysJson(frame).dump() + "\n\n";
    }
    return changed;
}

namespace {
void game(Json &data, const Metadata &m, Status &status) {
    const auto &f = status.frame;
    auto &live = data["live"] = m.live;
    auto [pg, gr, gd, bd, pr, ms] = f.counts;
    int past = pg + gr + gd + bd + pr, ex = pg * 2 + gr;
    int64_t pace = f.result ? status.best : m.notes ? int64_t(status.best) * past / m.notes : 0;
    live.update(
        {{"playState", f.state},
         {"timeMs", f.time},
         {"pastNotes", past},
         {"combo", f.combo},
         {"exscore", ex},
         {"judges", {{"pg", pg}, {"gr", gr}, {"gd", gd}, {"bd", bd}, {"pr", pr}, {"ms", ms}}},
         {"best", status.best},
         {"bestNow", pace},
         {"gauge", f.gauge},
         {"gaugeType", f.type},
         {"gaugeBorder", f.type == 0  ? 60
                         : f.type < 3 ? 80
                                      : 0}});
    if (f.result) {
        static constexpr std::array names{"NoPlay",    "Failed",  "AssistEasy", "LightAssistEasy",
                                          "Easy",      "Normal",  "Hard",       "ExHard",
                                          "FullCombo", "Perfect", "Max"};
        int id = past ? clearId(f.lamp) : 0;
        data["score"] = {{"exscore", ex}, {"notes", m.notes}, {"combo", f.maximum},
                         {"minbp", f.bp}, {"clearId", id},    {"clear", names.at(id)}};
        data["option"].update({{"playedOption", m.mode},
                               {"playedRandom", 0},
                               {"seed", m.seed},
                               {"seed1", m.seed},
                               {"seed2", -1}});
    } else if (status.best && f.time >= status.last + 500) {
        status.last = f.time;
        status.differences.push_back(std::round(f.time / 100.) / 10.);
        status.differences.push_back(double(ex - pace));
    }
    live["judgeSec"] = status.seconds;
    live["diffs"] = status.differences;
}
}

void Status::update() {
    if (!meta) {
        json = "{}";
        return;
    }
    const auto &m = *meta;
    auto now = std::chrono::system_clock::now().time_since_epoch();
    const char *state = m.config        ? "CONFIG"
                        : !m.playing    ? "MUSICSELECT"
                        : !frame.result ? "PLAY"
                        : frame.course  ? "COURSERESULT"
                                        : "RESULT";
    Json data = {{"state", state},
                 {"updatedAt", std::chrono::duration_cast<std::chrono::milliseconds>(now).count()},
                 {"song", m.song},
                 {"option", {{"random", m.mode}, {"random2", 0}}},
                 {"live", Json::object()},
                 {"score", nullptr},
                 {"selected", nullptr},
                 {"selectedSong", m.selection},
                 {"radar", {{"chart", nullptr}, {"player", nullptr}}},
                 {"requests", Json::array()}};
    if (m.playing) {
        game(data, m, *this);
    } else if (!m.hash.empty()) {
        data["selected"] = m.hash;
    }
    const auto input = keysJson(frame);
    data.update(input);
    keys = "event: keys\ndata: " + input.dump() + "\n\n";
    json = data.dump(-1, ' ', false, Json::error_handler_t::replace);
}
} // namespace obs
