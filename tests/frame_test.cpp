#include "frame.hpp"
#include <gtest/gtest.h>
#include <limits>

namespace play {
using namespace std::chrono_literals;

TEST(Frame, ConfiguredLimit) {
    EXPECT_EQ(frameInterval(0), 0ns);
    EXPECT_EQ(frameInterval(60), 16666667ns);
    EXPECT_EQ(frameInterval(144), 6944445ns);
}

TEST(Frame, CapDoesNotAccumulateWakeDelay) {
    for (int cap : {60, 144}) {
        auto start = 0ns;
        for (int i = 0; i < cap; ++i) {
            start = nextFrame(start, start + 1ms, cap * 1000) + 100us;
        }
        EXPECT_EQ(start, 1s + 100us);
    }
}

TEST(Frame, RenderBudget) {
    EXPECT_EQ(nextFrame(0ns, 2ms, 144000), 6944445ns);
    EXPECT_EQ(nextFrame(0ns, 6944445ns, 144000), 6944445ns);
    EXPECT_EQ(nextFrame(0ns, 8ms, 144000), 8ms);
    EXPECT_EQ(nextFrame(8ms, 9ms, 144000), 13888889ns);
    EXPECT_EQ(nextFrame(0ns, 100ms, 144000), 100ms);
    EXPECT_EQ(nextFrame(100ms, 101ms, 144000), 104166667ns);
    EXPECT_EQ(nextFrame(0ns, 1ms, 60000), 16666667ns);
    EXPECT_EQ(nextFrame(0ns, 1ms, 0), 6944445ns);
    EXPECT_EQ(nextFrame(100s, 100s, 143860), 100s + 6951203ns);
}

TEST(Frame, NoDriftOrCatchUp) {
    auto start = 0ns;
    for (int i = 0; i < 144; ++i) {
        auto deadline = nextFrame(start, start + 1ms, 144000);
        EXPECT_EQ(nextFrame(deadline - 1ns, deadline - 1ns, 144000), deadline);
        EXPECT_GT(nextFrame(deadline, deadline, 144000), deadline);
        EXPECT_EQ(nextFrame(deadline + 1ns, deadline + 1ns, 144000),
                  nextFrame(deadline, deadline, 144000));
        start = deadline;
    }
    EXPECT_EQ(start, 1s);
    EXPECT_EQ(nextFrame(12h, 12h + 1ms, 144000), 12h + 6944445ns);
    for (int i = 0; i < 100; ++i) {
        start = nextFrame(start, start + 7500us, 144000);
    }
    EXPECT_EQ(start, 1750ms);
}

TEST(Frame, SwapPacingOnlyGuardsSustainedRunaway) {
    SwapGuard guard;
    for (int i = 0; i < 31; ++i) {
        EXPECT_FALSE(guard.needsTimer(1ms, 144000));
    }
    EXPECT_TRUE(guard.needsTimer(1ms, 144000));
    EXPECT_TRUE(guard.needsTimer(2ms, 144000));
    EXPECT_TRUE(guard.needsTimer(6ms, 144000));
    EXPECT_FALSE(guard.needsTimer(7ms, 60000));
    for (int depth = 2; depth <= 4; ++depth) {
        SwapGuard queued;
        auto now = 0ns;
        for (int i = 0; i < 200; ++i) {
            auto start = now;
            now = std::max(now + 5100us, (i + 1 - depth) * 6944445ns);
            EXPECT_FALSE(queued.needsTimer(now - start, 144000));
        }
    }
    EXPECT_FALSE(guard.needsTimer(1ms, 144000));
    EXPECT_FALSE(guard.needsTimer(30ms, 144000));
    for (int i = 0; i < 1000; ++i) {
        EXPECT_FALSE(guard.needsTimer(6944us, 143970));
    }
}

TEST(Frame, RechecksSwapBlockingAfterTimerFallback) {
    SwapGuard guard;
    for (int i = 0; i < 100; ++i) {
        EXPECT_FALSE(guard.needsTimer(1ms, 0));
    }
    for (int i = 0; i < 32; ++i) {
        guard.needsTimer(1ms, 144000);
    }
    ASSERT_TRUE(guard.needsTimer(1ms, 144000));
    int timed = 0;
    while (timed < 300 && guard.needsTimer(1ms, 144000)) {
        ++timed;
    }
    ASSERT_LT(timed, 256);
    for (int i = 0; i < 100; ++i) {
        EXPECT_FALSE(guard.needsTimer(i < 4 ? 1ms : 7ms, 144000));
    }
}

TEST(Frame, PersistentNonblockingSwapsBackOff) {
    SwapGuard guard;
    for (int expected : {256, 512, 1024, 2048, 2048}) {
        for (int i = 0; i < 31; ++i) {
            ASSERT_FALSE(guard.needsTimer(1ms, 144000));
        }
        for (int i = 0; i < expected; ++i) {
            ASSERT_TRUE(guard.needsTimer(1ms, 144000)) << expected << " " << i;
        }
    }
    for (int i = 0; i < 31; ++i) {
        ASSERT_FALSE(guard.needsTimer(1ms, 60000));
    }
    for (int i = 0; i < 256; ++i) {
        ASSERT_TRUE(guard.needsTimer(1ms, 60000));
    }
    EXPECT_FALSE(guard.needsTimer(1ms, 60000));
}

TEST(Frame, UnknownRefreshHasACeilingWithoutThrottlingFastDisplays) {
    SwapGuard guard;
    EXPECT_EQ(displayRate(143.86f), 143860);
    EXPECT_EQ(displayRate(0), 0);
    EXPECT_EQ(displayRate(1001), 0);
    EXPECT_EQ(displayRate(std::numeric_limits<float>::quiet_NaN()), 0);
    for (int i = 0; i < 50; ++i) {
        guard.wake(0ns, 1ms, 60000);
    }
    EXPECT_EQ(guard.wake(2ms, 2100us, 0), 3ms);
    EXPECT_EQ(guard.wake(2ms, 4ms, 0), 4ms);
    EXPECT_EQ(guard.wake(2ms, 32ms, 0), 32ms);
    EXPECT_EQ(guard.wake(32ms, 32100us, 144000), 33736111ns);
    EXPECT_EQ(guard.wake(32ms, 36ms, 240000), 36ms);
}

TEST(Frame, StallDoesNotCancelGuardAndProbesAreBounded) {
    SwapGuard guard;
    for (int i = 0; i < 32; ++i) {
        guard.needsTimer(300us, 144000);
    }
    ASSERT_TRUE(guard.needsTimer(200ms, 144000));
    for (int i = 2; i < 256; ++i) {
        ASSERT_TRUE(guard.needsTimer(300us, 144000));
    }
    for (int i = 0; i < 31; ++i) {
        EXPECT_EQ(guard.wake(0ns, 300us, 144000), 1736111ns);
    }
    EXPECT_EQ(guard.wake(0ns, 300us, 144000), 6944445ns);
}

TEST(Frame, RestoredVsyncRefillsQueueDuringProbe) {
    for (int depth = 2; depth <= 4; ++depth) {
        for (auto work : {100us, 300us, 1000us}) {
            for (int phase = 0; phase <= 16; ++phase) {
                SCOPED_TRACE(::testing::Message() << depth << " " << work.count() << " " << phase);
                SwapGuard guard;
                auto now = 0ns;
                for (int i = 0; i < 31 + 256; ++i) {
                    now = guard.wake(now, now + work, 144000);
                }
                auto first = now + std::max(1ns, phase * 6944445ns / 16);
                for (int i = 0; i < 100; ++i) {
                    auto finish = std::max(now + work, first + (i - depth) * 6944445ns);
                    if (i < 31) {
                        now = guard.wake(now, finish, 144000);
                    } else {
                        ASSERT_FALSE(guard.needsTimer(finish - now, 144000)) << i;
                        now = finish;
                    }
                }
            }
        }
    }
}

TEST(Frame, AnchorRequiresAdvancingManualPlay) {
    EXPECT_EQ(LaneClock::anchor(42, 0, 1, false, false, false), 42);
    EXPECT_FALSE(LaneClock::anchor(42, 0, 1, true, false, false));
    EXPECT_FALSE(LaneClock::anchor(42, 0, 1, false, true, false));
    EXPECT_FALSE(LaneClock::anchor(42, 0, 1, false, false, true));
    EXPECT_FALSE(LaneClock::anchor(42, 1, 1, false, false, false));
    EXPECT_FALSE(LaneClock::anchor(42, -2, -1, false, false, false));
}

TEST(Frame, ShortBurstsStillDetectIgnoredSync) {
    FramePacer pacer;
    auto start = 0ns;
    for (int burst = 0; burst < 3; ++burst) {
        for (int i = 0; i < 20; ++i) {
            auto end = start + 1ms;
            auto deadline = pacer.wake(start, end, 144000, true, true, 0, false);
            if (burst == 2) {
                EXPECT_EQ(deadline, nextFrame(start, end, 144000));
            }
            start = deadline;
        }
        start += 200ms;
    }
}

TEST(Frame, LaneClockSamplesUnitRateWithoutPollingJitter) {
    LaneClock clock;
    for (int64_t frame = 1; frame <= 1000; ++frame) {
        int64_t now = frame * 6949;
        auto pump = now / 1060 * 1060;
        EXPECT_EQ(clock.sample(pump, pump * 1000, now * 1000), now);
    }
}

TEST(Frame, LaneClockBoundsPredictionAndFreezesAtClose) {
    LaneClock clock;
    EXPECT_EQ(clock.sample(-1, 1000, 8000000), -1);
    EXPECT_EQ(clock.sample(0, 2000, 1000), 0);
    EXPECT_EQ(clock.sample(100, 1000, 8000000), 4100);
    EXPECT_EQ(clock.sample(200, {}, 9000000), 4100);
    EXPECT_EQ(LaneClock{}.sample(200, {}, 9000000), 200);
}

TEST(Frame, AnimatedSceneDeadline) {
    FramePacer pacer;
    EXPECT_EQ(pacer.wake(0ns, 2ms, 143910, false, false, 0, false), nextFrame(0ns, 2ms, 143910));
    EXPECT_EQ(pacer.wake(0ns, 2ms, 0, true, true, 0, false), 6944445ns);
    EXPECT_EQ(pacer.wake(0ns, 2ms, 144000, true, true, 60, false), 16666667ns);
    EXPECT_EQ(pacer.wake(0ns, 2ms, 144000, true, false, 0, true), 2ms);
    EXPECT_EQ(pacer.wake(0ns, 2ms, 239760, false, true, 0, false), nextFrame(0ns, 2ms, 239760));
}
} // namespace play
