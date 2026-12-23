#include "frame.hpp"
#include <gtest/gtest.h>

namespace play {
using namespace std::chrono_literals;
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
  for (int i = 0; i < 100; ++i)
    start = nextFrame(start, start + 7500us, 144000);
  EXPECT_EQ(start, 1750ms);
}
TEST(Frame, SwapPacingOnlyGuardsSustainedRunaway) {
  SwapGuard guard;
  for (int i = 0; i < 31; ++i)
    EXPECT_FALSE(guard.needsTimer(1ms, 144000));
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
  for (int i = 0; i < 1000; ++i)
    EXPECT_FALSE(guard.needsTimer(6944us, 143970));
}
TEST(Frame, RechecksSwapBlockingAfterTimerFallback) {
  SwapGuard guard;
  for (int i = 0; i < 100; ++i)
    EXPECT_FALSE(guard.needsTimer(1ms, 0));
  for (int i = 0; i < 32; ++i)
    guard.needsTimer(1ms, 144000);
  ASSERT_TRUE(guard.needsTimer(1ms, 144000));
  int timed = 0;
  while (timed < 300 && guard.needsTimer(1ms, 144000))
    ++timed;
  ASSERT_LT(timed, 256);
  for (int i = 0; i < 100; ++i)
    EXPECT_FALSE(guard.needsTimer(i < 4 ? 1ms : 7ms, 144000));
}
} // namespace play
