#pragma once
#include <stdint.h>

namespace TouchPolicy {
enum class Swipe { None, Left, Right, Up, Down };
constexpr bool moved(int dx, int dy) { return dx * dx + dy * dy >= 64; }
constexpr bool tap(bool hasMoved, uint32_t duration) { return !hasMoved && duration >= 30 && duration <= 280; }
constexpr int magnitude(int value) { return value < 0 ? -value : value; }
constexpr Swipe swipe(int dx, int dy)
{
  return magnitude(dx) >= 32 && magnitude(dx) * 2 > magnitude(dy) * 3 ? (dx < 0 ? Swipe::Left : Swipe::Right)
    : magnitude(dy) >= 32 && magnitude(dy) * 2 > magnitude(dx) * 3 ? (dy < 0 ? Swipe::Up : Swipe::Down) : Swipe::None;
}
static_assert(tap(false, 100) && !tap(true, 100) && !tap(false, 400), "only brief stationary contacts are taps");
static_assert(moved(8, 0) && moved(6, 6) && !moved(2, 2), "short swipe attempts suppress playback");
static_assert(swipe(33, 0) == Swipe::Right && swipe(-40, 5) == Swipe::Left, "horizontal travel works at any speed");
static_assert(swipe(0, 33) == Swipe::Down && swipe(2, -40) == Swipe::Up, "vertical travel works at any speed");
static_assert(swipe(25, 25) == Swipe::None && swipe(10, 0) == Swipe::None, "short or ambiguous movement performs no action");
}
