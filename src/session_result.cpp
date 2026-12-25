#include "diagnostics.hpp"
#include "session_state.hpp"
#include "failure.hpp"
#include <algorithm>
#include <utility>

namespace play {

void Generation::recordCourse(bool complete) {
    if (!request.run || recorded || request.run->outcome != "running") {
        return;
    }

    if (session.next.screen != Screen::Game) {
        request.run->outcome = "withdrawn";
        return;
    }

    auto &result = attempt.result();
    auto rec = history::finish(request.chartId, session.seeds.placement, s.mode, session.mapping,
                               s.loss, result, timeline.rules, 3, 0, false, 0);
    float life = request.run->gauge.initial;
    if (!result.trace.empty()) {
        life = result.trace.back().levels[3];
    }

    if (!result.ticks.empty() && result.ticks.back().judgments == result.trace.size()) {
        life = result.ticks.back().levels[3];
    }
    request.run->notes += timeline.judgments;
    auto &sum = request.run->aggregate;
    for (size_t i = 0; i < sum.fastCounts.size(); ++i) {
        sum.fastCounts[i] += s.skin.fastCounts[i];
    }
    sum.early += s.skin.early;
    sum.late += s.skin.late;
    sum.maxCombo = std::max(sum.maxCombo, s.skin.maxCombo);
    sum.statistics.samples += s.skin.statistics.samples;
    sum.statistics.absoluteUs += s.skin.statistics.absoluteUs;
    sum.statistics.sumMs += s.skin.statistics.sumMs;
    sum.statistics.squaresMs += s.skin.statistics.squaresMs;
    request.run->record(rec, life, complete);
    recorded = true;
}

void Generation::exitMatch() {
    if (!session.match) {
        return;
    }

    if (session.next.screen == Screen::Result) {
        request.writes->retry(history::database());
        return;
    }

    if (session.next.screen != Screen::Game || !s.skin.playing()) {
        return;
    }

    device.reset();
    auto r =
        history::finish(request.chartId, session.seeds.placement, s.mode, session.mapping, s.loss,
                        attempt.result(), timeline.rules, s.options.view.gauge,
                        s.options.view.shift, false, timeline.judgments, s.options.view.bottom);
    attempt.settleMatch(*request.writes, history::database(), r, false);
}

void Generation::withdraw() {
    exitMatch();
    recordCourse(s.screen == Screen::Result);
    if (request.run) {
        request.run->withdraw();
    }
}

void Generation::leave() {
    withdraw();
    if (s.screen == Screen::Game && attempt.engine.active() &&
        std::ranges::count_if(attempt.result().trace, [](auto &hit) {
            return hit.grade != scoring::Grade::Empty;
        }) < static_cast<std::ptrdiff_t>(timeline.judgments)) {
        device.reset();
        attempt.flow.cue(audio::Stop);
    }
}

void Generation::remember() {
    if (request.editor && !session.saved && !request.run) {
        request.editor->remember(s.options.view, s.options.visible);
    }
}

void Generation::settleSong() {
    auto record =
        history::finish(request.chartId, session.seeds.placement, s.mode, session.mapping, s.loss,
                        attempt.result(), timeline.rules, s.options.view.gauge,
                        s.options.view.shift, assisted, timeline.judgments, s.options.view.bottom);
    s.bp = record.bp;
    if (!session.playback && !assisted && !attempt.overflow) {
        session.candidate = std::move(attempt.recording);
        session.candidate->utcSeconds = record.utc;
        session.candidate->placement = session.seeds.placement;
        session.candidate->branch = session.seed;
        session.candidate->choices = session.chart.choices;
        session.candidate->counts = s.skin.counts;
    }

    try {
        s.skin.slots = replay::slots(history::database().parent_path(), request.chartId);
    } catch (const std::exception &ex) {
        diagnostics::record("warn replay slots_read_failed");
        std::fprintf(stderr, "Replay slots: %s\n", ex.what());
    }

    if (session.playback) {
        s.scores = {record.ex, record.bp};
    } else {
        request.scores.submit(s, record, SDL_GetTicks());
        if (session.match) {
            attempt.settleMatch(*request.writes, history::database(), record, true);
        }
    }
}

std::optional<Destination> Generation::settle() {
    s.fade = 0;
    device.reset();
    remember();

    if (session.playback && s.options.view.gauge == session.saved->view.gauge &&
        s.skin.counts != session.saved->counts) {
        throw failure::Error(failure::Kind::Replay, "Divergent replay counts");
    }

    if (!request.run) {
        settleSong();
        return std::nullopt;
    }
    if (request.run->outcome == "running") {
        return Destination::Selection;
    }

    s.unsaved = !request.run->save(history::database().parent_path() / "courses.sqlite3");
    diagnostics::record(s.unsaved ? diagnostics::Event{"error course database_save_failed"}
                                  : diagnostics::Event{"info course saved"});
    s.skin = request.run->aggregate;
    s.skin.counts = request.run->counts;
    s.lamp = request.run->outcome == "failed" ? scoring::Lamp::Failed
             : request.run->gauge.index == 0  ? scoring::Lamp::Normal
             : request.run->gauge.index == 1  ? scoring::Lamp::Hard
                                              : scoring::Lamp::ExHard;
    s.scores = request.run->total;
    s.bp = request.run->total.bp;
    s.courseNotes = request.run->notes;
    return std::nullopt;
}
} // namespace play
