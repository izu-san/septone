#include "course.hpp"
#include "device.hpp"
#include "frame.hpp"
#include "latency.hpp"
#include "stage.hpp"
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
    : timeline(t), judge(t.notes, {t.rules.total, t.rules.rank, scoring::Gauge(v.gauge),
                                   scoring::Shift(v.shift), scoring::Gauge(v.bottom),
                                   bool(v.assist & 1), t.assistLevel(v.mode, v.assist), gauge}),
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
                song.bgm.emplace_back(audio::frame(time), clip);
            }
        }
    }

    std::stable_sort(song.bgm.begin(), song.bgm.end(),
                     [](auto a, auto b) { return a.first < b.first; });
}

void Attempt::automate(int64_t through) {
    auto &skin = view.skin;
    while (nextAction < timeline.actions.size() && timeline.actions[nextAction].time <= through) {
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
    while (nextMine < timeline.mines.size() && timeline.mines[nextMine].time <= time) {
        const auto &mine = timeline.mines[nextMine++];
        judge.advance(mine.time);
        if (judge.result().stopped) {
            break;
        }

        if (pressure & (1u << mine.lane)) {
            judge.mine(mine.time, mine.damage);
            engine.extra(mine.lane, true, mine.time, mine.time);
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
            view.loss = true;
        }
        replay::Event e{std::max(*time, watermark + 1), lane, down, direction, focus, otherHeld};
        if (!overflow && recording.events.size() < replay::limit && e.time >= -10000000 &&
            e.time <= 86400000000LL) {
            recording.events.push_back(e);
        } else {
            overflow = true;
        }

        if (down && !focus) {
            engine.beginAttack(source[lane], captureUs);
        }
        apply(e);
        engine.endAttack();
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
    if (early && at > timeline.notes[*early].start) {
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
            at <= note.start) {
            early = event.note;
        }

        if (event.tail && !down && event.grade >= scoring::Grade::Bad && event.offset > 0 &&
            !(otherHeld && note.type == bms::Hold::HCN)) {
            engine.endpoint(src, false, note.start, at, true);
        }

        if (!focus) {
            engine.endpoint(src, event.tail, event.tail ? *note.end : note.start, at);
        }
    } else if (down && !focus && !held && !early && !judge.passing(src)) {
        if (trace.size() > before) {
            engine.auditionKey(src, false, timeline.notes[trace.back().note].start, at);
        } else if (auto head = judge.heldNote(src)) {
            engine.auditionKey(src, false, timeline.notes[*head].start, at);
        } else {
            emptyKey(src, at);
        }
    } else if (!charge && !focus && !(down && held) && ((!early && !judge.passing(src)) || hit) &&
               (down || held || !(timeline.rules.cn || timeline.rules.hcn))) {
        engine.auditionKey(src, !down, at, at);
    }

    if (early && (!hit || trace.back().note != *early)) {
        engine.endpoint(src, false, timeline.notes[*early].start, at, !(down || otherHeld));
    }

    if (auto body = judge.passing(src);
        body && body != judge.heldNote(src) &&
        (!hit || trace.back().note != *body || trace.back().grade >= scoring::Grade::Bad)) {
        engine.endpoint(src, false, timeline.notes[*body].start, at, !judge.gaining(src));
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
    if (event.offset >= 0) {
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
        auto ms = event.offset / 1000;
        bool miss = event.grade == scoring::Grade::Miss;
        stats.absoluteUs += miss ? 1000000 : std::abs(event.offset);
        if (!miss && ms >= -150 && ms <= 150) {
            ++stats.samples;
            stats.sumMs += ms;
            stats.squaresMs += ms * ms;
        }
    }

    if (event.grade != scoring::Grade::PG) {
        ++(event.offset >= 0 ? skin.early : skin.late);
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

    if (skin.ended < 0 && now > timeline.finish - 5000000) {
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
            while (cursor < playback->events.size() && playback->events[cursor].time <= view.now) {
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
        auto offset = view.last->offset;
        if (v.autoTiming && view.last->grade <= scoring::Grade::Good &&
            std::abs(offset) <= 150000) {
            v.offset = std::clamp(v.offset - int((offset + (offset >= 0 ? 15000 : -15000)) / 30000),
                                  -500, 500);
        }

        if (view.last->grade == scoring::Grade::Bad || view.last->grade == scoring::Grade::Miss) {
            view.miss = view.last->time;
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
        flow.closing = result.stopped || view.now / 1000 > timeline.finish / 1000;
        return;
    }

    if (result.stopped || watermark >= timeline.finish) {
        view.graph = view.gaugeTick ? int(view.gaugeTick->active)
                     : view.last    ? int(view.last->active)
                                    : view.options.view.gauge;
        auto margin = timeline.notes.empty()
                          ? 0
                          : std::max<int64_t>(0, 1000000 - timeline.notes.front().start);
        auto samples = std::make_shared<Snapshot::Graph>(1 + (timeline.finish + margin) / 500000);
        size_t cursor = 0, tick = 0;
        for (size_t i = 0; i < samples->size(); ++i) {
            auto time = int64_t(i) * 500000 - margin;
            while (cursor < result.trace.size() && result.trace[cursor].time <= time) {
                ++cursor;
            }
            (*samples)[i] = cursor ? result.trace[cursor - 1].levels
                                   : std::array<float, 6>{20, 20, 20, view.initial, 100, 100};
            while (tick < result.ticks.size() && result.ticks[tick].time <= time) {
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

namespace {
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
} // namespace

void persist(Snapshot &view, std::optional<history::Record> &pending, const fs::path &path) {
    if (view.skin.autoplay || view.skin.playback || !pending) {
        return;
    }

    view.scores = {pending->ex, pending->bp};
    try {
        const auto prior = history::save(path.empty() ? history::database() : path, *pending);
        view.records = prior.lines();
        applyBestScores(view.scores, prior);

        view.unsaved = false;
        pending.reset();
    } catch (const std::exception &e) {
        std::fprintf(stderr, "Score save failed: %s\n", e.what());
        view.unsaved = true;
        view.records = {"History unavailable"};
    }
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

void applyVolume(audio::Song &song, int volume) {
    if (volume != 100) {
        for (auto &[_, pcm] : song.pcm) {
            for (float &v : pcm) {
                v *= volume / 100.f;
            }
        }
    }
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

Destination run(SDL_Window *selection, const fs::path &path, const fs::path &root,
                const bms::Source &source, const std::string &chartId,
                const settings::Options &options, uint64_t returnedAt, settings::Editor *editor,
                int confirmation, bool pad, std::string tableLabel, audio::Sounds *sounds, int slot,
                course::Run *run, std::span<const history::Match> lineup, history::Matches *writes,
                ScoreTarget target, const skins::Set *configured) {
    std::optional<replay::Data> saved, candidate;
    if (run && (slot >= 0 || confirmation == settings::Key5 || confirmation == settings::Key7)) {
        throw std::invalid_argument("Invalid course mode");
    }

    if (slot >= 0) {
        saved = replay::load(history::database().parent_path(), chartId, slot);
    }
    bool playback = false;
    const bool autoplay = confirmation == settings::Key5;
    auto freshSeed = std::random_device{}();
    bool match = !lineup.empty() && !run && !saved && !autoplay && writes;
    uint32_t seed = run || match ? 0 : saved ? saved->branch : freshSeed;
    std::seed_seq lanes{freshSeed, 0x4c414e45u};
    std::mt19937 rng(lanes);
    auto chart = source.decode(seed, true, run ? run->plan.fallback() : bms::Hold::LN);
    if (saved && chart.choices != saved->choices) {
        throw std::runtime_error("Invalid replay branch");
    }

    std::optional<Timeline> prepared(std::in_place, chart);
    std::optional<audio::Song> samples(std::in_place);
    RetrySeeds seeds{uint32_t(rng() % 16777216), std::nullopt, true};
    // Keep the previous complete frame and input focus through preparation.
    SDL_Point viewport{};
    if (!SDL_GetWindowSizeInPixels(selection, &viewport.x, &viewport.y)) {
        throw std::runtime_error(SDL_GetError());
    }

    auto xid = SDL_GetNumberProperty(SDL_GetWindowProperties(selection),
                                     SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
    if (!xid) {
        throw std::runtime_error("Play requires X11");
    }

    SDL_SyncWindow(selection);
    SongDetails selected(chart, false);
    selected.tableLabel = std::move(tableLabel);
    selected.loadStage(chart, path.parent_path());
    Snapshot next{Screen::Decide, options.view.mode, options};
    const bool solo = !run && !saved && !autoplay && !match;
    if (solo && target.rank != ScoreTarget::rival) {
        setSoloTarget(next, target, chart, chartId);
    }

    Flow flow;
    flow.sounds = sounds;
    next.hidden = !options.visible;
    std::optional<history::Record> pending;
    auto mapping = bms::layout(bms::Mode::Normal, 0);
    settings::InputFocus focus{SDL_GetWindowID(selection), SDL_GetKeyboardFocus() == selection};
    unsigned generation = 0;
    auto transition = SDL_GetTicksNS();
    for (;;) {
        // Each generation owns all mutable state. Renderer joins first, then
        // PipeWire stops before the engine or borrowed PCM can be released.
        if (next.screen == Screen::Game && seeds.reload) {
            // PlayerResource reloads chart branches independently of lane seeds.
            if (seeds.branch) {
                seed = *seeds.branch;
                chart = source.decode(seed, true);
            }

            auto placed = chart;
            mapping = arrange(placed, next.mode, seeds.placement, next.options.view.assist);
            prepared.emplace(placed, next.options.view.assist, autoplay);
            samples.reset();
            samples.emplace(audio::prepare(placed, path.parent_path()));
            for (auto &warning : samples->warnings) {
                std::fprintf(stderr, "Warning: %s\n", warning.c_str());
            }

            if (next.options.view.assist & 8) {
                for (int i = 8; i < 16; ++i) {
                    samples->keys[i].clear();
                }
            }

            if (autoplay) {
                scheduleAutoplay(*samples, *prepared);
            }
            applyVolume(*samples, options.volume);
            seeds.reload = false;
        }

        auto &timeline = *prepared;
        auto &song = *samples;
        bool assisted = timeline.assisted(next.mode, next.options.view.assist);
        Stage stage;
        stage.configured = configured;
        stage.decided = selected;
        audio::LatencyFile latency(!autoplay && !playback && next.screen != Screen::Result);
        Attempt attempt(timeline, song, mapping, next.options.view, playback ? &*saved : nullptr,
                        latency.get(), run ? std::optional(run->gauge) : std::nullopt);
        if (run) {
            next.course = true;
            next.courseGauge = run->plan.gauge;
            next.initial = run->gauge.initial;
            next.lockSpeed = !run->plan.rules[1].empty();
        }

        auto &s = attempt.view;
        if (next.screen == Screen::Result) {
            next.skin = {.maxCombo = next.skin.maxCombo,
                         .counts = next.skin.counts,
                         .early = next.skin.early,
                         .late = next.skin.late,
                         .fastCounts = next.skin.fastCounts,
                         .statistics = next.skin.statistics,
                         .slots = next.skin.slots};
        } else {
            next.skin = {.restarted = generation > 0, .autoplay = autoplay};
        }
        next.skin.playback = playback;
        if (assisted) {
            match = false;
        }
        s = next;
        if (next.screen != Screen::Result) {
            attempt.startMatch(match ? lineup : std::span<const history::Match>{});
        }
        stage.state = s;
        auto &engine = attempt.engine;
        std::optional<audio::Device> device;
        bool recorded = false;
        auto recordCourse = [&](bool complete) {
            if (!run || recorded || run->outcome != "running") {
                return;
            }

            if (next.screen != Screen::Game) {
                run->outcome = "withdrawn";
                return;
            }

            auto &result = attempt.result();
            auto rec = history::finish(chartId, seeds.placement, s.mode, mapping, s.loss, result,
                                       timeline.rules, 3, 0, false, 0);
            float life = run->gauge.initial;
            if (!result.trace.empty()) {
                life = result.trace.back().levels[3];
            }

            if (!result.ticks.empty() && result.ticks.back().judgments == result.trace.size()) {
                life = result.ticks.back().levels[3];
            }
            run->notes += timeline.judgments;
            auto &sum = run->aggregate;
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
            run->record(rec, life, complete);
            recorded = true;
        };
        auto exitMatch = [&] {
            if (!match) {
                return;
            }

            if (next.screen == Screen::Result) {
                writes->retry(history::database());
                return;
            }

            if (next.screen != Screen::Game || !s.skin.playing()) {
                return;
            }

            device.reset();
            auto r =
                history::finish(chartId, seeds.placement, s.mode, mapping, s.loss, attempt.result(),
                                timeline.rules, s.options.view.gauge, s.options.view.shift, false,
                                timeline.judgments, s.options.view.bottom);
            attempt.settleMatch(*writes, history::database(), r, false);
        };
        auto leave = [&] {
            exitMatch();
            recordCourse(s.screen == Screen::Result);
            if (run) {
                run->withdraw();
            }

            if (s.screen == Screen::Game && engine.active() &&
                std::ranges::count_if(attempt.result().trace, [](auto &hit) {
                    return hit.grade != scoring::Grade::Empty;
                }) < static_cast<std::ptrdiff_t>(timeline.judgments)) {
                device.reset();
                attempt.flow.cue(audio::Stop);
            }
        };
        auto start = transition;
        attempt.flow = flow;
        attempt.flow.begin(audio::capture(start));
        attempt.flow.configureSpeed(timeline, s.options.view);
        if (s.screen == Screen::Decide) {
            attempt.flow.edge(s, confirmation, true, pad, audio::capture(start));
        }
        attempt.flow.since = INT64_MAX;
        if (s.screen == Screen::Game) {
            std::fprintf(stderr, "Seed %u attempt %u mapping", seeds.placement, ++generation);
            for (auto v : mapping) {
                std::fprintf(stderr, " %d", v);
            }

            std::fprintf(stderr, "\n");
        }

        auto dir = path.parent_path();
        Uint64 retryRefresh{};
        auto updateRefresh = [&] {
            auto mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(selection));
            const int rate = displayRate(mode ? mode->refresh_rate : 0);
            stage.refreshMilliHz = rate;
            retryRefresh = rate ? 0 : SDL_GetTicksNS() + SDL_NS_PER_SECOND;
        };
        updateRefresh();
        SDL_GetWindowSizeInPixels(selection, &viewport.x, &viewport.y);
        stage.output = viewport;
        std::jthread renderer([&, mapping, viewport](std::stop_token token) {
            stage.draw(token, xid, root, dir, timeline, mapping, song.warnings.size(), {},
                       viewport);
        });
        int64_t frames = 0;
        auto last = SDL_GetTicks();
        bool visible = false;
        int64_t end = -1;
        for (;;) {
            if (stage.failed) {
                throw std::runtime_error("Cannot render play stage");
            }

            SDL_Event e;
            latency.poll();
            auto pump = SDL_GetTicksNS();
            if (retryRefresh && pump >= retryRefresh) {
                updateRefresh();
            }

            if (!visible && stage.ready) {
                visible = true;
                attempt.flow.prepared(s);
                attempt.flow.timing = stage.timing;
                attempt.flow.since = audio::capture(pump);
            }

            while (SDL_PollEvent(&e)) {
                bool handled = stage.displayEvent(selection, editor, e, focus.accepts(e, start));
                if (handled || e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
                    viewport = stage.output.load();
                    updateRefresh();
                    if (handled) {
                        continue;
                    }
                }

                if (e.type == SDL_EVENT_WINDOW_DISPLAY_CHANGED ||
                    e.type == SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED ||
                    e.type == SDL_EVENT_DISPLAY_DESKTOP_MODE_CHANGED) {
                    updateRefresh();
                }

                if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                    exitMatch();
                    recordCourse(s.screen == Screen::Result);
                    if (run) {
                        run->withdraw();
                    }

                    return Destination::Quit;
                }

                auto command = sessionEvent(attempt, editor, focus, e, start, returnedAt);
                if (candidate && e.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                    e.button.windowID == focus.window && focus.accepts(e, start) &&
                    (e.button.button == SDL_BUTTON_LEFT || e.button.button == SDL_BUTTON_RIGHT) &&
                    attempt.flow.fade < 0 &&
                    audio::capture(e.common.timestamp) - attempt.flow.since >
                        attempt.flow.timing.input) {
                    int w, h, pw, ph;
                    if (SDL_GetWindowSize(selection, &w, &h) && w > 0 && h > 0 &&
                        SDL_GetWindowSizeInPixels(selection, &pw, &ph) && pw == viewport.x &&
                        ph == viewport.y) {
                        if (auto p = presentation::pointer(e.button.x * pw / w, e.button.y * ph / h,
                                                           presentation::fit(pw, ph))) {
                            attempt.saveSlot = stage.replayButton(p->x, p->y);
                        }
                    }
                }

                if (attempt.saveSlot >= 0) {
                    int index = std::exchange(attempt.saveSlot, -1);
                    if (candidate && !(s.skin.saved & (1u << index))) {
                        try {
                            replay::save(history::database().parent_path(), chartId, index,
                                         *candidate);
                            s.replayError = false;
                            s.skin.saved |= 1u << index;
                            s.skin.slots |= 1u << index;
                        } catch (const std::exception &ex) {
                            s.replayError = true;
                            std::fprintf(stderr, "Replay save failed: %s\n", ex.what());
                        }
                    }
                }

                if (command == Command::Leave) {
                    leave();
                    return Destination::Selection;
                }
            }

            if (!visible) {
                SDL_Delay(2);
                continue;
            }

            auto now = audio::capture(SDL_GetTicksNS());
            s.skin.us = now - attempt.flow.since;
            if (end >= 0) {
                s.showAmounts = false;
                auto &timing = attempt.flow.timing;
                bool failed = attempt.result().stopped;
                auto elapsed = now - end - (failed ? 0 : timing.margin);
                auto fade = failed ? timing.close : timing.fade;
                auto retry = attempt.flow.failureRetry();
                if (!run && !autoplay && !playback && failed && retry != Command::None) {
                    if (editor && !saved && !run) {
                        editor->remember(s.options.view, s.options.visible);
                    }
                    exitMatch();
                    restart(s, seeds, retry, assisted, !match && !chart.choices.empty(), rng);
                    break;
                }

                if (elapsed > fade) {
                    if (autoplay) {
                        return Destination::Selection;
                    }

                    s.screen = Screen::Result;
                    break;
                }

                s.skin.failed = failed;
                if (elapsed >= 0) {
                    s.skin.fade = s.skin.us - elapsed;
                }
                s.fade = fade ? std::clamp(double(elapsed) / fade, 0., 1.) : 1.;
                {
                    std::lock_guard lock(stage.mutex);
                    stage.state = s;
                }
                SDL_Delay(2);
                continue;
            }

            auto command = attempt.flow.advance(s, now);
            if (attempt.flow.ready >= 0) {
                s.skin.ready = attempt.flow.ready - attempt.flow.since;
            }

            if (command == Command::Leave) {
                leave();
                return Destination::Selection;
            }

            if (run && (command == Command::Retry || command == Command::Reroll)) {
                leave();
                return Destination::Selection;
            }

            if (command == Command::Play || command == Command::Retry ||
                command == Command::Reroll) {
                if (command == Command::Play && saved) {
                    auto mode = attempt.flow.replayOptions(s.options.view, saved->view);
                    playback = mode == ReplayMode::Playback;
                    if (mode == ReplayMode::Fresh) {
                        seed = freshSeed;
                        chart = source.decode(seed, true);
                    } else {
                        seeds.placement = saved->placement;
                    }
                    s.mode = s.options.view.mode;
                }
                candidate.reset();
                exitMatch();
                restart(s, seeds, command, assisted, !match && !chart.choices.empty(), rng);
                pending.reset();
                break;
            }

            if (!device && command == Command::Audio) {
                if (!playback) {
                    attempt.recording.view = s.options.view;
                }

                if (editor && !saved && !run) {
                    editor->remember(s.options.view, s.options.visible);
                }
                device.emplace(engine);
                device->open(options.sink, options.bufferFrames);
                last = SDL_GetTicks();
            }

            if (device) {
                if (device->frames != frames) {
                    frames = device->frames;
                    last = SDL_GetTicks();
                }

                if (device->failed || SDL_GetTicks() - last > 5000) {
                    throw std::runtime_error("PipeWire playback unavailable");
                }

                if (engine.active()) {
                    attempt.tick(audio::capture(pump));
                    if (!s.skin.playing()) {
                        s.skin.play = s.skin.us;
                        s.songOrigin = audio::capture(pump) - attempt.flow.since -
                                       engine.songTime(audio::capture(pump));
                    }
                    s.advanceTimers(timeline, stage.laneActive);
                    if (attempt.flow.closing) {
                        std::fprintf(stderr,
                                     "Playback ended after %lld frames, %lld non-silent blocks\n",
                                     (long long)frames, (long long)device->audible.load());
                        // Settle before the closing animation can fail or receive quit.
                        recordCourse(true);
                        end = now;
                        device.reset();
                        if (attempt.result().stopped) {
                            attempt.flow.cue(audio::Stop);
                        }
                        continue;
                    }
                }
            }
            {
                std::lock_guard lock(stage.mutex);
                stage.state = s;
            }
            SDL_Delay(audio::pollDelayMs(device && engine.active(), autoplay, playback));
        }
        transition = SDL_GetTicksNS();
        if (!autoplay && end >= 0 && s.screen == Screen::Result) {
            s.fade = 0;
            device.reset();
            if (editor && !saved && !run) {
                editor->remember(s.options.view, s.options.visible);
            }

            if (playback && s.options.view.gauge == saved->view.gauge &&
                s.skin.counts != saved->counts) {
                throw std::runtime_error("Divergent replay counts");
            }

            if (run) {
                if (run->outcome == "running") {
                    return Destination::Selection;
                }

                s.unsaved = !run->save(history::database().parent_path() / "courses.sqlite3");
                s.skin = run->aggregate;
                s.skin.counts = run->counts;
                s.lamp = run->outcome == "failed" ? scoring::Lamp::Failed
                         : run->gauge.index == 0  ? scoring::Lamp::Normal
                         : run->gauge.index == 1  ? scoring::Lamp::Hard
                                                  : scoring::Lamp::ExHard;
                s.scores = run->total;
                s.bp = run->total.bp;
                s.courseNotes = run->notes;
                flow = attempt.flow;
                next = s;
                continue;
            }

            pending =
                history::finish(chartId, seeds.placement, s.mode, mapping, s.loss, attempt.result(),
                                timeline.rules, s.options.view.gauge, s.options.view.shift,
                                assisted, timeline.judgments, s.options.view.bottom);
            s.bp = pending->bp;
            if (!playback && !assisted && !attempt.overflow) {
                candidate = std::move(attempt.recording);
                candidate->utc = pending->utc;
                candidate->placement = seeds.placement;
                candidate->branch = seed;
                candidate->choices = chart.choices;
                candidate->counts = s.skin.counts;
            }

            try {
                s.skin.slots = replay::slots(history::database().parent_path(), chartId);
            } catch (const std::exception &ex) {
                std::fprintf(stderr, "Replay slots: %s\n", ex.what());
            }

            if (playback) {
                s.scores = {pending->ex, pending->bp};
                pending.reset();
            } else {
                auto record = match ? pending : std::nullopt;
                persist(s, pending);
                if (match) {
                    attempt.settleMatch(*writes, history::database(), *record, true);
                }
            }
        }
        flow = attempt.flow;
        next = s;
    }
}
} // namespace play
