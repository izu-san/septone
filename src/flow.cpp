#include "stage.hpp"
#include <algorithm>

namespace play {
using namespace settings;

void Flow::cue(audio::Sound sound) const {
    if (sounds) {
        sounds->play(sound);
    }
}

void Flow::prepared(const Snapshot &s) {
    if (s.screen == Screen::Decide) {
        cue(audio::Decide);
    }

    if (s.screen == Screen::Result) {
        cue(s.lamp == scoring::Lamp::Failed ? audio::Fail : audio::Clear);
    }
}

void Flow::release(bool pad) {
    held[pad] = 0;
    showAmounts = false;
    repeatDirection = 0;
    earlyResult &= held[!pad];
    lastStart = both = -1;
    if (pad) {
        motion = {};
    }
}

void Flow::begin(int64_t now) {
    closing = false;
    graphBeforeInput.reset();
    earlyResult = 0;
    closeRequested = -1;
    since = now;
    cancelled = false;
    fade = ready = both = lastStart = -1;
    released = now;
    showAmounts = false;
    repeatDirection = 0;
    for (auto &mask : held) {
        mask &= (1u << Start) | (1u << Select);
    }
    motion = {};
}

void Flow::configureSpeed(const Timeline &t, const LaneView &v) {
    referenceBpm = t.base.at(v.fix);
    entrySpeed = t.hispeed(v);
}

void Flow::adjust(Snapshot &s, int direction) {
    auto &v = s.options.view;
    if (s.lockSpeed || closing || pressed(Start) == pressed(Select)) {
        return;
    }

    if (pressed(Select)) {
        v.duration = std::clamp(v.duration + direction, 1, 10000);
        s.manualSpeed = 0;
    } else {
        showAmounts = true;
        int before = v.effectiveCover();
        if (v.sudden) {
            int next = std::clamp(before + direction, 0, v.coverLimit());
            if (next != before) {
                v.cover = next;
            }
        } else if (v.lifted) {
            int next = std::clamp(v.effectiveLift() - direction, 0, 900);
            if (next != v.effectiveLift()) {
                v.lift = next;
            }
        } else {
            v.cover = std::clamp(v.cover + direction, 0, 1000);
        }

        if (before != v.effectiveCover()) {
            s.manualSpeed = 0;
        }
    }
}

void Flow::edge(Snapshot &s, int action, bool down, bool pad, int64_t now, bool carried) {
    if (action < 0 || action > SecondScratch) {
        return;
    }

    unsigned bit = 1u << action;
    bool old = pressed(action);
    if (down) {
        held[pad] |= bit;
    } else {
        held[pad] &= ~bit;
    }

    if (carried || old == pressed(action)) {
        return;
    }

    bool system = action == Start || action == Select;
    if (system) {
        released = now;
        showAmounts = false;
    }
    bool scratch = action == Scratch || action == SecondScratch;
    if (system || scratch) {
        repeatDirection = 0;
    }

    if (action == Select && down) {
        lastStart = -1;
    }

    if (!down) {
        earlyResult &= ~bit;
        return;
    }

    bool lane = action >= Key1 && action <= Key7;
    if (s.screen == Screen::Result) {
        if (closing || fade >= 0 || !(lane || action == Leave || action == Open)) {
            return;
        }

        if (now - since <= timing.input) {
            earlyResult |= bit;
        } else if (!s.course && action == Key6) {
            if (!graphBeforeInput) {
                graphBeforeInput = s.graph;
            }
            s.graph = (s.graph + 1) % 6;
        } else if (closeRequested < 0) {
            closeRequested = now;
        }
    } else if (s.screen == Screen::Game) {
        if (s.lockSpeed || closing || s.skin.autoplay || s.skin.playback) {
            return;
        }

        auto &v = s.options.view;
        if (action == Start && !pressed(Select)) {
            if (startPad == pad && lastStart >= 0 && now >= lastStart && now - lastStart < 500000) {
                showAmounts = true;
                int before = v.effectiveCover();
                v.sudden = !v.sudden;
                if (before != v.effectiveCover()) {
                    s.manualSpeed = 0;
                }
                lastStart = -1;
            } else {
                startPad = pad;
                lastStart = now;
            }
        }

        if (pressed(Start) == pressed(Select)) {
            return;
        }

        if (scratch) {
            int direction = action == Scratch ? 1 : -1;
            if (pressed(Start)) {
                if (pressed(Scratch) && pressed(SecondScratch)) {
                    return;
                }

                repeatDirection = direction;
                repeatStart = repeatStep = now;
            }
            adjust(s, direction);
        }

        if (lane) {
            int step = (action - Key1) % 2 ? 1 : -1;
            if (pressed(Select)) {
                adjust(s, step);
            } else if (!v.fix) {
                int next = v.speed + step * 25;
                if (next > 0 && next < 2000) {
                    v.speed = next;
                }
            } else {
                float current =
                    s.manualSpeed ? s.manualSpeed : Timeline::fixedSpeed(v, referenceBpm);
                if (!entrySpeed) {
                    entrySpeed = current;
                }
                float next = current + step * entrySpeed * .25f;
                if (next > 0 && next < 20) {
                    s.manualSpeed = next;
                }
            }
        }
    }
}

ReplayMode Flow::replayOptions(LaneView &view, const LaneView &saved) const {
    if (!pressed(Key2) && !pressed(Key3) && !pressed(Key5)) {
        view = saved;
        view.gauge = std::min(5, view.gauge + pressed(Key6) + 2 * pressed(Key4));
        return ReplayMode::Playback;
    }

    if (pressed(Key2) || pressed(Key3)) {
        view.mode = saved.mode;
    }

    if (pressed(Key5)) {
        view.speed = saved.speed;
        view.fix = saved.fix;
        view.duration = saved.duration;
        view.sudden = saved.sudden;
        view.lifted = saved.lifted;
        view.cover = saved.cover;
        view.lift = saved.lift;
    }

    return pressed(Key2) ? ReplayMode::Pattern : ReplayMode::Fresh;
}

Command Flow::failureRetry() const {
    if (pressed(Start) == pressed(Select)) {
        return Command::None;
    }

    return pressed(Start) ? Command::Reroll : Command::Retry;
}

Command Flow::advance(Snapshot &s, int64_t now) {
    auto elapsed = now - since;
    bool chord = pressed(Start) && pressed(Select);
    if (s.screen == Screen::Game) {
        if (s.skin.autoplay && s.skin.fullCombo && (pressed(Start) || pressed(Select))) {
            return Command::Leave;
        }

        if (!chord) {
            both = -1;
        } else if (both < 0) {
            both = now;
        } else if (now - both > 1000000) {
            return Command::Leave;
        }

        if (repeatDirection && now - repeatStep > 50000) {
            adjust(s, repeatDirection * (now - repeatStart > 500000 ? 10 : 1));
            repeatStep = now;
        }
        s.showAmounts = showAmounts;
        s.adjusting = pressed(Start) || pressed(Select);
        if (ready < 0 && !s.adjusting && elapsed > timing.load && now - released > 1000000) {
            ready = now;
            cue(audio::Ready);
        }
        s.ready = ready >= 0;
        if (s.ready && now - ready > timing.play) {
            return Command::Audio;
        }

        return Command::None;
    }

    bool fading = fade >= 0;
    bool decide = s.screen == Screen::Decide;
    if (!decide) {
        s.displayedGraph = graphBeforeInput.value_or(s.graph);
        graphBeforeInput.reset();
        s.skin.fade = fade < 0 ? -1 : fade - since;
    }
    // Commit close after draining the pump so a simultaneous graph change
    // works in either event order. Early taps must still be held at the gate.
    if (!decide && fade < 0 && elapsed > timing.input) {
        constexpr unsigned graph = 1u << Key6;
        if (!s.course && (earlyResult & graph)) {
            s.graph = (s.graph + 1) % 6;
        }

        if (closeRequested >= 0) {
            fade = closeRequested;
        } else if (earlyResult & ~graph) {
            fade = now;
        }
        earlyResult = 0;
    }

    if (decide && s.skin.inputStart < 0 && elapsed / 1000 > timing.input / 1000) {
        s.skin.inputStart = elapsed;
    }
    // Timeout is processed before drawing, input after drawing.
    if (decide && fade >= 0) {
        s.skin.fade = fade - since;
    }

    if (decide && fade < 0 && elapsed / 1000 > timing.scene / 1000) {
        fade = now;
        s.skin.fade = elapsed;
    }

    if (fade < 0 && decide && elapsed / 1000 > timing.input / 1000) {
        cancelled = pressed(Leave) || chord;
        if (cancelled || pressed(Key1) || pressed(Key3) || pressed(Key5) || pressed(Key7) ||
            pressed(Open)) {
            fade = now;
        }
    }

    if (!decide && fade < 0 && elapsed > timing.scene) {
        fade = since + timing.scene;
    }

    if (fade < 0) {
        return Command::None;
    }

    if (!decide && !fading) {
        cue(audio::Close);
    }
    s.fade = timing.fade ? std::clamp(double(now - fade) / timing.fade, 0., 1.) : 1.;
    if (decide ? (now - fade) / 1000 <= timing.fade / 1000 : now - fade <= timing.fade) {
        return Command::None;
    }

    if (decide) {
        return cancelled ? Command::Leave : Command::Play;
    }

    cue(audio::Silence);
    if (s.course || s.skin.playback) {
        return Command::Leave;
    }

    if (pressed(Key5)) {
        return Command::Reroll;
    }

    if (pressed(Key7)) {
        return Command::Retry;
    }

    return Command::Leave;
}
} // namespace play
