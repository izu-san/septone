#include "diagnostics.hpp"
#include "score_saves.hpp"
#include "stage.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <string_view>
#include <cstdio>
#include <stdexcept>

namespace play {
namespace {
constexpr std::chrono::milliseconds retryInterval = std::chrono::seconds{2};

void applyBestScores(ResultScores &scores, const history::Summary &prior) {
    scores.bestCombo = prior.combo.value_or(-1);

    if (prior.ex) {
        scores.bestEx = prior.ex->ex;
    }

    if (prior.lamp) {
        scores.bestLamp = skinLamp(prior.lamp->lamp);
    }

    if (prior.bp) {
        scores.bestBp = prior.bp->bp;
    }
}

void unavailable(Snapshot &view, const history::Record &record) {
    view.scores = {record.ex, record.bp};
    view.unsaved = true;
    view.records = {"History unavailable"};
}

enum class Status { Saved, Failed, Conflict };

Status writeScore(Snapshot *view, const history::Record &record,
                  const std::filesystem::path &path) {
    try {
        const auto prior = history::save(path.empty() ? history::database() : path, record);
        if (view) {
            view->scores = {record.ex, record.bp};
            view->records = prior.lines();
            applyBestScores(view->scores, prior);
            view->unsaved = false;
        }

        return Status::Saved;
    } catch (const history::AttemptConflict &e) {
        std::fprintf(stderr, "Score save conflict: %s\n", e.what());
        return Status::Conflict;
    } catch (const std::exception &e) {
        std::fprintf(stderr, "Score save failed: %s\n", e.what());
        return Status::Failed;
    }
}
} // namespace

void ScoreSaves::Pending::summary() {
    if (repeats) {
        diagnostics::recordFor(attempt,
                               conflict ? diagnostics::Event{"error score repeated_conflicts"}
                                        : diagnostics::Event{"error score repeated_write_failures"},
                               repeats);
        repeats = 0;
    }
}

void ScoreSaves::Pending::failure(bool isConflict) {
    const auto now = std::chrono::steady_clock::now();
    if (reported && conflict == isConflict) {
        ++repeats;
        if (now - lastReport >= std::chrono::minutes(1)) {
            summary();
            lastReport = now;
        }
        return;
    }
    summary();
    conflict = isConflict;
    reported = true;
    lastReport = now;
    diagnostics::recordFor(
        attempt, conflict ? diagnostics::Event{"error score attempt_conflict"}
                          : diagnostics::Event{"error score history_write_failed_check_database"});
}

ScoreSaves::~ScoreSaves() {
    retry();
    for (auto &item : pending) {
        item.summary();
    }
    if (!pending.empty()) {
        diagnostics::recordFor(0, "error score unsaved", pending.size());
        std::fprintf(stderr, "Exiting with %zu unsaved scores\n", pending.size());
    }
}

bool ScoreSaves::available() {
    if (pending.size() == capacity) {
        retry();
    }

    return pending.size() < capacity;
}

void ScoreSaves::submit(Snapshot &view, history::Record record, uint64_t now) {
    if (view.skin.autoplay || view.skin.playback || view.course) {
        return;
    }

    if (pending.size() == capacity) {
        throw std::logic_error("Score submitted without a free slot");
    }

    diagnostics::record("info score submitting");
    pending.push_back({std::move(record), diagnostics::context().attempt});
    unavailable(view, pending.back().record);
    retry(&view);
    next = now + retryInterval.count();
}

void ScoreSaves::poll(Snapshot &view, uint64_t now) {
    if (pending.empty() || now < next) {
        return;
    }

    retry(view.unsaved ? &view : nullptr);
    next = now + retryInterval.count();
}

void ScoreSaves::retry(Snapshot *current) noexcept {
    // A transient failure must not invert the chart's insertion order.
    std::array<std::string_view, capacity> blocked{};
    size_t count = 0;
    for (auto it = pending.begin(); it != pending.end();) {
        const auto end = blocked.begin() + count;
        if (std::find(blocked.begin(), end, it->record.chart) == end) {
            auto status = writeScore(&*it == &pending.back() ? current : nullptr, it->record, path);
            if (status == Status::Saved) {
                it->summary();
                diagnostics::recordFor(it->attempt, "info score saved");
                it = pending.erase(it);
                continue;
            }

            it->failure(status == Status::Conflict);
            if (status == Status::Failed) {
                blocked[count++] = it->record.chart;
            }
        }
        ++it;
    }
}

ScoreStage::ScoreStage(ScoreSaves &owner, Screen stage, bool course, bool autoplay, bool playback)
    : scores(owner), scoring(!course && !autoplay && !playback), screen(stage) {
}

ScoreStage::~ScoreStage() {
    if (scoring && screen == Screen::Result) {
        scores.leave();
    }
}

bool ScoreStage::allowed() {
    return !scoring || screen != Screen::Game || scores.available();
}

void ScoreStage::poll(Snapshot &view, uint64_t now) {
    if (scoring && screen == Screen::Result) {
        scores.poll(view, now);
    }
}
} // namespace play
