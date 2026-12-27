#include "stage_projection.hpp"
#include <algorithm>
#include <limits>

namespace play {
namespace {
void gameTimers(SkinFrame &frame, const Snapshot &s, const Timeline &t, bms::Mapping mapping) {
    auto scene = [&](int64_t song) {
        return (t.autoplay || s.skin.playback) ? song : s.sceneTime(song);
    };
    if (s.last) {
        frame.grade = int(s.last->grade);
        frame.fast = s.last->offsetUs >= 0;
    }

    for (int i = 0; i < 8; ++i) {
        if (auto time = s.skin.bombs[i]) {
            frame.bombs[mapping[i]] = time;
        } else {
            frame.bombs[mapping[i]] = 0;
        }

        if (frame.presses[i]) {
            frame.presses[i] = scene(frame.presses[i] - 1) + 1;
        }

        if (frame.holds[i]) {
            frame.holds[i] = scene(frame.holds[i] - 1) + 1;
        }

        if (frame.releases[i]) {
            frame.releases[i] = scene(frame.releases[i] - 1) + 1;
        }
    }
}
} // namespace

Projection projectFrame(const Snapshot &s, const Timeline &t, Screen initial, bms::Mapping mapping,
                        LaneReadings prior, bool comparisonUnavailable,
                        std::optional<int64_t> laneUs) {
    const int graph = s.displayedGraph.value_or(s.graph);
    const int ex = s.courseNotes ? s.scores.ex : s.last ? s.last->ex : 0;
    const int active = initial == Screen::Result ? graph
                       : s.gaugeTick             ? int(s.gaugeTick->active)
                       : s.last                  ? int(s.last->active)
                                                 : s.options.view.gauge;

    auto frame = s.skin;
    frame.ex = ex;
    frame.clear = s.lamp != scoring::Lamp::Failed;
    frame.scratch = (s.held & 128) != 0;
    frame.combo = s.last ? s.last->combo : 0;
    frame.gauge = s.gaugeTick  ? s.gaugeTick->levels[active]
                  : s.last     ? s.last->levels[active]
                  : s.course   ? s.initial
                  : active < 3 ? 20
                               : 100;
    frame.gaugeType = s.courseGauge ? s.courseGauge : active;
    frame.notes = s.courseNotes ? s.courseNotes : t.judgments;
    frame.lamp = skinLamp(s.lamp);
    frame.bestLamp = s.scores.bestLamp;
    if (bms::hasLaneMapping(s.mode)) {
        for (int i = 0; i < 7; ++i) {
            frame.layout[mapping[i]] = i + 1;
        }
    }

    frame.unsaved = s.unsaved || comparisonUnavailable;
    frame.adjusting = s.adjusting;

    // Skin properties are sampled before the lane renderer advances.
    frame.bpm = prior.bpm;
    auto elapsed = !frame.playing() ? 0 : std::max<int64_t>(0, s.now + 500000);
    frame.progress = std::clamp(double(elapsed) / (t.finishUs + 500000), 0., 1.);
    frame.remaining = std::max<int64_t>(0, t.finishUs + 500000 - elapsed + 1000000) / 1000000;

    const auto &v = s.options.view;
    const double cover = v.effectiveCover() / 1000.;
    const float speed = s.manualSpeed ? s.manualSpeed : t.hispeed(v);
    frame.speed = int(std::min<double>(speed * 100.f, std::numeric_limits<int>::max()));
    if (initial == Screen::Game) {
        frame.laneDuration = prior.duration;
        gameTimers(frame, s, t, mapping);
    }
    auto display = std::max<int64_t>(0, laneUs.value_or(s.now)) + v.offset * 1000;
    return {frame, graph, display, speed, cover};
}
} // namespace play
