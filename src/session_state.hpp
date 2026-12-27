#pragma once
#include "session.hpp"
#include "course.hpp"
#include "device.hpp"
#include "latency.hpp"
#include "score_saves.hpp"
#include "stage.hpp"
#include <array>
#include <variant>

namespace play {
struct Session {
    SessionRequest request;
    std::optional<replay::Data> saved, candidate;
    bool playback = false, autoplay{}, match{};
    uint32_t freshSeed{}, seed{};
    std::mt19937 rng;
    bms::Chart chart;
    std::optional<Timeline> prepared;
    std::optional<audio::Song> samples;
    RetrySeeds seeds{};
    SDL_Point viewport{};
    Sint64 xid{};
    std::optional<SongDetails> selected;
    Snapshot next;
    Flow flow;
    bms::Mapping mapping = bms::layout(bms::Mode::Normal, 0);
    settings::InputFocus focus{};
    unsigned generation{};
    Uint64 transition{};

    explicit Session(SessionRequest);
    Session(const Session &) = delete;
    void prepareDisplay();
    void logScreen() const;
    void reload();
    std::optional<Destination> advance();
};

enum class Transition { Restart, Settle };
using LoopResult = std::variant<Transition, Destination>;

// Borrow the main-thread snapshot until the loop returns, including exception unwinding.
class LossLog {
    const Snapshot &view;
    const bool game;
    bool observed{};

public:
    explicit LossLog(const Snapshot &s) : view(s), game(s.screen == Screen::Game) {
    }

    LossLog(const LossLog &) = delete;
    ~LossLog();

    void beforeTransition() {
        observed |= view.loss;
    }
};

// Destruction follows renderer and device joins and precedes destruction of both sources.
struct HealthLog {
    const Attempt &attempt;
    const Stage &stage;
    Uint64 next{};
    std::array<uint64_t, 8> previous{};
    void sample();
    ~HealthLog();
};

struct Generation {
    Session &session;
    const SessionRequest &request;
    const Timeline &timeline;
    const bool assisted;
    Stage stage;
    audio::LatencyFile latency;
    Attempt attempt;
    Snapshot &s;
    HealthLog health{attempt, stage};
    std::optional<audio::Device> device;
    bool recorded = false;
    const Uint64 start;
    Uint64 retryRefresh{}, last{};
    unsigned streamRate{};
    int64_t frames{}, end = -1;
    bool visible = false;
    // Last member joins first, before device shutdown and engine/trace destruction.
    // Explicit device resets may stop output earlier while rendering continues.
    std::jthread renderer;

    explicit Generation(Session &);
    Generation(const Generation &) = delete;
    void begin();
    void updateRefresh();
    void startRenderer();
    LoopResult loop(ScoreStage &);
    std::optional<Destination> events();
    void replayClick(const SDL_Event &);
    void saveReplay();
    std::optional<LoopResult> closing(int64_t now);
    std::optional<LoopResult> advanceFlow(int64_t now);
    bool advanceAudio(Uint64 pump, int64_t now);
    std::optional<uint64_t> tickAnchor;
    void tick(Uint64 pump);
    void publish();
    void remember();
    void recordCourse(bool complete);
    void exitMatch();
    void withdraw();
    void leave();
    void settleSong();
    std::optional<Destination> settle();
    std::optional<Destination> handoff(Transition, Uint64 cutoff);
};
} // namespace play
