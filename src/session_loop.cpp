#include "diagnostics.hpp"
#include "session_state.hpp"
#include "obs.hpp"
#include "frame.hpp"
#include "failure.hpp"
#include <algorithm>
#include <utility>
#include <cstdio>

namespace play {

void Generation::updateRefresh() {
    auto mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(request.selection));
    const int rate = displayRate(mode ? mode->refresh_rate : 0);
    if (stage.refreshMilliHz.exchange(rate) != rate || !retryRefresh) {
        diagnostics::record("info video refresh_millihz", rate);
    }
    retryRefresh = rate ? 0 : SDL_GetTicksNS() + SDL_NS_PER_SECOND;
}

void Generation::startRenderer() {
    updateRefresh();
    SDL_GetWindowSizeInPixels(request.selection, &session.viewport.x, &session.viewport.y);
    stage.output = session.viewport;
    diagnostics::record("info video width", session.viewport.x);
    diagnostics::record("info video height", session.viewport.y);
    diagnostics::record("info video sync", s.options.display.sync);
    diagnostics::record("info video cap", s.options.display.cap);

    renderer = std::jthread([this, dir = request.path.parent_path(), mapping = session.mapping,
                             viewport = session.viewport](std::stop_token token) {
        stage.draw(token, session.xid, request.root, dir, timeline, mapping, {}, viewport);
    });
    last = SDL_GetTicks();
}

void Generation::replayClick(const SDL_Event &e) {
    if (session.candidate && e.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
        e.button.windowID == session.focus.window && session.focus.accepts(e, start) &&
        (e.button.button == SDL_BUTTON_LEFT || e.button.button == SDL_BUTTON_RIGHT) &&
        attempt.flow.fade < 0 &&
        audio::capture(e.common.timestamp) - attempt.flow.since > attempt.flow.timing.input) {
        int w, h, pw, ph;
        if (SDL_GetWindowSize(request.selection, &w, &h) && w > 0 && h > 0 &&
            SDL_GetWindowSizeInPixels(request.selection, &pw, &ph) && pw == session.viewport.x &&
            ph == session.viewport.y) {
            if (auto p = presentation::pointer(e.button.x * pw / w, e.button.y * ph / h,
                                               presentation::fit(pw, ph))) {
                attempt.saveSlot = stage.replayButton(p->x, p->y);
            }
        }
    }
}

void Generation::saveReplay() {
    if (attempt.saveSlot < 0) {
        return;
    }

    const int index = std::exchange(attempt.saveSlot, -1);
    if (!session.candidate || (s.skin.saved & (1u << index))) {
        return;
    }

    try {
        diagnostics::record("info replay saving");
        replay::save(history::database().parent_path(), request.chartId, index, *session.candidate);
        diagnostics::record("info replay saved");
        s.replayError = false;
        s.skin.saved |= 1u << index;
        s.skin.slots |= 1u << index;
    } catch (const std::exception &ex) {
        diagnostics::record(failure::classify(ex) == failure::Kind::Replay
                                ? diagnostics::Event{"error replay invalid_replay_data"}
                                : diagnostics::Event{"error replay write_failed_check_storage"});
        s.replayError = true;
        std::fprintf(stderr, "Replay save failed: %s\n", ex.what());
    }
}

std::optional<Destination> Generation::events() {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        bool handled = stage.displayEvent(request.selection, request.editor, e,
                                          session.focus.accepts(e, start));
        if (handled || e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
            session.viewport = stage.output.load();
            updateRefresh();
            if (handled) {
                continue;
            }
        }

        if (e.type == SDL_EVENT_WINDOW_DISPLAY_CHANGED ||
            e.type == SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED ||
            e.type == SDL_EVENT_DISPLAY_DESKTOP_MODE_CHANGED) {
            diagnostics::record("info video display_changed");
            updateRefresh();
        }

        if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
            withdraw();
            return Destination::Quit;
        }

        auto command =
            sessionEvent(attempt, request.editor, session.focus, e, start, request.returnedAt);
        replayClick(e);
        saveReplay();
        if (command == Command::Leave) {
            leave();
            return Destination::Selection;
        }
    }
    return std::nullopt;
}

void Generation::publish() {
    if (request.editor && request.editor->server) {
        request.editor->server->sample(*this);
    }
    std::lock_guard lock(stage.mutex);
    stage.state = s;
    stage.pumpNs = std::exchange(tickAnchor, std::nullopt);
}

std::optional<LoopResult> Generation::closing(int64_t now) {
    // Closing skips Flow::advance. Dismiss an existing readout without opening one for retry.
    s.adjusting = s.adjusting &&
                  (attempt.flow.pressed(settings::Start) || attempt.flow.pressed(settings::Select));
    auto &timing = attempt.flow.timing;
    bool failed = attempt.result().stopped;
    auto elapsed = now - end - (failed ? 0 : timing.margin);
    auto fade = failed ? timing.close : timing.fade;
    auto retry = attempt.flow.failureRetry();
    if (!request.run && !session.autoplay && !session.playback && failed &&
        retry != Command::None) {
        remember();
        exitMatch();
        restart(s, session.seeds, retry, assisted, !session.match && !session.chart.choices.empty(),
                session.rng);
        return Transition::Restart;
    }

    if (elapsed > fade) {
        if (session.autoplay) {
            return Destination::Selection;
        }

        s.screen = Screen::Result;
        return Transition::Settle;
    }

    s.skin.failed = failed;
    if (elapsed >= 0) {
        s.skin.fade = s.skin.us - elapsed;
    }
    s.fade = fade ? std::clamp(double(elapsed) / fade, 0., 1.) : 1.;
    publish();
    SDL_Delay(2);
    return std::nullopt;
}

std::optional<LoopResult> Generation::advanceFlow(int64_t now) {
    auto command = attempt.flow.advance(s, now);
    if (attempt.flow.ready >= 0) {
        s.skin.ready = attempt.flow.ready - attempt.flow.since;
    }

    const bool retry = command == Command::Retry || command == Command::Reroll;
    if (command == Command::Leave || (request.run && retry)) {
        leave();
        return Destination::Selection;
    }

    if (command == Command::Play || retry) {
        if (command == Command::Play && session.saved) {
            auto mode = attempt.flow.replayOptions(s.options.view, session.saved->view);
            session.playback = mode == ReplayMode::Playback;
            if (mode == ReplayMode::Fresh) {
                session.seed = session.freshSeed;
                session.chart = request.source.decode(session.seed, true);
            } else {
                session.seeds.placement = session.saved->placement;
            }
            s.mode = s.options.view.mode;
        }
        session.candidate.reset();
        exitMatch();
        restart(s, session.seeds, command, assisted,
                !session.match && !session.chart.choices.empty(), session.rng);
        return Transition::Restart;
    }

    if (!device && command == Command::Audio) {
        if (!session.playback) {
            attempt.recording.view = s.options.view;
        }

        remember();
        device.emplace(attempt.engine);
        diagnostics::record("info audio pipewire_request_frames", request.options.bufferFrames);
        device->open(request.options.sink, request.options.bufferFrames);
        last = SDL_GetTicks();
    }
    return std::nullopt;
}

void Generation::tick(Uint64 pump) {
    const auto previous = s.now;
    attempt.tick(audio::capture(pump));
    if (!s.skin.playing()) {
        s.skin.play = s.skin.us;
        s.songOrigin = audio::capture(pump) - attempt.flow.since -
                       attempt.engine.songTime(audio::capture(pump));
    }
    s.advanceTimers(timeline, stage.laneActive);
    tickAnchor = LaneClock::anchor(pump, previous, s.now, timeline.autoplay, session.playback,
                                   attempt.flow.closing);
}

bool Generation::advanceAudio(Uint64 pump, int64_t now) {
    if (!device) {
        return false;
    }

    const auto rate = device->streamRate.load(std::memory_order_relaxed);
    if (rate != streamRate) {
        streamRate = rate;
        diagnostics::record("info audio stream_hz", rate);
    }

    if (device->frames != frames) {
        frames = device->frames;
        last = SDL_GetTicks();
    }

    if (device->failed || SDL_GetTicks() - last > 5000) {
        diagnostics::record(device->failed ? diagnostics::Event{"error audio disconnected"}
                                           : diagnostics::Event{"error audio stalled_5s"});
        throw failure::Error(failure::Kind::AudioOutput, "PipeWire playback unavailable");
    }

    if (!attempt.engine.active()) {
        return false;
    }

    tick(pump);
    if (attempt.flow.closing) {
        diagnostics::record(attempt.result().stopped ? diagnostics::Event{"info play stopped"}
                                                     : diagnostics::Event{"info play completed"},
                            frames);
        std::fprintf(stderr, "Playback ended after %lld frames, %lld non-silent blocks\n",
                     (long long)frames, (long long)device->audible.load());
        // Settle before the closing animation can fail or receive quit.
        recordCourse(true);
        end = now;
        device.reset();
        if (attempt.result().stopped) {
            attempt.flow.cue(audio::Stop);
        }
        return true;
    }
    return false;
}

void HealthLog::sample() {
    const auto &e = attempt.engine;
    const std::array<uint64_t, 8> current{
        attempt.lateEdges,      attempt.replayRejected, e.rejected,       e.voiceLoss.load(),
        e.clockOverflow.load(), e.bgmDeferred.load(),   e.skipped.load(), stage.longFrames.load()};
    static constexpr diagnostics::Event events[]{
        "warn input late_clamped",           "warn replay rejected_limit_or_time",
        "warn audio command_queue_full",     "warn audio voice_loss",
        "warn audio clock_queue_full",       "warn audio bgm_deferred_blocks",
        "warn audio skipped_buffer_unknown", "warn video long_frame_unknown"};
    for (size_t i = 0; i < current.size(); ++i) {
        if (current[i] != previous[i]) {
            diagnostics::record(events[i], current[i] - previous[i]);
        }
    }
    previous = current;
}

HealthLog::~HealthLog() {
    sample();
}

LossLog::~LossLog() {
    if (game && (observed || view.loss)) {
        std::fputs("Play: late input or audio loss detected.\n", stderr);
    }
}

LoopResult Generation::loop(ScoreStage &scoreStage) {
    LossLog loss(s);
    for (;;) {
        if (stage.failed) {
            throw failure::Error(failure::Kind::Rendering, "Cannot render play stage");
        }

        latency.poll();
        auto pump = SDL_GetTicksNS();
        if (pump >= health.next) {
            health.next = pump + SDL_NS_PER_SECOND;
            health.sample();
        }
        scoreStage.poll(s, pump / SDL_NS_PER_MS);
        if (retryRefresh && pump >= retryRefresh) {
            updateRefresh();
        }

        if (!visible && stage.ready) {
            visible = true;
            attempt.flow.prepared(s);
            attempt.flow.timing = stage.timing;
            attempt.flow.since = audio::capture(pump);
        }

        if (auto exit = events()) {
            return *exit;
        }
        if (!visible) {
            SDL_Delay(2);
            continue;
        }

        // A retry replaces the snapshot before the loop returns.
        loss.beforeTransition();
        auto now = audio::capture(SDL_GetTicksNS());
        s.skin.us = now - attempt.flow.since;
        if (end >= 0) {
            if (auto result = closing(now)) {
                return *result;
            }
            continue;
        }

        if (auto result = advanceFlow(now)) {
            return *result;
        }
        if (!advanceAudio(pump, now)) {
            publish();
            SDL_Delay(audio::pollDelayMs(device && attempt.engine.active(), session.autoplay,
                                         session.playback));
        }
    }
}

void Session::logScreen() const {
    if (next.screen == Screen::Game && generation) {
        diagnostics::record("info play retry");
        diagnostics::beginAttempt();
    }
    diagnostics::record(next.screen == Screen::Decide ? diagnostics::Event{"info screen decide"}
                        : next.screen == Screen::Game ? diagnostics::Event{"info screen game"}
                        : next.course ? diagnostics::Event{"info screen course_result"}
                                      : diagnostics::Event{"info screen result"});
}

std::optional<Destination> Session::advance() {
    ScoreStage scoreStage(request.scores, next.screen, request.run != nullptr, autoplay, playback);

    if (!scoreStage.allowed()) {
        diagnostics::record("error score backlog_full");
        return Destination::HistoryFull;
    }

    logScreen();
    reload();
    Generation current(*this);
    current.begin();
    if (request.editor && request.editor->server) {
        auto *server = request.editor->server;
        server->begin(current);
        if (!playback && !autoplay && current.s.screen == Screen::Game && server->running()) {
            current.attempt.overlay = server;
        }
    }
    current.startRenderer();
    const auto result = current.loop(scoreStage);
    if (current.attempt.overlay) {
        current.attempt.overlay->clear();
    }
    if (auto exit = std::get_if<Destination>(&result)) {
        return *exit;
    }

    // Input received during settlement belongs to the next generation.
    return current.handoff(std::get<Transition>(result), SDL_GetTicksNS());
}

std::optional<Destination> Generation::handoff(Transition action, Uint64 cutoff) {
    session.transition = cutoff;
    if (action == Transition::Settle) {
        if (auto exit = settle()) {
            return exit;
        }
    }

    session.flow = attempt.flow;
    session.next = s;
    return std::nullopt;
}

Destination run(SessionRequest request) {
    Session session(std::move(request));
    session.prepareDisplay();
    for (;;) {
        if (auto exit = session.advance()) {
            diagnostics::record("info play destination", int(*exit));
            return *exit;
        }
    }
}
} // namespace play
