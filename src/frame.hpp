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
} // namespace play
