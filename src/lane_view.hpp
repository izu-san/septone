#pragma once
namespace settings {
struct LaneView {
  int mode = 0, duration = 500, cover = 200, lift = 100;
  bool sudden = true, lifted = false;
  int assist = 0, offset = 0;
  bool autoTiming = false, autoBga = false;
  int gauge = 2, shift = 0, fix = 3,
      speed = 100; // HS in hundredths when unlocked.
  int bottom = 0;
  bool operator==(const LaneView &) const = default;
};
} // namespace settings
