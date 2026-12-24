#pragma once

#include <array>
#include <cstdint>

// Native UI roles. See docs/development/prism.md for pairings and skin
// boundaries.
namespace prism {
using Color = std::uint32_t; // sRGB 0xRRGGBB. Apply opacity in the renderer.
inline constexpr Color background = 0x10101d;
inline constexpr Color panel = 0x191927;
inline constexpr Color divider = 0x313144;
inline constexpr Color text = 0xf5f4ff;
inline constexpr Color secondary = 0xaaaac3;
inline constexpr Color focus = 0xa998ff;
inline constexpr Color onFocus = 0x19132d;
inline constexpr Color section = 0x282344;
inline constexpr Color keycap = 0x222233;
inline constexpr Color lightKey = 0xd9d7ee;
inline constexpr Color darkKey = 0x403f57;
inline constexpr std::array<Color, 7> spectrum{0x65ecda, 0x5edcff, 0x629bff, 0x9989ff,
                                               0xc586ff, 0xf08dca, 0xffab97};
inline constexpr Color warning = spectrum.back();
} // namespace prism
