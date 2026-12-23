#pragma once

#include <algorithm>
#include <chrono>

namespace play {
// Both times are elapsed since stage entry. Round deadlines up so a wake
// exactly on a fractional boundary always belongs to the new slot.
inline std::chrono::nanoseconds nextFrame(std::chrono::nanoseconds started,
                                          std::chrono::nanoseconds finished,
                                          int milliHz) {
  using namespace std::chrono;
  using Block = duration<nanoseconds::rep, std::kilo>;
  constexpr auto block = nanoseconds(Block(1)).count();
  if (milliHz < 24000 || milliHz > 1000000)
    milliHz = 144000;
  auto whole = floor<Block>(started);
  auto slot = (started - whole).count() * milliHz / block;
  auto deadline =
      whole + nanoseconds(((slot + 1) * block + milliHz - 1) / milliHz);
  return std::max(finished, deadline);
}

// A driver may ignore interval one. Allow short swap queue bursts without
// competing with vblank and guard sustained rates above 4/3 of refresh.
class SwapGuard {
  int fast{};

public:
  bool needsTimer(std::chrono::nanoseconds work, int milliHz) {
    auto period = nextFrame({}, {}, milliHz);
    fast = work < period * 3 / 4 ? std::min(8, fast + 1) : 0;
    return fast == 8;
  }
};
} // namespace play
