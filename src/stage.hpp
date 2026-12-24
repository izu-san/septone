#pragma once
#include "audio.hpp"
#include "history.hpp"
#include "play.hpp"
#include "replay.hpp"
#include "selection.hpp"
#include "settings.hpp"
#include "sounds.hpp"
#include <SDL3/SDL_events.h>
#include <atomic>
#include <functional>
#include <mutex>
#include <thread>

namespace play {
void scheduleAutoplay(audio::Song &, const Timeline &);
// Scale fresh PCM once on the main thread before any attempts borrow it.
void applyVolume(audio::Song &, int volume);
enum class Screen { Decide, Game, Result };

struct Snapshot {
    Screen screen = Screen::Decide;
    int mode = 0;
    settings::Options options;
    int64_t now = -1;
    // Freeze the clock relationship even when audio stops during close.
    int64_t songOrigin{};

    int64_t sceneTime(int64_t songUs) const {
        return std::max<int64_t>(0, songOrigin + songUs);
    }

    unsigned held = 0;
    std::array<std::optional<size_t>, 8> heldNotes{};
    std::array<std::optional<size_t>, 8> passing{};
    std::array<bool, 8> gaining{};

    bool activeHold(int lane, size_t index) const {
        return heldNotes.at(lane) == index;
    }

    bool hidden = false, loss = false;
    std::optional<scoring::Outcome> last;
    std::optional<scoring::Tick> gaugeTick;
    std::optional<int64_t> miss;
    history::Lines records{};
    std::optional<history::Match> rival;
    ScoreTarget target;
    bool matchPending{};
    ResultScores scores;
    int64_t bp = 0;
    bool replayError = false;
    bool course = false, lockSpeed = false;
    float initial = 100;
    int courseNotes = 0, courseGauge = 0;
    bool unsaved = false, ready = false, adjusting = false;
    bool showAmounts = false;
    double fade = 0;
    int graph = 2;
    // State shown before the current pump commits result inputs.
    std::optional<int> displayedGraph;
    SkinFrame skin;
    // A manual fixed-speed change lasts only for this attempt.
    float manualSpeed{};
    // Extend the display counters in trace order without rescanning the attempt.
    void observe(const scoring::Outcome &, const Timeline &);
    int64_t previousPlayTick = -1, rhythmOrigin{};
    int nextMeasure{};
    void advanceTimers(const Timeline &, bool laneActive = true);
    using Graph = std::vector<std::array<float, 6>>;
    std::shared_ptr<const Graph> levels;
    std::shared_ptr<const std::vector<scoring::Outcome>> judgments;
    scoring::Lamp lamp = scoring::Lamp::Failed;
};

// Main thread only. Keep the frozen record until a successful save.
void persist(Snapshot &, std::optional<history::Record> &,
             const std::filesystem::path &path = {});
enum class ReplayMode { Playback, Pattern, Fresh };
enum class Command { None, Leave, Play, Retry, Reroll, Audio };
void restart(Snapshot &, RetrySeeds &, Command, bool assisted, bool branches,
             std::mt19937 &);

// Event and frame times are monotonic microseconds. One instance per play
// session.
struct Flow {
    audio::Sounds *sounds = nullptr;
    void prepared(const Snapshot &);
    void cue(audio::Sound) const;
    SkinTiming timing;
    bool cancelled = false, closing = false;
    int64_t closeRequested = -1;
    unsigned earlyResult = 0;
    std::optional<int> graphBeforeInput;
    unsigned held[2]{};
    double referenceBpm = 120;
    float entrySpeed{};
    void configureSpeed(const Timeline &, const settings::LaneView &);
    int64_t since = 0, fade = -1, ready = -1, both = -1, lastStart = -1,
            released = 0;
    bool startPad = false, showAmounts = false;
    int repeatDirection = 0;
    int64_t repeatStart = 0, repeatStep = 0;
    settings::Turntable motion;

    bool pressed(int action) const {
        return (held[0] | held[1]) & (1u << action);
    }

    void release(bool pad);
    void begin(int64_t now);
    void adjust(Snapshot &, int direction);
    void edge(Snapshot &, int action, bool down, bool pad, int64_t now,
              bool carried = false);
    ReplayMode replayOptions(settings::LaneView &,
                             const settings::LaneView &) const;
    Command failureRetry() const;
    Command advance(Snapshot &, int64_t now);
};

// Main thread owns each attempt. Song and timeline outlive it.
class Attempt {
    const Timeline &timeline;
    bool settled{};
    std::span<const history::Match> remaining;
    void advanceRival(int ex);
    scoring::Live judge;
    const replay::Data *playback; // Borrowed through the Game attempt.
    size_t cursor{};
    void apply(replay::Event);
    std::array<int, 8> source{};
    int64_t watermark = -1000000000000LL;
    unsigned keyboardHeld = 0, buttonHeld = 0;
    unsigned enterHeld = 0;
    settings::Turntable motion;
    int lastAttack = 0;
    // A failed early HCN can have a live head voice before its body begins.
    std::array<std::optional<size_t>, 8> earlyAudio{};
    void edge(int lane, bool down, int64_t us, bool silent, int direction,
              bool otherHeld = false);
    void scratch(int attack, int64_t us, bool silent = false);
    size_t seen = 0, nextMine = 0, nextAction = 0;
    unsigned speeds = 0;
    bms::Mapping destination;
    void automate(int64_t);
    unsigned pressure = 0;
    void advanceJudge(int64_t);
    void emptyKey(int lane, int64_t time);

public:
    replay::Data recording;
    bool overflow{};
    int saveSlot = -1;
    Flow flow;
    Snapshot view{Screen::Game};
    audio::Engine engine;
    Attempt(const Timeline &, const audio::Song &, bms::Mapping,
            settings::LaneView = {}, const replay::Data * = nullptr,
            audio::LatencyTrace *trace = nullptr,
            std::optional<scoring::CourseGauge> gauge = {});
    // The caller owns the frozen lineup through all attempts.
    void startMatch(std::span<const history::Match>);
    void settleMatch(history::Matches &, const std::filesystem::path &,
                     const history::Record &, bool reachedResult);
    void key(SDL_Scancode, bool, int64_t captureUs, bool repeat = false);
    void button(int action, bool down, int64_t captureUs);
    void expireMotion(int64_t captureUs);
    void axis(int value, int64_t captureUs);
    void disconnect(int64_t captureUs);
    void blur(int64_t captureUs);
    void input(int lane, bool down, int64_t captureUs, bool focus = false);

    const auto &result() const { return judge.result(); }

    void tick(int64_t nowUs);
};

Command joystick(Attempt &, settings::Editor &, const SDL_Event &, bool focused,
                 int64_t captureUs, bool carried = false);
Command dispatch(Attempt &, const SDL_Event &, SDL_WindowID, int64_t captureUs,
                 bool carried = false);
Command sessionEvent(Attempt &, settings::Editor *, settings::InputFocus &,
                     const SDL_Event &, Uint64 start, Uint64 returnedAt);
// Synchronous offscreen capture. Both arguments expire on return.
using Sink = std::function<void(std::span<const uint32_t>, const Selection &)>;

struct Stage {
    // Borrowed immutable settings outlive the joined render worker.
    const skins::Set *configured{};
    // Main thread replaces one complete snapshot. Rendering never holds
    // this lock during drawing, decoding or server communication.
    std::mutex mutex;
    Snapshot state;
    std::optional<SongDetails> decided;
    SkinTiming timing;
    std::atomic<bool> ready{}, failed{};
    // Main thread publishes display changes without touching the render context.
    bool displayEvent(SDL_Window *, settings::Editor *, const SDL_Event &,
                      bool accepted);
    std::atomic<SDL_Point> output{};
    std::atomic<int> refreshMilliHz{};
    // The lane supplies BPM only after its first draw.
    std::atomic<bool> laneActive{};

    // Published with mutex after each Result presentation. The Stage
    // and its targets are discarded together on every scene change.
    struct Button {
        SDL_FRect rect;
        int action;
    };

    std::vector<Button> buttons;
    int replayButton(float x, float y);
    void draw(std::stop_token, uint32_t, const std::filesystem::path &,
              const std::filesystem::path &, const Timeline &, bms::Mapping,
              size_t, Sink = {}, SDL_Point size = {960, 540},
              int milliHz = 144000, bool gpuCapture = false);
};
} // namespace play
