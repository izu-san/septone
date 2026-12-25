#include "audio.hpp"
#include "output_policy.hpp"
#include <gtest/gtest.h>

TEST(Latency, FirstMixedFrameAndRetry) {
    audio::Song song;
    float pulse[]{1, 0};
    song.keys[0][125].push_back(pulse);
    auto trace = std::make_unique<audio::LatencyTrace>();
    audio::Engine engine(song, false, trace.get());
    float block[8]{};
    engine.mix(block, 1000);
    engine.edge(0, false, 1125, 0);
    engine.mix(block, 1083);
    EXPECT_EQ(block[4], .95f);
    ASSERT_EQ(trace->count, 1u);
    EXPECT_EQ(trace->events[0].captureUs, 1125);
    EXPECT_EQ(trace->events[0].selectedSongUs, 125);
    EXPECT_EQ(trace->mixed[0].offset, 2u);
    EXPECT_EQ(trace->mixed[0].presentationUs, 1083);
    engine.edge(0, false, 2000, 0);
    engine.retry();
    engine.mix(block, 3000);
    engine.edge(0, false, 3000, 0);
    engine.mix(block, 3083);
    EXPECT_EQ(trace->mixed[1].consumedUs, 0);
    EXPECT_EQ(trace->events[2].generation, 2u);
    EXPECT_GT(trace->mixed[2].consumedUs, 0);
}

TEST(Latency, QueueLossAndTraceSaturationAreIndependent) {
    audio::Song song;
    float pulse[]{1, 0};
    song.keys[0][0].push_back(pulse);
    auto trace = std::make_unique<audio::LatencyTrace>();
    audio::Engine engine(song, false, trace.get());
    float block[2]{};
    engine.mix(block, 0);
    for (unsigned i = 0; i < 257; ++i) {
        engine.edge(0, false, 0, 0);
    }
    EXPECT_TRUE(engine.lost);
    EXPECT_FALSE(trace->events[256].accepted);
    EXPECT_EQ(trace->rejected, 1u);
    EXPECT_EQ(trace->dropped, 0u);
    engine.mix(block, 21);
    EXPECT_TRUE(trace->mixed[255].complete);
    EXPECT_FALSE(trace->mixed[256].complete);
    engine.retry();
    engine.mix(block, 42);
    for (unsigned i = trace->count; i < trace->capacity; ++i) {
        engine.edge(1, false, 42, 0);
    }
    engine.edge(0, false, 42, 0);
    engine.mix(block, 63);
    EXPECT_EQ(block[0], .95f);
    EXPECT_FALSE(engine.lost);
    EXPECT_EQ(trace->dropped, 1u);
    EXPECT_EQ(trace->count, trace->capacity);
    EXPECT_EQ(trace->events[0].generation, 1u);
}

TEST(Latency, ThousandChordsAndScratchAttacksPreserveAudio) {
    audio::Song song;
    float pulse[]{0.125f, 0};
    for (int lane = 0; lane < 8; ++lane) {
        song.keys[lane][0].push_back(pulse);
    }
    auto trace = std::make_unique<audio::LatencyTrace>();
    audio::Engine measured(song, false, trace.get()), baseline(song);
    std::array<float, 512> a{}, b{};
    measured.mix(a, 0);
    baseline.mix(b, 0);
    unsigned index = 0;
    for (int run = 0; run < 1000; ++run) {
        for (int lane = 0; lane < 8; ++lane) {
            int64_t time = (run + 1) * 5333LL;
            measured.edge(lane, false, time, 0);
            baseline.edge(lane, false, time, 0);
        }
        measured.graphDelay(3000);
        measured.mix(a, (run + 1) * 5333LL);
        baseline.mix(b, (run + 1) * 5333LL);
        ASSERT_EQ(a, b);
        for (int lane = 0; lane < 8; ++lane, ++index) {
            ASSERT_EQ(trace->events[index].lane, lane);
            ASSERT_TRUE(trace->events[index].accepted);
            ASSERT_TRUE(trace->mixed[index].complete);
            ASSERT_EQ(trace->mixed[index].graphDelayUs, 3000);
            ASSERT_EQ(trace->mixed[index].block, trace->mixed[index - lane].block);
        }
    }
    EXPECT_EQ(trace->count, 8000u);
    EXPECT_EQ(trace->dropped, 0u);
}

TEST(Latency, OnlyMatchingAttackIsTagged) {
    audio::Song song;
    float pulse[]{1, 0};
    for (int key : {0, 1, 8}) {
        song.keys[key][key].push_back(pulse);
    }
    auto trace = std::make_unique<audio::LatencyTrace>();
    audio::Engine engine(song, false, trace.get());
    float block[2]{};
    engine.mix(block, 0);
    engine.beginAttack(0, 0);
    engine.auditionKey(1, false, 1, 0);
    engine.auditionKey(0, true, 8, 0);
    engine.auditionKey(0, false, 0, 0);
    engine.endAttack();
    engine.mix(block, 21);
    EXPECT_EQ(trace->events[0].selectedSongUs, 0);
    EXPECT_TRUE(trace->mixed[0].complete);
}

TEST(Latency, EmptyLayerDoesNotHideAudibleStart) {
    audio::Song song;
    float pulse[]{1, 0};
    song.keys[0][0] = {audio::Clip{}, pulse};
    auto trace = std::make_unique<audio::LatencyTrace>();
    audio::Engine engine(song, false, trace.get());
    float block[2]{};
    engine.mix(block, 0);
    engine.edge(0, false, 0, 0);
    engine.mix(block, 21);
    EXPECT_TRUE(trace->mixed[0].complete);
}

TEST(Latency, VoiceExhaustionSurvivesRetry) {
    audio::Song song;
    float pcm[16]{};
    song.bgm.assign(513, {0, pcm});
    auto trace = std::make_unique<audio::LatencyTrace>();
    audio::Engine engine(song, false, trace.get());
    float block[2]{};
    for (int i = 0; i < 3; ++i) {
        engine.mix(block, i * 21);
    }
    engine.retry();
    engine.mix(block, 63);
    EXPECT_EQ(trace->voiceLoss, 1u);
}

TEST(Latency, WarmupBoundaryUsesCallbackEntry) {
    auto trace = std::make_unique<audio::LatencyTrace>();
    trace->callback(500);
    trace->skip();
    trace->callback(10000499);
    trace->skip();
    trace->callback(10000500);
    trace->skip();
    EXPECT_EQ(trace->warmupSkips, 2u);
    EXPECT_EQ(trace->skipped, 3u);
    EXPECT_EQ(trace->measurementStartUs, 10000500);
}

TEST(Latency, GraphChangesPreserveBlockBoundaries) {
    auto trace = std::make_unique<audio::LatencyTrace>();
    trace->format(1, 48000, 256, 48000);
    trace->format(1, 48000, 256, 48000);
    trace->format(1, 44100, 128, 48000);
    ASSERT_EQ(trace->formats, 2u);
    EXPECT_EQ(trace->history[0].firstBlock, 1u);
    EXPECT_EQ(trace->history[1].firstBlock, 3u);
    EXPECT_EQ(trace->history[1].denominator, 44100u);
    EXPECT_EQ(trace->history[1].frames, 128u);
}

TEST(Latency, ResamplingDoesNotExhaustHistory) {
    auto trace = std::make_unique<audio::LatencyTrace>();
    for (int i = 0; i < 2000; ++i) {
        trace->format(1, 44100, 278 + i % 2, 48000);
    }
    ASSERT_EQ(trace->formats, 1u);
    EXPECT_EQ(trace->history[0].frames, 278u);
    EXPECT_EQ(trace->history[0].maxFrames, 279u);
    EXPECT_FALSE(trace->formatOverflow);
}

TEST(Latency, LargeFrameChangeAtConstantRateStartsNewEntry) {
    auto trace = std::make_unique<audio::LatencyTrace>();
    trace->format(1, 48000, 256, 48000);
    trace->format(1, 48000, 1024, 48000);
    ASSERT_EQ(trace->formats, 2u);
    EXPECT_EQ(trace->history[1].firstBlock, 2u);
}

TEST(Latency, PollDelayOnlyDuringManualPlay) {
    for (unsigned flags = 0; flags < 8; ++flags) {
        EXPECT_EQ(audio::pollDelayMs(flags & 1, flags & 2, flags & 4), flags == 1 ? 1 : 2);
    }
}

TEST(Latency, LateAndDeferredAreDistinct) {
    audio::Song song;
    float pulse[]{.001f, 0};
    song.keys[0][0] = {pulse};
    for (int i = 0; i < 513; ++i) {
        song.bgm.emplace_back(0, pulse);
    }
    auto trace = std::make_unique<audio::LatencyTrace>();
    audio::Engine engine(song, false, trace.get());
    float block[2]{};
    engine.mix(block, 0);
    EXPECT_EQ(trace->deferredBgm, 1u);
    EXPECT_EQ(trace->lateBgm, 0u);
    engine.auditionKey(0, false, 0, 0);
    engine.endpoint(0, false, 0, 0);
    engine.endpoint(0, false, 0, 21);
    engine.endpoint(0, false, 0, 42);
    engine.mix(block, 21);
    EXPECT_EQ(trace->lateAudition, 1u);
    EXPECT_EQ(trace->lateEndpoint, 1u);
    EXPECT_EQ(trace->lateBgm, 256u);
    EXPECT_EQ(trace->deferredBgm, 2u);
    EXPECT_EQ(trace->deferredInput, 0u);
    engine.mix(block, 42);
    EXPECT_EQ(trace->lateEndpoint, 1u);
    EXPECT_EQ(trace->lateBgm, 257u);
    EXPECT_EQ(trace->deferredBgm, 2u);
}

TEST(Latency, RefilledRingAtLastFrame) {
    // A producer can refill a slot after the callback has popped a command.
    // Model the final observation without relying on thread scheduling.
    auto trace = std::make_unique<audio::LatencyTrace>();
    trace->finishInputBlock(255, 99, 98);
    trace->finishInputBlock(256, 99, std::nullopt);
    trace->finishInputBlock(256, 99, 100);
    EXPECT_EQ(trace->deferredInput, 0u);
    trace->finishInputBlock(256, 99, 99);
    EXPECT_EQ(trace->deferredInput, 1u);
    trace->finishInputBlock(256, 99, 98);
    EXPECT_EQ(trace->deferredInput, 2u);

    audio::Song song;
    float pulse[]{1, 0};
    song.keys[0][0] = {pulse};
    audio::Engine engine(song, false, trace.get());
    float block[2]{};
    engine.mix(block, 0);
    engine.auditionKey(0, false, 0, 0);
    engine.retry();
    engine.mix(block, 21);
    EXPECT_EQ(trace->lateAudition, 0u);
    EXPECT_EQ(trace->deferredInput, 2u);
    EXPECT_EQ(block[0], 0);
}

TEST(Latency, OnlyIdleLoopsChangeSchedulingClass) {
    for (int flag : {0, int(SCHED_RESET_ON_FORK)}) {
        EXPECT_EQ(audio::outputPolicy(SCHED_IDLE | flag), SCHED_OTHER | flag);
        for (int policy : {SCHED_OTHER, SCHED_BATCH, SCHED_FIFO, SCHED_RR}) {
            EXPECT_EQ(audio::outputPolicy(policy | flag), policy | flag);
        }
    }
    EXPECT_EQ(audio::outputPolicy(-1), -1);
}
