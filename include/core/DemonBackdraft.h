#pragma once

#include "core/MathUtil.h"

#include <algorithm>
#include <cmath>

// Shared gameplay timeline for sustained breaths, including Revenant Bonestorm.
namespace dt::sustainedBreathTiming {
inline constexpr float frameSeconds = .12f;
inline constexpr float firstHit = 4 * frameSeconds, interval = .25f;
inline constexpr int ticks = 10;
inline constexpr float recovery = 4 * frameSeconds;
inline constexpr float tailStart = firstHit + ticks*interval, end = tailStart + recovery;
}

namespace dt::backdraft {
using sustainedBreathTiming::firstHit;
using sustainedBreathTiming::interval;
using sustainedBreathTiming::ticks;
using sustainedBreathTiming::tailStart;
using sustainedBreathTiming::end;
inline constexpr int fps = 30;
inline constexpr float mouthX = 237.f, mouthY = 164.f;
inline constexpr float levelTolerance = 24.f, maxSlope = .62f;
inline constexpr float streamWidthScale = 1.25f;
inline Vec2 direction(bool left, Vec2 fromMouth = {}, float footDelta = 0.f, float size = 1.f) {
    const float sign = left ? -1.f : 1.f;
    const float ahead = sign * fromMouth.x;
    if (ahead < .01f || std::fabs(footDelta) <= levelTolerance * std::max(.75f, size))
        return {sign, 0.f};
    const float slope = std::clamp(fromMouth.y / ahead, -maxSlope, maxSlope);
    return Vec2{sign, slope}.normalized();
}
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
