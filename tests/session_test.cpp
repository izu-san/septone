#include "window_launch.hpp"
#include "session_state.hpp"
#include <cstdlib>
#include <type_traits>
#include <gtest/gtest.h>

namespace play {
TEST(Session, CourseRejectsReplayAndAutoplayBeforeDisplay) {
    ScoreSaves scores;
    bms::Source source{"#BPM 120\n#00119:01", false};
    course::Run course({.gauge = 6}, "test");
    auto start = [&](int action, int slot) {
        return run({.scores = scores,
                    .selection = nullptr,
                    .path = "song.bms",
                    .root = ".",
                    .source = source,
                    .chartId = "unused",
                    .options = {},
                    .returnedAt = 0,
                    .confirmation = action,
                    .slot = slot,
                    .run = &course});
    };
    EXPECT_THROW(start(-1, 0), std::invalid_argument);
    EXPECT_THROW(start(settings::Key5, -1), std::invalid_argument);
    EXPECT_THROW(start(settings::Key7, -1), std::invalid_argument);
    EXPECT_EQ(course.outcome, "running");
}

TEST(Session, RetryClearsResultAndRerollConsumesBothSeeds) {
    std::mt19937 rng(42), expected(42);
    RetrySeeds seeds{123, 456, true};
    Snapshot state{Screen::Result, bms::Mode::Random};
    state.options.visible = false;
    state.skin.saved = 7;
    state.unsaved = true;
    restart(state, seeds, Command::Retry, false, true, rng);
    EXPECT_EQ(state.screen, Screen::Game);
    EXPECT_EQ(state.mode, bms::Mode::Random);
    EXPECT_TRUE(state.hidden);
    EXPECT_EQ(state.skin.saved, 0u);
    EXPECT_FALSE(state.unsaved);
    EXPECT_FALSE(seeds.reload);
    EXPECT_FALSE(seeds.branch);
    EXPECT_EQ(seeds.placement, 123u);

    restart(state, seeds, Command::Reroll, false, true, rng);
    EXPECT_TRUE(seeds.reload);
    EXPECT_EQ(seeds.placement, expected() % 16777216);
    EXPECT_EQ(seeds.branch, expected());
}

namespace {
static_assert(!std::is_move_constructible_v<Session>);
static_assert(!std::is_move_constructible_v<Generation>);

struct Lifecycle : testing::Test {
    char temp[64] = "/tmp/session-XXXXXX";
    std::optional<std::string> original;
    std::filesystem::path path = "song.bms", root = ".";
    std::string id = std::string(64, 'a');
    bms::Source source{"#BPM 120\n#00019:01\n", false};
    settings::Options options;

    void SetUp() override {
        if (auto home = std::getenv("XDG_DATA_HOME")) {
            original = home;
        }
        ASSERT_TRUE(mkdtemp(temp));
        ASSERT_EQ(setenv("XDG_DATA_HOME", temp, 1), 0);
    }

    void TearDown() override {
        if (original) {
            setenv("XDG_DATA_HOME", original->c_str(), 1);
        } else {
            unsetenv("XDG_DATA_HOME");
        }
        std::filesystem::remove_all(temp);
    }

    SessionRequest request(ScoreSaves &scores) {
        return {.scores = scores,
                .selection = nullptr,
                .path = path,
                .root = root,
                .source = source,
                .chartId = id,
                .options = options,
                .returnedAt = 0};
    }

    void finish(Generation &game) {
        std::array<float, 2> output{};
        game.s.skin.play = 0;
        game.attempt.engine.mix(output, 0);
        game.attempt.input(6, true, 0);
        game.attempt.tick(game.timeline.finishUs + 30000);
    }
};

TEST_F(Lifecycle, SongButtonsEnterDecideWithoutHoldingALane) {
    ScoreSaves scores;
    for (int event : {16, -15, -16, 15}) {
        const auto button = Confirmation::songButton(event);
        ASSERT_TRUE(button);
        const bool autoplay = std::abs(event) == 16;
        EXPECT_EQ(button->manualPlay(), !autoplay);
        EXPECT_EQ(button->action, autoplay ? settings::Key5 : settings::Key1);
        EXPECT_FALSE(button->joystick);
        auto input = request(scores);
        input.confirmation = button->action;
        input.pointer = button->pointer;
        input.slot = button->slot;
        Session session(input);
        Generation decide(session);
        decide.begin();
        auto &flow = decide.attempt.flow;
        flow.since = 0;
        flow.timing = {1000, 10000, 1000};
        EXPECT_EQ(decide.s.screen, Screen::Decide);
        EXPECT_EQ(decide.s.skin.autoplay, autoplay);
        EXPECT_FALSE(decide.advanceFlow(2000));
        EXPECT_EQ(flow.fade, -1);
        if (event < 0) {
            flow.edge(decide.s, settings::Start, true, false, 3000);
            flow.edge(decide.s, settings::Select, true, false, 3000);
            EXPECT_FALSE(decide.advanceFlow(3000));
            EXPECT_EQ(decide.advanceFlow(5000), LoopResult(Destination::Selection));
            continue;
        }
        EXPECT_FALSE(decide.advanceFlow(11000));
        EXPECT_EQ(decide.advanceFlow(13000), LoopResult(Transition::Restart));
        EXPECT_FALSE(decide.handoff(Transition::Restart, 13000000));
        session.reload();
        Generation game(session);
        EXPECT_EQ(game.s.screen, Screen::Game);
        EXPECT_EQ(game.s.skin.autoplay, autoplay);
        if (autoplay) {
            game.end = 1;
            EXPECT_EQ(game.closing(60000000), LoopResult(Destination::Selection));
            EXPECT_FALSE(session.candidate);
        } else {
            restart(game.s, session.seeds, Command::Retry, false, false, session.rng);
            EXPECT_FALSE(game.handoff(Transition::Restart, 14000000));
            Generation retry(session);
            EXPECT_FALSE(retry.s.skin.autoplay);
            EXPECT_FALSE(retry.attempt.flow.pressed(settings::Key1));
        }
    }
}

TEST_F(Lifecycle, ExplicitSlotCannotFallBackToManual) {
    ScoreSaves scores;
    EXPECT_FALSE(Confirmation::songButton(315));
    EXPECT_FALSE(Confirmation::songButton(-315));
    for (int slot = 0; slot < 4; ++slot) {
        const int event = slot == 0 ? 19 : 315 + slot;
        for (int idValue : {event, -event}) {
            const auto button = Confirmation::songButton(idValue);
            ASSERT_TRUE(button);
            EXPECT_EQ(button->slot, slot);
            EXPECT_FALSE(button->manualPlay());
            auto input = request(scores);
            input.slot = button->slot;
            EXPECT_THROW(Session{input}, std::exception);
        }
    }
}

TEST_F(Lifecycle, AdjustmentReleaseDuringClose) {
    ScoreSaves scores;
    Session session(request(scores));
    session.next.screen = Screen::Game;
    session.reload();
    Generation game(session);
    auto &flow = game.attempt.flow;
    flow.edge(game.s, settings::Start, true, false, 0);
    flow.advance(game.s, 1);
    ASSERT_TRUE(game.s.adjusting);
    finish(game);
    game.end = 100;
    flow.timing.fade = 100000;
    ASSERT_FALSE(game.closing(101));
    EXPECT_TRUE(game.s.adjusting);
    flow.edge(game.s, settings::Start, false, false, 102);
    ASSERT_FALSE(game.closing(103));
    EXPECT_FALSE(game.s.adjusting);
}

TEST_F(Lifecycle, ScoreCapacityPrecedesReload) {
    ScoreSaves scores(temp);
    Session session(request(scores));
    session.next.screen = Screen::Game;
    for (int i = 0; i < 8; ++i) {
        auto record = history::finish(id, i, bms::Mode::Normal, session.mapping, false, {},
                                      session.prepared->rules);
        scores.submit(session.next, record, 0);
    }
    ASSERT_FALSE(scores.available());
    session.next.mode = bms::Mode(-1);
    EXPECT_EQ(session.advance(), Destination::HistoryFull);
    EXPECT_TRUE(session.seeds.reload);
}

TEST_F(Lifecycle, ReplayCandidateSurvivesUntilResult) {
    ScoreSaves scores;
    Session session(request(scores));
    session.next.screen = Screen::Game;
    session.reload();
    {
        Generation game(session);
        finish(game);
        game.end = 1;
        EXPECT_EQ(game.closing(60000000), LoopResult(Transition::Settle));
        game.attempt.flow.lastStart = 789;
        EXPECT_FALSE(game.handoff(Transition::Settle, 123456));
        ASSERT_TRUE(session.candidate);
        EXPECT_EQ(session.flow.lastStart, 789);
    }

    Generation result(session);
    EXPECT_EQ(result.start, 123456u);
    EXPECT_EQ(result.s.screen, Screen::Result);
    result.attempt.saveSlot = 1;
    result.saveReplay();
    ASSERT_FALSE(result.s.replayError);
    EXPECT_EQ(result.s.skin.saved, 2u);
    auto data = replay::load(history::database().parent_path(), id, 1);
    EXPECT_EQ(data.placement, session.seeds.placement);
    EXPECT_EQ(data.branch, session.seed);
    EXPECT_EQ(data.counts, result.s.skin.counts);
    EXPECT_EQ(history::read(history::database(), id).plays, 1);

    auto input = request(scores);
    input.slot = 1;
    Session replay(input);
    replay.playback = true;
    replay.next.screen = Screen::Game;
    replay.reload();
    Generation playback(replay);
    playback.s.skin.counts = data.counts;
    EXPECT_FALSE(playback.settle());
    EXPECT_FALSE(replay.candidate);
    ++playback.s.skin.counts[0];
    EXPECT_THROW(playback.settle(), failure::Error);
    EXPECT_EQ(history::read(history::database(), id).plays, 1);
}

TEST_F(Lifecycle, CourseRecordsOnceBeforeIntermediateReturn) {
    ScoreSaves scores;
    course::Run run({.songs = {{path, id}, {path, id}}, .gauge = 6}, "test");
    auto input = request(scores);
    input.run = &run;
    Session session(input);
    session.next.options.view = run.plan.apply(options.view);
    session.next.screen = Screen::Game;
    session.reload();
    Generation game(session);
    finish(game);
    game.recordCourse(true);
    game.recordCourse(true);
    EXPECT_EQ(run.outcome, "running");
    EXPECT_EQ(run.stages.size(), 1u);
    EXPECT_EQ(run.notes, 1);
    EXPECT_EQ(run.total.ex, 2);
    EXPECT_EQ(game.settle(), Destination::Selection);
    game.withdraw();
    EXPECT_EQ(run.outcome, "withdrawn");
    EXPECT_EQ(run.stages.size(), 1u);
}

TEST_F(Lifecycle, ExitMatchUsesInitialScreenAndRetainsEarlyRecord) {
    ScoreSaves scores;
    history::Matches writes;
    const std::array lineup{history::Match{"Rival", 1}};
    auto input = request(scores);
    input.lineup = lineup;
    input.writes = &writes;
    Session session(input);
    session.next.screen = Screen::Game;
    session.reload();
    Generation game(session);
    finish(game);
    ASSERT_EQ(game.s.screen, Screen::Result);
    game.exitMatch();
    EXPECT_EQ(history::lastMatch(history::database(), id), "Rival 1 EX   Early exit +1");
}

TEST_F(Lifecycle, AutoplayLeavesWithoutSettling) {
    ScoreSaves scores;
    auto input = request(scores);
    input.confirmation = settings::Key5;
    Session session(input);
    session.next.screen = Screen::Game;
    session.reload();
    Generation game(session);
    game.end = 1;
    EXPECT_EQ(game.closing(60000000), LoopResult(Destination::Selection));
    EXPECT_FALSE(session.candidate);
}

TEST_F(Lifecycle, AssistedRetryDisablesMatchForLaterGenerations) {
    ScoreSaves scores;
    history::Matches writes;
    const std::array lineup{history::Match{"Rival", 1}};
    auto input = request(scores);
    input.lineup = lineup;
    input.writes = &writes;
    Session session(input);
    ASSERT_TRUE(session.match);
    session.next.screen = Screen::Game;
    session.next.options.view.assist = play::Assist::WidenJudgment;
    session.reload();
    {
        Generation game(session);
        EXPECT_FALSE(game.s.rival);
        game.begin();
    }

    session.next.options.view.assist = play::Assist::None;
    session.seeds.reload = true;
    session.reload();
    Generation retry(session);
    EXPECT_TRUE(retry.s.skin.restarted);
    EXPECT_FALSE(retry.s.rival);
    EXPECT_FALSE(session.match);
}

TEST_F(Lifecycle, RendererJoinsOnReturnAndException) {
    ScoreSaves scores;
    Session session(request(scores));
    for (bool fail : {false, true}) {
        bool joined = false;
        auto exercise = [&] {
            Generation game(session);
            // C++23 orders nonzero members by declaration. Teardown reverses that order.
            ASSERT_LT(static_cast<const void *>(&game.stage),
                      static_cast<const void *>(&game.renderer));
            ASSERT_LT(static_cast<const void *>(&game.attempt),
                      static_cast<const void *>(&game.device));
            ASSERT_LT(static_cast<const void *>(&game.device),
                      static_cast<const void *>(&game.renderer));
            game.stage.buttons.push_back({{}, 42});
            game.device.emplace(game.attempt.engine);
            game.attempt.recording.choices.push_back(42);
            game.renderer = std::jthread([&](std::stop_token stop) {
                while (!stop.stop_requested()) {
                    std::this_thread::yield();
                }
                joined = game.stage.buttons.front().action == 42 && game.device.has_value() &&
                         game.attempt.recording.choices.front() == 42;
            });
            if (fail) {
                throw std::runtime_error("simulated output failure");
            }
        };
        if (fail) {
            EXPECT_THROW(exercise(), std::runtime_error);
        } else {
            exercise();
        }
        EXPECT_TRUE(joined);
    }
}

TEST_F(Lifecycle, FinalCourseSettlement) {
    ScoreSaves scores;
    const std::array lamps{scoring::Lamp::Normal, scoring::Lamp::Hard, scoring::Lamp::ExHard};
    for (int index = 0; index < 3; ++index) {
        for (bool failed : {false, true}) {
            course::Run run({.songs = {{path, id}}, .gauge = 6 + index}, "test");
            auto input = request(scores);
            input.run = &run;
            Session session(input);
            session.next.options.view = run.plan.apply(options.view);
            session.next.screen = Screen::Game;
            session.reload();
            Generation game(session);
            finish(game);
            game.recordCourse(true);
            if (failed) {
                run.outcome = "failed";
            }
            run.aggregate.maxCombo = 25;
            run.total.bp = 4;
            EXPECT_FALSE(game.settle());
            EXPECT_FALSE(game.s.unsaved);
            EXPECT_TRUE(run.saved);
            EXPECT_EQ(game.s.skin.maxCombo, 25);
            EXPECT_EQ(game.s.skin.counts, run.counts);
            EXPECT_EQ(game.s.lamp, failed ? scoring::Lamp::Failed : lamps[index]);
            EXPECT_EQ(game.s.scores.ex, run.total.ex);
            EXPECT_EQ(game.s.bp, 4);
            EXPECT_EQ(game.s.courseNotes, 1);
        }
    }
}

TEST_F(Lifecycle, LoopHandlesLeaveAndQuitBeforeRendererReady) {
    ASSERT_TRUE(SDL_Init(SDL_INIT_EVENTS));
    ScoreSaves scores;
    Session session(request(scores));
    session.next.screen = Screen::Game;
    session.focus = {1, true};
    session.reload();
    for (bool quit : {false, true}) {
        Generation game(session);
        ScoreStage stage(scores, Screen::Game, false, false, false);
        SDL_Event event{};
        event.type = SDL_EVENT_QUIT;
        if (!quit) {
            event.type = SDL_EVENT_KEY_DOWN;
            event.key.windowID = 1;
            event.key.down = true;
            event.key.scancode = game.s.options.keys[settings::Leave];
        }
        ASSERT_TRUE(SDL_PushEvent(&event));
        EXPECT_EQ(game.loop(stage), LoopResult(quit ? Destination::Quit : Destination::Selection));
    }
    SDL_QuitSubSystem(SDL_INIT_EVENTS);
}

TEST_F(Lifecycle, LocalReload) {
    auto file = std::getenv("SEPTONE_PLAY_CHART");
    if (!file) {
        GTEST_SKIP();
    }
    path = file;
    source = bms::source(path);
    ScoreSaves scores;
    Session session(request(scores));
    session.next.screen = Screen::Game;
    for (auto command : {Command::Play, Command::Retry, Command::Reroll}) {
        restart(session.next, session.seeds, command, false, true, session.rng);
        session.reload();
        Generation game(session);
        game.begin();
        EXPECT_GT(game.timeline.judgments, 0u);
        EXPECT_FALSE(session.seeds.reload);
        EXPECT_EQ(game.s.skin.restarted, command != Command::Play);
    }
    EXPECT_EQ(session.generation, 3u);
}
} // namespace
} // namespace play

TEST(Session, LossLoggedOnlyOnLeavingAffectedGame) {
    using namespace play;
    testing::internal::CaptureStderr();
    for (auto screen : {Screen::Game, Screen::Result}) {
        Snapshot view{screen};
        LossLog log(view);
        view.loss = screen == Screen::Result;
    }
    EXPECT_TRUE(testing::internal::GetCapturedStderr().empty());
    for (bool retry : {false, true}) {
        testing::internal::CaptureStderr();
        {
            Snapshot view{Screen::Game};
            LossLog log(view);
            view.loss = true;
            if (retry) {
                log.beforeTransition();
                log.beforeTransition();
                view = Snapshot{Screen::Game};
            }
        }
        EXPECT_EQ(testing::internal::GetCapturedStderr(),
                  "Play: late input or audio loss detected.\n");
    }
}
