#pragma once

#include "core/MathUtil.h"

#include <algorithm>
#include <array>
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
// World-space scale of the approved pressure atlas at 100% character size.
inline constexpr float steelLengthFit = 1.01f, steelCoreWidthFit = 1.95f;
inline constexpr float coreEnd = 630.f;
inline constexpr float coreHalfWidth = 51.f;
inline constexpr float baseRange = coreEnd * steelLengthFit;
inline constexpr float baseRadius = coreHalfWidth * steelCoreWidthFit;

struct CoreSection { float x, above, below; };
// Smoothed scarlet core envelope, sampled from the live sustain atlas, relative to
// the mouth. Keep it stable across ticks; faint smoke, stray branches and the
// transparent tip do not extend the damaging area.
inline constexpr std::array<CoreSection, 9> core{{
    {  0.f, 33.f, 26.f}, { 45.f, 42.f, 51.f}, {145.f, 38.f, 43.f},
    {220.f, 25.f, 34.f}, {300.f, 26.f, 39.f}, {400.f, 38.f, 37.f},
    {540.f, 27.f, 29.f}, {600.f, 20.f, 18.f}, {coreEnd, 6.f, 6.f},
}};
inline float width(float radius, float u) {
    const float x = std::clamp(u, 0.f, 1.f) * coreEnd;
    for (std::size_t i = 1; i < core.size(); ++i) {
        const auto a = core[i-1], b = core[i];
        if (x <= b.x) {
            const float f = (x-a.x)/(b.x-a.x);
            return radius / coreHalfWidth * std::max(a.above+(b.above-a.above)*f,
                                                      a.below+(b.below-a.below)*f);
        }
    }
    return radius * core.back().below / coreHalfWidth;
}
inline bool intersects(Vec2 offset, Vec2 aim, float length, float radius, float reach) {
    if (length <= 0.f || radius <= 0.f) return false;
    const Vec2 p{offset.x * aim.x + offset.y * aim.y,
                 (offset.x * -aim.y + offset.y * aim.x) * (aim.x < 0.f ? -1.f : 1.f)};
    if (p.x < -reach || p.x > length + reach || std::fabs(p.y) > radius + reach) return false;
    const float sx = length / coreEnd, sy = radius / coreHalfWidth;
    for (std::size_t i = 1; i < core.size(); ++i) {
        const auto a = core[i-1], b = core[i];
        const float x0 = a.x*sx, x1 = b.x*sx;
        if (p.x < x0-reach || p.x > x1+reach) continue;
        const Vec2 top0{x0,-a.above*sy}, top1{x1,-b.above*sy};
        const Vec2 bottom0{x0,a.below*sy}, bottom1{x1,b.below*sy};
        if (p.x >= x0 && p.x <= x1) {
            const float f = (p.x-x0)/(x1-x0);
            if (p.y >= top0.y+(top1.y-top0.y)*f &&
                p.y <= bottom0.y+(bottom1.y-bottom0.y)*f) return true;
        }
        if (distancePointSegment(p, top0, top1) <= reach ||
            distancePointSegment(p, bottom0, bottom1) <= reach ||
            (i == 1 && distancePointSegment(p, top0, bottom0) <= reach) ||
            (i+1 == core.size() && distancePointSegment(p, top1, bottom1) <= reach)) return true;
    }
    return false;
}
inline bool hits(Vec2 p, Vec2 actor, Vec2 origin, Vec2 aim,
                 float length, float radius, float reach, float bodyRadius) {
    // Capsule covering the torso and neck up to the mouth, not a second damage pass.
    return intersects(p-origin, aim, length, radius, reach) ||
           distancePointSegment(p, actor, origin) <= bodyRadius + reach;
}
inline int bodyFrame(float t) {
    // Existing approved casting atlas supplies the pose; hold the loaded position, then release into its recovery.
    if (t < firstHit) return std::clamp(static_cast<int>(t * 36.f), 0, 10);
    if (t < tailStart) return 10 + static_cast<int>((t - firstHit) * 9.f) % 3;
    return 13 + std::clamp(static_cast<int>((t - tailStart) * 41.f), 0, 10);
}
}  // namespace dt::backdraft
