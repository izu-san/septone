#include "stage.hpp"
#include <algorithm>

namespace play {
using namespace settings;

void Flow::release(bool pad) {
  held[pad] = 0;
  if (pad)
    motion = {};
}
void Flow::begin(int64_t now) {
  since = now;
  fade = ready = both = lastStart = -1;
  released = now;
  speedSteps = 0;
  baseDuration = 0;
  for (auto &mask : held)
    mask &= (1u << Start) | (1u << Select);
  motion = {};
}
void Flow::adjust(LaneView &v, int direction) {
  if (pressed(Select)) {
    v.duration = std::clamp(v.duration + direction, 1, 10000);
    speedSteps = baseDuration = 0;
  } else if (pressed(Start)) {
    if (v.sudden || !v.lifted)
      v.cover = std::clamp(v.cover + direction, 0, 1000);
    else
      v.lift = std::clamp(v.lift - direction, 0, 1000);
  }
}
void Flow::edge(Snapshot &s, int action, bool down, bool pad, int64_t now) {
  if (action < 0 || action > SecondScratch)
    return;
  unsigned bit = 1u << action;
  bool old = pressed(action);
  if (down)
    held[pad] |= bit;
  else
    held[pad] &= ~bit;
  if (old == pressed(action))
    return;
  bool system = action == Start || action == Select;
  if (system)
    released = now;
  if (!down)
    return;
  bool lane = action >= Key1 && action <= Key7;
  if (s.screen == Screen::Decide) {
    if (lane && (action - Key1) % 2 == 0 && now - since >= 700000 &&
        now - since < 3000000 && fade < 0)
      fade = now;
  } else if (s.screen == Screen::Result) {
    if (lane && action != Key6 && now - since >= 500000 && fade < 0)
      fade = now;
  } else {
    auto &v = s.options.view;
    if (action == Start && !pressed(Select)) {
      if (lastStart >= 0 && now - lastStart < 500000) {
        v.sudden = !v.sudden;
        lastStart = -1;
      } else
        lastStart = now;
    }
    if (pressed(Start) == pressed(Select))
      return;
    if (action == Scratch || action == SecondScratch)
      adjust(v, action == Scratch ? 1 : -1);
    if (lane) {
      int step = (action - Key1) % 2 ? 1 : -1;
      if (pressed(Select))
        adjust(v, step);
      else {
        if (!baseDuration)
          baseDuration = v.duration;
        // Fixed HS changes by one quarter of the initial speed per press.
        speedSteps = std::clamp(speedSteps + step, -3, baseDuration * 4);
        v.duration = std::clamp((baseDuration * 4 + (4 + speedSteps) / 2) /
                                    (4 + speedSteps),
                                1, 10000);
      }
    }
  }
}
Command Flow::advance(Snapshot &s, int64_t now) {
  if (pressed(Start) && pressed(Select)) {
    if (both < 0)
      both = now;
    if (s.screen == Screen::Decide ||
        (s.screen == Screen::Game && now - both > 1000000))
      return Command::Leave;
  } else
    both = -1;
  if (s.screen == Screen::Decide) {
    if (fade < 0 && now - since >= 3000000)
      fade = since + 3000000;
    if (fade >= 0 && now - fade >= 500000)
      return Command::Play;
  } else if (s.screen == Screen::Result) {
    if (fade >= 0 && now - fade >= 1000000) {
      if (pressed(Key5))
        return Command::Reroll;
      if (pressed(Key7))
        return Command::Retry;
      return Command::Leave;
    }
  } else {
    s.adjusting = pressed(Start) || pressed(Select);
    if (s.adjusting && s.now < 0)
      ready = -1;
    if (ready < 0 && !s.adjusting && now - since >= 3500000 &&
        now - released > 1000000)
      ready = now;
    s.ready = ready >= 0;
    if (ready >= 0 && now - ready >= 1200000)
      return Command::Audio;
  }
  if (fade >= 0)
    s.fade = std::clamp(double(now - fade) /
                            (s.screen == Screen::Decide ? 500000 : 1000000),
                        0., 1.);
  return Command::None;
}
} // namespace play
