#pragma once
#include "core/MathUtil.h"
#include <algorithm>
#include <cmath>

namespace dt::steelShatter {
inline constexpr float launch = .29f, recovery = .67f, speed = 580.f, orbRadius = 12.f;
inline constexpr float fxLife = .8f, hitInterval = .06f, referenceLength = 420.f;
inline constexpr int hitCount = 6, frames = 24, fps = 30, cols = 6, cw = 448, ch = 128;
inline constexpr float pivotX = 12.f, pivotY = 64.f;
inline constexpr int orbCell = 48;
inline constexpr char blastKey[] = "shatterburst";
inline constexpr char orbKey[] = "shatterorb";

inline Vec2 mouth(Vec2 dragon, float direction, float bodyHeight, float groundOffset) {
    return dragon + Vec2{direction * (.456f * bodyHeight), groundOffset - .238f * bodyHeight};
}

// First edge of a swept circle against another circle on a horizontal launch axis.
inline float contact(Vec2 orb, Vec2 target, float sign, float radius, float step) {
    const float y = target.y - orb.y;
    const float squared = radius * radius - y * y;
    if (squared < 0.f) return -1.f;
    const float cross = std::sqrt(squared);
    const float x = (target.x - orb.x) * sign;
    const float entry = std::max(0.f, x - cross);
    return x + cross >= 0.f && entry <= step ? entry : -1.f;
}

inline bool inBlast(Vec2 origin, Vec2 target, float sign, float span, float height, float radius) {
    const float x = (target.x - origin.x) * sign;
    const float y = target.y - origin.y;
    const float dx = x - std::clamp(x, 0.f, span);
    const float dy = y - std::clamp(y, -height, height);
    return dx * dx + dy * dy <= radius * radius;
}
}
