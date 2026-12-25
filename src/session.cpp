#include "audition.hpp"
#include "time_units.hpp"
#include "failure.hpp"
#include "device.hpp"
#include "frame.hpp"
#include "latency.hpp"
#include "stage.hpp"
#include "obs.hpp"
#include <algorithm>
#include <utility>

namespace play {
namespace fs = std::filesystem;

bool Stage::displayEvent(SDL_Window *window, settings::Editor *editor, const SDL_Event &e,
                         bool accepted) {
    bool handled = editor && editor->screen.event(e, accepted, false, editor->active.display);
    if (handled || e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
        SDL_Point size;
        if (SDL_GetWindowSizeInPixels(window, &size.x, &size.y) && size.x > 0 && size.y > 0) {
            output = size;
        }
    }

    return handled;
}

Attempt::Attempt(const Timeline &t, const audio::Song &song, bms::Mapping mapping,
                 settings::LaneView v, const replay::Data *data, audio::LatencyTrace *trace,
                 std::optional<scoring::CourseGauge> gauge)
    : timeline(t),
      judge(t.notes, {t.rules.total, t.rules.rank, scoring::Gauge(v.gauge), scoring::Shift(v.shift),
                      scoring::Gauge(v.bottom), enabled(v.assist, Assist::WidenJudgment),
                      t.assistLevel(v.mode, v.assist), gauge}),
      playback(data), destination(mapping), engine(song, t.autoplay || data, trace) {
    view.skin.autoplay = t.autoplay;
    view.skin.playback = bool(data);
    flow.configureSpeed(t, v);
    recording.view = v;
    view.options.view = v;
    for (int i = 0; i < 8; i++) {
        source.at(mapping[i]) = i;
    }
}

void Attempt::input(int lane, bool down, int64_t captureUs, bool focus) {
    if (timeline.autoplay || playback) {
        return;
    }

    if (lane < 0 || lane >= 8 || view.screen != Screen::Game) {
        return;
    }

    const unsigned bit = 1u << lane;
    if (bool(view.held & bit) == down) {
        return;
    }

    constexpr int scratchLane = 7;
    const int direction = lane == scratchLane && lastAttack < 0 ? -1 : 1;
    edge(lane, down, captureUs, focus, direction);
}

void scheduleAutoplay(audio::Song &song, const Timeline &timeline) {
    for (auto [time, index, tail] : timeline.actions) {
        auto &groups = song.keys.at(timeline.notes[index].lane + 8 * tail);
        if (auto it = groups.find(time); it != groups.end()) {
            for (auto clip : it->second) {
                song.bgm.emplace_back(audio::frame(time), clip, true);
            }
        }
    }

    std::ranges::stable_sort(song.bgm, {}, &audio::Song::Background::frame);
}

void Attempt::automate(int64_t through) {
    auto &skin = view.skin;
    while (nextAction < timeline.actions.size() && timeline.actions[nextAction].timeUs <= through) {
        auto [time, index, tail] = timeline.actions[nextAction++];
        auto &note = timeline.notes[index];
        int lane = destination[note.lane];
        bool reverse = tail && note.lane == 7 && note.type != bms::Hold::LN;
        judge.input({note.lane, time, !tail || reverse, reverse ? -1 : 1});
        if (!tail || reverse) {
            view.held |= 1u << lane;
            skin.presses[lane] = skin.us + 1;
        }
    }
    judge.advance(through);
    for (int lane = 0; lane < 8; ++lane) {
        if ((view.held & (1u << lane)) && !judge.heldNote(source[lane]) &&
            skin.us / 1000 - (skin.presses[lane] - 1) / 1000 > 80) {
            view.held &= ~(1u << lane);
            skin.releases[lane] = skin.us + 1;
        }
    }
}

void Attempt::advanceJudge(int64_t time) {
    while (nextMine < timeline.mines.size() && timeline.mines[nextMine].timeUs <= time) {
        const auto &mine = timeline.mines[nextMine++];
        judge.advance(mine.timeUs);
        if (judge.result().stopped) {
            break;
        }

        if (pressure & (1u << mine.lane)) {
            judge.mine(mine.timeUs, mine.damage);
            engine.extra(mine.lane, true, mine.timeUs, mine.timeUs);
            if (judge.result().stopped) {
                break;
            }
        }
    }
    judge.advance(time);
}

void Attempt::emptyKey(int lane, int64_t time) {
    auto &sounds = timeline.assignments.at(lane);
    if (sounds.empty()) {
        engine.auditionKey(lane, false, time, time);
        return;
    }

    auto it = sounds.lower_bound(time);
    if (it != sounds.begin()) {
        --it;
    } else {
        while (it != sounds.end() && it->second == Timeline::Sound::Hidden) {
            ++it;
        }
    }

    if (it == sounds.end() || it->second == Timeline::Sound::Mine) {
        return;
    }

    if (it->second == Timeline::Sound::Head) {
        engine.auditionKey(lane, false, it->first, time);
    } else {
        engine.extra(lane, false, it->first, time);
    }
}

void Attempt::edge(int lane, bool down, int64_t captureUs, bool focus, int direction,
                   bool otherHeld) {
    if (auto time = engine.edge(source[lane], !down, captureUs, 0, false)) {
        if (*time <= watermark) {
            ++lateEdges;
            view.loss = true;
        }
        replay::Event e{std::max(*time, watermark + 1), lane, down, direction, focus, otherHeld};
        if (!overflow && recording.events.size() < replay::limit && e.timeUs >= -10000000 &&
            e.timeUs <= bms::maxDurationUs) {
            recording.events.push_back(e);
        } else {
            ++replayRejected;
            overflow = true;
        }

        if (down && !focus) {
            engine.beginAttack(source[lane], captureUs);
        }
        apply(e);
        engine.endAttack();
        if (overlay) {
            overlay->edge(lane, down, direction, focus);
        }
    }
}

void Attempt::apply(replay::Event event) {
    // The replay timestamp already includes the live late-delivery clamp.
    auto [at, lane, down, direction, focus, otherHeld] = event;
    const unsigned bit = 1u << lane;
    int src = source[lane];
    advanceJudge(at - 1);
    if (down || otherHeld) {
        pressure |= 1u << src;
    } else {
        pressure &= ~(1u << src);
    }

    auto held = judge.heldNote(src);
    bool charge = held && timeline.notes[*held].type != bms::Hold::LN;
    auto &early = earlyAudio[src];
    if (early && at > timeline.notes[*early].startUs) {
        early.reset();
    }

    auto before = judge.result().trace.size();
    judge.input({src, at, down, direction}, otherHeld);
    const auto &trace = judge.result().trace;
    bool hit = trace.size() > before && trace.back().grade != scoring::Grade::Empty;
    if (hit && timeline.notes[trace.back().note].type != bms::Hold::LN) {
        auto &event = trace.back();
        auto &note = timeline.notes[event.note];
        if (event.tail && event.grade >= scoring::Grade::Bad && note.type == bms::Hold::HCN &&
            at <= note.startUs) {
            early = event.note;
        }

        if (event.tail && !down && event.grade >= scoring::Grade::Bad && event.offsetUs > 0 &&
            !(otherHeld && note.type == bms::Hold::HCN)) {
            engine.endpoint(src, false, note.startUs, at, true);
        }

        if (!focus) {
            engine.endpoint(src, event.tail, event.tail ? *note.endUs : note.startUs, at);
        }
    } else if (down && !focus && !held && !early && !judge.passing(src)) {
        if (trace.size() > before) {
            engine.auditionKey(src, false, timeline.notes[trace.back().note].startUs, at);
        } else if (auto head = judge.heldNote(src)) {
            engine.auditionKey(src, false, timeline.notes[*head].startUs, at);
        } else {
            emptyKey(src, at);
        }
    } else if (!charge && !focus && !(down && held) && ((!early && !judge.passing(src)) || hit) &&
               (down || held || !(timeline.rules.cn || timeline.rules.hcn))) {
        engine.auditionKey(src, !down, at, at);
    }

    if (early && (!hit || trace.back().note != *early)) {
        engine.endpoint(src, false, timeline.notes[*early].startUs, at, !(down || otherHeld));
    }

    if (auto body = judge.passing(src);
        body && body != judge.heldNote(src) &&
        (!hit || trace.back().note != *body || trace.back().grade >= scoring::Grade::Bad)) {
        engine.endpoint(src, false, timeline.notes[*body].startUs, at, !judge.gaining(src));
    }

    if (down || otherHeld) {
        view.held |= bit;
    } else {
        view.held &= ~bit;
    }
    (down ? view.skin.presses : view.skin.releases)[lane] = (playback ? view.skin.us : at) + 1;
}

namespace {
constexpr unsigned alternateScratch = 1u << 8;

constexpr unsigned controllerMask(int lane) {
    return (1u << lane) | (lane == 7 ? alternateScratch : 0u);
}
} // namespace

void Attempt::scratch(int attack, int64_t us, bool silent) {
    bool held = (keyboardHeld & (1u << 7)) || (buttonHeld & controllerMask(7)) || motion.direction;
    bool positive = (keyboardHeld & (1u << 7)) || (buttonHeld & (1u << 7)) || motion.direction > 0;
    bool negative = (buttonHeld & alternateScratch) || motion.direction < 0;
    // A second direction cannot take ownership of an ordinary long note.
    if (judge.holdingScratch()) {
        if (auto time = engine.edge(7, false, us, 0, false)) {
            advanceJudge(std::max(*time, watermark + 1) - 1);
        }
    }

    if (auto index = judge.heldNote(7); index && timeline.notes[*index].type != bms::Hold::LN) {
        if (attack) {
            edge(7, true, us, silent, attack);
            // The scorer keeps the original owner independently of current pressure.
            lastAttack = attack;
        } else if ((view.held & (1u << 7)) &&
                   (!held || (lastAttack && !(lastAttack > 0 ? positive : negative)))) {
            edge(7, false, us, silent, lastAttack < 0 ? -1 : 1, held);
            lastAttack = 0;
        }

        return;
    }

    if (judge.holdingScratch()) {
        if (lastAttack && (lastAttack > 0 ? positive : negative)) {
            return;
        }
        // An axis reversal releases before pressing at the same timestamp.
        if (lastAttack || !attack) {
            edge(7, false, us, silent, lastAttack < 0 ? -1 : 1, held);
        }

        if (attack) {
            edge(7, true, us, silent, attack);
        }
        lastAttack = attack;
        return;
    }

    if (attack && attack != lastAttack && (view.held & (1u << 7))) {
        input(7, false, us, true);
    }

    if (attack) {
        lastAttack = attack;
    }
    input(7, held, us, silent);
    if (!held) {
        lastAttack = 0;
    } else if (!attack && !(lastAttack > 0 ? positive : negative)) {
        lastAttack = 0; // The surviving source did not make a new attack.
    }
}

void Attempt::expireMotion(int64_t us) {
    if (motion.expire(us)) {
        scratch(0, motion.deadline);
    }
}

void Attempt::axis(int value, int64_t us) {
    if (timeline.autoplay || playback) {
        return;
    }

    expireMotion(us);
    if (view.screen != Screen::Game || !engine.active()) {
        return;
    }

    auto c = view.options.calibration();
    if (!c.axis) {
        return;
    }

    if (auto attack = motion.sample(c, value, us)) {
        scratch(attack, us);
    }
}

void Attempt::key(SDL_Scancode code, bool down, int64_t captureUs, bool repeat) {
    expireMotion(captureUs);
    if (repeat) {
        return;
    }

    if (timeline.autoplay || playback) {
        if (code >= SDL_SCANCODE_1 && code <= SDL_SCANCODE_4) {
            unsigned bit = 1u << (code - SDL_SCANCODE_1);
            speeds = down ? speeds | bit : speeds & ~bit;
            engine.speed(speeds);
        }

        return;
    }
    // Both physical Enter keys share a binding. Release after the last up.
    if (settings::normalize(code) == SDL_SCANCODE_RETURN) {
        unsigned bit = code == SDL_SCANCODE_RETURN ? 1u : 2u;
        if (down) {
            enterHeld |= bit;
        } else {
            enterHeld &= ~bit;
        }
        down = enterHeld != 0;
    }
    int lane = view.options.lane(code);
    if (lane < 0) {
        return;
    }

    const unsigned bit = 1u << lane;
    if (down && (keyboardHeld & bit)) {
        return;
    }

    if (down) {
        keyboardHeld |= bit;
    } else {
        keyboardHeld &= ~bit;
    }

    if (lane == 7) {
        return scratch(down ? 1 : 0, captureUs);
    }

    input(lane, down || (buttonHeld & controllerMask(lane)), captureUs);
}

void Attempt::button(int action, bool down, int64_t captureUs) {
    if (timeline.autoplay || playback) {
        return;
    }

    expireMotion(captureUs);
    int lane = action == settings::SecondScratch ? 7 : action - settings::Key1;
    if (lane < 0 || lane >= 8) {
        return;
    }

    const unsigned bit = 1u << lane;
    unsigned sourceBit = action == settings::SecondScratch ? alternateScratch : bit;
    if (down && (buttonHeld & sourceBit)) {
        return;
    }

    if (down) {
        buttonHeld |= sourceBit;
    } else {
        buttonHeld &= ~sourceBit;
    }

    if (lane == 7) {
        return scratch(down ? (action == settings::SecondScratch ? -1 : 1) : 0, captureUs);
    }

    bool held = (keyboardHeld & bit) || (buttonHeld & controllerMask(lane));
    input(lane, held, captureUs);
}

void Attempt::disconnect(int64_t captureUs) {
    if (timeline.autoplay || playback) {
        return;
    }

    expireMotion(captureUs);
    motion = {};
    buttonHeld = 0;
    scratch(0, captureUs, true);
    for (int i = 0; i < 7; i++) {
        if (!(keyboardHeld & (1u << i))) {
            input(i, false, captureUs, true);
        }
    }
}

void Attempt::blur(int64_t captureUs) {
    if (timeline.autoplay || playback) {
        speeds = 0;
        engine.speed(0);
        return;
    }

    expireMotion(captureUs);
    motion = {};
    buttonHeld = keyboardHeld = enterHeld = 0;
    for (int i = 0; i < 8; i++) {
        input(i, false, captureUs, true);
    }

    auto hold = judge.heldNote(7);
    if (!hold || timeline.notes[*hold].type == bms::Hold::LN) {
        lastAttack = 0;
    }
}

void Snapshot::observe(const scoring::Outcome &event, const Timeline &timeline) {
    skin.judgment = skin.us;
    ++skin.counts[int(event.grade)];
    if (event.offsetUs >= 0) {
        ++skin.fastCounts[int(event.grade)];
    }

    if (event.levels[int(event.active)] < 100) {
        skin.maximum = 0;
    } else if (!skin.maximum) {
        skin.maximum = skin.us + 1;
    }

    if (!skin.fullCombo && event.combo == int(timeline.judgments)) {
        skin.fullCombo = skin.us + 1;
    }
    // AbstractResult uses a +/-150 ms timing histogram. The duration
    // average instead charges a full second for a missed note.
    if (event.grade != scoring::Grade::Empty) {
        auto &stats = skin.statistics;
        auto ms = event.offsetUs / 1000;
        bool miss = event.grade == scoring::Grade::Miss;
        stats.absoluteUs += miss ? 1000000 : std::abs(event.offsetUs);
        if (!miss && ms >= -150 && ms <= 150) {
            ++stats.samples;
            stats.sumMs += ms;
            stats.squaresMs += ms * ms;
        }
    }

    if (event.grade != scoring::Grade::PG) {
        ++(event.offsetUs >= 0 ? skin.early : skin.late);
    }

    if (event.grade <= scoring::Grade::Great) {
        skin.bombs[timeline.notes[event.note].lane] = skin.us + 1;
    }
    skin.maxCombo = std::max(skin.maxCombo, event.combo);
}

void Snapshot::advanceTimers(const Timeline &timeline, bool laneActive) {
    if (!skin.playing()) {
        return;
    }
    // Advance on the publisher clock even when presentation drops a frame.
    if (previousPlayTick < 0 || (!skin.shiftedPlay && skin.us == skin.play)) {
        skin.rhythm = skin.play;
    } else if (skin.us > previousPlayTick) {
        auto bpm = laneActive ? timeline.segment(std::max<int64_t>(0, now)).running : 0.;
        bpm = std::clamp(bpm, 0., 1000000.);
        rhythmOrigin += int64_t((skin.us - previousPlayTick) * (1 - bpm / 60.));
        if (now >= 0 && timeline.musicalDistance(now) >= nextMeasure) {
            ++nextMeasure;
            rhythmOrigin = skin.us;
        }
        skin.rhythm = rhythmOrigin;
    }
    previousPlayTick = skin.us;
    if (timeline.autoplay || skin.playback) {
        skin.play = skin.us - std::max<int64_t>(0, now);
        skin.shiftedPlay = true;
    }

    if (skin.ended < 0 && now > timeline.finishUs - 5000000) {
        skin.ended = skin.us;
    }
}

void Attempt::tick(int64_t nowUs) {
    if (view.screen != Screen::Game || !engine.active()) {
        return;
    }

    expireMotion(nowUs);
    view.now = std::max(view.now, engine.songTime(nowUs));
    if (timeline.autoplay) {
        automate(view.now);
    } else {
        if (playback) {
            while (cursor < playback->events.size() &&
                   playback->events[cursor].timeUs <= view.now) {
                apply(playback->events[cursor++]);
            }
        }
        watermark = std::max(watermark, view.now - 20000);
        advanceJudge(watermark);
    }

    auto &result = judge.result();
    if (!seen && view.initial == 100 && view.options.view.gauge >= 3) {
        view.skin.maximum = 1;
    }

    while (seen < judge.settled()) {
        view.last = result.trace[seen++];
        view.observe(*view.last, timeline);
        advanceRival(view.last->ex);
        auto &v = view.options.view;
        auto offset = view.last->offsetUs;
        if (v.autoTiming && view.last->grade <= scoring::Grade::Good &&
            std::abs(offset) <= 150000) {
            v.offset = std::clamp(v.offset - int((offset + (offset >= 0 ? 15000 : -15000)) / 30000),
                                  -500, 500);
        }

        if (view.last->grade == scoring::Grade::Bad || view.last->grade == scoring::Grade::Miss) {
            view.miss = view.last->timeUs;
        }
    }

    if (timeline.hasHolds) {
        for (int lane = 0; lane < 8; ++lane) {
            view.passing[lane] = judge.passing(source[lane]);
            view.gaining[lane] = judge.gaining(source[lane]);
            view.heldNotes[lane] = judge.heldNote(source[lane]);
            view.skin.holds[lane] = view.heldNotes[lane] ? view.skin.presses[lane] : 0;
        }
    }
    view.gaugeTick.reset();
    if (!result.ticks.empty() && result.ticks.back().judgments == seen) {
        auto &tick = result.ticks.back();
        view.gaugeTick = tick;
        if (view.last) {
            view.last->levels = tick.levels;
            view.last->active = tick.active;
        }

        if (tick.levels[int(tick.active)] < 100) {
            view.skin.maximum = 0;
        } else if (!view.skin.maximum) {
            view.skin.maximum = view.skin.us + 1;
        }
    }
    view.loss |= engine.lost || engine.overloaded;
    if (timeline.autoplay) {
        flow.closing = result.stopped || view.now / 1000 > timeline.finishUs / 1000;
        return;
    }

    if (result.stopped || watermark >= timeline.finishUs) {
        view.graph = view.gaugeTick ? int(view.gaugeTick->active)
                     : view.last    ? int(view.last->active)
                                    : view.options.view.gauge;
        auto margin = timeline.notes.empty()
                          ? 0
                          : std::max<int64_t>(0, 1000000 - timeline.notes.front().startUs);
        auto samples = std::make_shared<Snapshot::Graph>(1 + (timeline.finishUs + margin) / 500000);
        size_t cursor = 0, tick = 0;
        for (size_t i = 0; i < samples->size(); ++i) {
            auto time = int64_t(i) * 500000 - margin;
            while (cursor < result.trace.size() && result.trace[cursor].timeUs <= time) {
                ++cursor;
            }
            (*samples)[i] = cursor ? result.trace[cursor - 1].levels
                                   : std::array<float, 6>{20, 20, 20, view.initial, 100, 100};
            while (tick < result.ticks.size() && result.ticks[tick].timeUs <= time) {
                ++tick;
            }

            if (tick && result.ticks[tick - 1].judgments == cursor) {
                (*samples)[i] = result.ticks[tick - 1].levels;
            }
        }
        view.levels = std::move(samples);
        view.judgments = std::make_shared<const std::vector<scoring::Outcome>>(result.trace);
        // Gameplay still owns the window through its closing animation.
        flow.closing = true;
        view.screen = Screen::Result;
        // The editor still tracks physical holds until release across screens.
        view.held = 0;
        view.lamp = result.lamp;
    }
}

void Attempt::startMatch(std::span<const history::Match> lineup) {
    remaining = lineup;
    view.rival.reset();
    if (!remaining.empty()) {
        view.rival = remaining.front();
    }
}

void Attempt::advanceRival(int ex) {
    while (remaining.size() > 1 && ex > remaining.front().target) {
        remaining = remaining.subspan(1);
        view.rival = remaining.front();
    }
}

void Attempt::settleMatch(history::Matches &writes, const fs::path &path,
                          const history::Record &record, bool reachedResult) {
    if (settled || !view.rival || !view.skin.playing() || timeline.autoplay || playback ||
        timeline.assisted(view.mode, view.options.view.assist)) {
        return;
    }
    // An exit can precede the next display tick.
    advanceRival(record.ex);
    view.rival->early = !reachedResult || result().stopped;
    writes.submit(path, record, *view.rival);
    view.matchPending = writes.pending();
    settled = true;
}

Command dispatch(Attempt &attempt, const SDL_Event &e, SDL_WindowID window, int64_t captureUs,
                 bool carried) {
    auto &s = attempt.view;
    if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST && e.window.windowID == window) {
        attempt.flow.release(false);
        attempt.flow.release(true);
        if (s.screen == Screen::Game) {
            attempt.blur(captureUs);
        }
    }

    if ((e.type != SDL_EVENT_KEY_DOWN && e.type != SDL_EVENT_KEY_UP) || e.key.windowID != window ||
        e.key.repeat) {
        return Command::None;
    }

    using namespace settings;
    auto code = normalize(e.key.scancode);
    auto &keys = s.options.keys;
    if (e.key.down && s.screen == Screen::Result && code >= SDL_SCANCODE_1 &&
        code <= SDL_SCANCODE_4) {
        if (!attempt.flow.closing && attempt.flow.fade < 0 &&
            captureUs - attempt.flow.since > attempt.flow.timing.input) {
            attempt.saveSlot = code - SDL_SCANCODE_1;
        }

        return Command::None;
    }

    if (e.key.down && code == keys[Leave] &&
        (s.screen == Screen::Game || (s.course && attempt.flow.closing))) {
        return Command::Leave;
    }

    int action = -1;
    for (int i = Start; i <= Scratch; i++) {
        if (keys[i] == code) {
            action = i;
        }
    }

    if ((s.screen == Screen::Decide && code == keys[Open]) ||
        (s.screen == Screen::Result && code == SDL_SCANCODE_RETURN)) {
        action = Open;
    }
    attempt.flow.edge(s, action, e.key.down, false, captureUs, carried);
    if (s.screen == Screen::Game &&
        (s.skin.autoplay || s.skin.playback || attempt.engine.active())) {
        attempt.key(e.key.scancode, e.key.down, captureUs);
    }

    return Command::None;
}

Command joystick(Attempt &attempt, settings::Editor &editor, const SDL_Event &event, bool focused,
                 int64_t time, bool carried) {
    using namespace settings;
    attempt.expireMotion(time);
    if (event.type == SDL_EVENT_JOYSTICK_AXIS_MOTION && editor.acceptsAxis(event.jaxis, focused)) {
        auto &flow = attempt.flow;
        if (attempt.view.screen == Screen::Game && !attempt.view.skin.autoplay &&
            !attempt.view.skin.playback && (flow.pressed(Start) || flow.pressed(Select))) {
            flow.motion.expire(time);
            int direction =
                flow.motion.sample(attempt.view.options.calibration(), event.jaxis.value, time);
            if (direction) {
                flow.adjust(attempt.view, direction);
            }
            flow.motion.direction = 0;
        }
        attempt.axis(event.jaxis.value, time);
    }

    auto previous = editor.current();
    int edge = editor.joystick(event, focused);
    if (previous && previous != editor.current()) {
        attempt.flow.release(true);
        attempt.disconnect(time);
    }

    if (edge) {
        int action = attempt.view.options.pad.action(std::abs(edge));
        attempt.flow.edge(attempt.view, action, edge > 0, true, time, carried);
        if (attempt.view.screen == Screen::Game && attempt.engine.active() &&
            ((action >= Key1 && action <= Scratch) || action == SecondScratch)) {
            attempt.button(action, edge > 0, time);
        }
    }

    return Command::None;
}

Command sessionEvent(Attempt &attempt, settings::Editor *editor, settings::InputFocus &focus,
                     const SDL_Event &e, Uint64 start, Uint64 returnedAt) {
    // The queue is already past confirmation. Different devices can timestamp
    // events in the same batch out of order. Reject prior sessions only.
    bool carried = false;
    // Across the final Decide poll carry only system holds into loading.
    // A late lane edge must never trigger an adjustment or a judgment.
    if (attempt.view.screen == Screen::Game && !attempt.engine.active() &&
        e.common.timestamp < start) {
        const auto &options = attempt.view.options;
        if (e.type == SDL_EVENT_JOYSTICK_BUTTON_DOWN) {
            auto action = options.pad.action(e.jbutton.button + 1);
            if (action == settings::Start || action == settings::Select) {
                carried = true;
            }
        } else if (e.type == SDL_EVENT_KEY_DOWN) {
            auto code = settings::normalize(e.key.scancode);
            if (code == options.keys[settings::Start] || code == options.keys[settings::Select]) {
                carried = true;
            }
        }
    }

    auto cutoff = attempt.view.screen == Screen::Decide || carried ? returnedAt : start;
    focus.observe(e);
    if (editor && e.type >= SDL_EVENT_JOYSTICK_AXIS_MOTION &&
        e.type <= SDL_EVENT_JOYSTICK_REMOVED) {
        return joystick(attempt, *editor, e, focus.accepts(e, cutoff),
                        audio::capture(std::max(start, e.common.timestamp), &attempt.engine,
                                       e.common.timestamp),
                        carried);
    }

    if (e.type == SDL_EVENT_KEY_DOWN && !focus.active) {
        return Command::None;
    }

    if (e.common.timestamp < cutoff && e.type != SDL_EVENT_KEY_UP &&
        e.type != SDL_EVENT_WINDOW_FOCUS_LOST) {
        return Command::None;
    }

    return dispatch(attempt, e, focus.window, audio::capture(e.common.timestamp, &attempt.engine),
                    carried);
}

void applyVolume(audio::Song &song, const settings::Options &levels) {
    const float gain =
        levels.volume / 100.f * (levels.normalizeCharts ? audio::chartGain(song) : 1.f);
    song.keyGain = gain * levels.keysound / 100.f;
    song.musicGain = gain * levels.music / 100.f;
}

void restart(Snapshot &s, RetrySeeds &seeds, Command command, bool assisted, bool branches,
             std::mt19937 &rng) {
    if (command != Command::Play) {
        seeds = retrySeeds(seeds.placement, command == Command::Reroll, assisted, branches, rng);
    }
    // Quick retry enters Game directly and bypasses the Result save.
    bool autoplay = s.skin.autoplay;
    s = Snapshot{Screen::Game, s.mode, s.options};
    s.skin.autoplay = autoplay;
    s.hidden = !s.options.visible && !(autoplay && s.options.view.autoBga);
}
} // namespace play
