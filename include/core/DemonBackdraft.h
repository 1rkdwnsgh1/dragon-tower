#pragma once

#include "core/MathUtil.h"

#include <algorithm>
#include <cmath>

namespace dt::backdraft {
inline constexpr float firstHit = .30f, interval = .18f, tailStart = 1.30f, end = 1.58f;
inline constexpr int ticks = 6, fps = 30;
inline constexpr float mouthX = 237.f, mouthY = 164.f, slope = .16f;
inline Vec2 direction(bool left) { return Vec2{left ? -1.f : 1.f, slope}.normalized(); }
inline Vec2 mouth(Vec2 actor, bool left, float bodyHeight, float footOffset) {
    return actor + Vec2{(left ? -1.f : 1.f) * (mouthX / 256.f - .5f) * bodyHeight,
                       footOffset + (mouthY - 240.f) / 256.f * bodyHeight};
}
inline float width(float radius, float u) { return radius * (.08f + .92f * std::clamp(u, 0.f, 1.f)); }
inline bool intersects(Vec2 offset, Vec2 aim, float length, float radius, float reach) {
    if (length <= 0.f || radius <= 0.f) return false;
    const float u = offset.x * aim.x + offset.y * aim.y;
    const float v = offset.x * -aim.y + offset.y * aim.x;
    return u >= 0.f && u <= length + reach && std::fabs(v) <= width(radius, u / length) + reach;
}
inline int bodyFrame(float t) {
    // Existing approved casting atlas supplies the pose; hold the loaded position, then release into its recovery.
    if (t < firstHit) return std::clamp(static_cast<int>(t * 36.f), 0, 10);
    if (t < tailStart) return 10 + static_cast<int>((t - firstHit) * 9.f) % 3;
    return 13 + std::clamp(static_cast<int>((t - tailStart) * 41.f), 0, 10);
}
}  // namespace dt::backdraft
