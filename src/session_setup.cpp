#include "diagnostics.hpp"
#include "session_state.hpp"
#include "failure.hpp"
#include <algorithm>
#include <utility>

namespace play {
namespace {
void setSoloTarget(Snapshot &next, ScoreTarget &target, const bms::Chart &chart,
                   const std::string &chartId) {
    if (target.rank == ScoreTarget::next) {
        auto rules = chart.rules;
        rules.count(chart.notes);
        const auto &v = next.options.view;
        try {
            target.best =
                history::bestFor(history::database(), chartId,
                                 history::competitiveKey(rules, v.gauge, v.shift, v.bottom))
                    .value_or(0);
        } catch (const std::exception &e) {
            std::fprintf(stderr, "Target history unavailable: %s\n", e.what());
        }
    }

    next.target = target;
}
} // namespace

Session::Session(SessionRequest input) : request(std::move(input)) {
    if (request.run && (request.slot >= 0 || request.confirmation == settings::Key5 ||
                        request.confirmation == settings::Key7)) {
        throw std::invalid_argument("Invalid course mode");
    }

    if (request.slot >= 0) {
        diagnostics::record("info replay load");
        saved = replay::load(history::database().parent_path(), request.chartId, request.slot);
    }

    autoplay = request.confirmation == settings::Key5;
    freshSeed = std::random_device{}();
    match = !request.lineup.empty() && !request.run && !saved && !autoplay && request.writes;
    seed = request.run || match ? 0 : saved ? saved->branch : freshSeed;
    std::seed_seq lanes{freshSeed, 0x4c414e45u};
    rng.seed(lanes);
    diagnostics::record("info assets decode_chart");
    chart = request.source.decode(seed, true,
                                  request.run ? request.run->plan.fallback() : bms::Hold::LN);
    if (saved && chart.choices != saved->choices) {
        throw failure::Error(failure::Kind::Replay, "Invalid replay branch");
    }

    prepared.emplace(chart);
    samples.emplace();
    seeds = {uint32_t(rng() % 16777216), std::nullopt, true};
}

void Session::prepareDisplay() {
    // Keep the previous complete frame and input focus through preparation.
    if (!SDL_GetWindowSizeInPixels(request.selection, &viewport.x, &viewport.y)) {
        throw std::runtime_error(SDL_GetError());
    }

    xid = SDL_GetNumberProperty(SDL_GetWindowProperties(request.selection),
                                SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
    if (!xid) {
        throw failure::Error(failure::Kind::X11, "Play requires X11");
    }

    SDL_SyncWindow(request.selection);
    selected.emplace(chart, false);
    selected->tableLabel = std::move(request.tableLabel);
    selected->loadStage(chart, request.path.parent_path());
    next = {Screen::Decide, request.options.view.mode, request.options};
    const bool solo = !request.run && !saved && !autoplay && !match;
    if (solo && request.target.rank != ScoreTarget::rival) {
        setSoloTarget(next, request.target, chart, request.chartId);
    }

    flow.sounds = request.sounds;
    next.hidden = !request.options.visible;
    focus = {SDL_GetWindowID(request.selection), SDL_GetKeyboardFocus() == request.selection};
    transition = SDL_GetTicksNS();
}

void Session::reload() {
    if (next.screen != Screen::Game || !seeds.reload) {
        return;
    }

    // PlayerResource reloads chart branches independently of lane seeds.
    if (seeds.branch) {
        seed = *seeds.branch;
        chart = request.source.decode(seed, true);
    }

    auto placed = chart;
    mapping = arrange(placed, next.mode, seeds.placement, next.options.view.assist);
    prepared.emplace(placed, next.options.view.assist, autoplay);
    samples.reset();
    try {
        samples.emplace(audio::prepare(placed, request.path.parent_path()));
    } catch (...) {
        diagnostics::record("error assets sample_decode_or_prepare_failed");
        throw;
    }
    if (samples->missing) {
        diagnostics::record("warn assets sample_missing", samples->missing);
    }
    if (samples->empty) {
        diagnostics::record("warn assets sample_empty", samples->empty);
    }
    if (samples->undefined) {
        diagnostics::record("warn assets sample_undefined", samples->undefined);
    }
    for (auto &warning : samples->warnings) {
        std::fprintf(stderr, "Warning: %s\n", warning.c_str());
    }

    if (enabled(next.options.view.assist, Assist::Legacy)) {
        for (int i = 8; i < 16; ++i) {
            samples->keys[i].clear();
        }
    }

    applyVolume(*samples, request.options);
    if (autoplay) {
        scheduleAutoplay(*samples, *prepared);
    }

    seeds.reload = false;
}

Generation::Generation(Session &owner)
    : session(owner), request(owner.request), timeline(*owner.prepared),
      assisted(timeline.assisted(owner.next.mode, owner.next.options.view.assist)),
      latency(!owner.autoplay && !owner.playback && owner.next.screen != Screen::Result),
      attempt(timeline, *owner.samples, owner.mapping, owner.next.options.view,
              owner.playback ? &*owner.saved : nullptr, latency.get(),
              request.run ? std::optional(request.run->gauge) : std::nullopt),
      s(attempt.view), start(owner.transition) {
    stage.configured = request.configured;
    stage.decided = session.selected;
    if (request.run) {
        session.next.course = true;
        session.next.courseGauge = request.run->plan.gauge;
        session.next.initial = request.run->gauge.initial;
        session.next.lockSpeed = !request.run->plan.rules[1].empty();
    }

    if (session.next.screen == Screen::Result) {
        session.next.skin = {.maxCombo = session.next.skin.maxCombo,
                             .counts = session.next.skin.counts,
                             .early = session.next.skin.early,
                             .late = session.next.skin.late,
                             .fastCounts = session.next.skin.fastCounts,
                             .statistics = session.next.skin.statistics,
                             .slots = session.next.skin.slots};
    } else {
        session.next.skin = {.restarted = session.generation > 0, .autoplay = session.autoplay};
    }
    session.next.skin.playback = session.playback;
    if (assisted) {
        session.match = false;
    }
    s = session.next;
    if (session.next.screen != Screen::Result) {
        attempt.startMatch(session.match ? request.lineup : std::span<const history::Match>{});
    }
    stage.state = s;
}

void Generation::begin() {
    attempt.flow = session.flow;
    attempt.flow.begin(audio::capture(start));
    attempt.flow.configureSpeed(timeline, s.options.view);
    if (s.screen == Screen::Decide && !request.pointer) {
        attempt.flow.edge(s, request.confirmation, true, request.pad, audio::capture(start));
    }
    attempt.flow.since = INT64_MAX;
    if (s.screen == Screen::Game) {
        std::fprintf(stderr, "Seed %u attempt %u mapping", session.seeds.placement,
                     ++session.generation);
        for (auto v : session.mapping) {
            std::fprintf(stderr, " %d", v);
        }

        std::fprintf(stderr, "\n");
    }
}
} // namespace play
