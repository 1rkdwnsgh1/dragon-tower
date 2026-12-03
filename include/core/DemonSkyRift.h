#pragma once

#include <algorithm>
#include <cmath>

namespace dt::demonSkyRift {
inline constexpr int slot = 3;
inline constexpr float openTime = .35f;
inline constexpr float firstPulse = .50f;
inline constexpr float interval = .25f;
inline constexpr float closeTime = .24f;
inline constexpr float frontDistance = 125.f;
inline constexpr float followSpeed = 360.f;
inline constexpr float releaseMultiplier = 1.28f;
inline constexpr float depthRatio = .43f;
inline constexpr float heightPerRadius = 2.3f;

inline bool inside(float x, float y, float rx) {
    if (!(rx > 0.f)) return false;
    const float nx = x / rx;
    const float ny = y / (rx * depthRatio);
    return nx * nx + ny * ny <= 1.f;
}
}  // namespace dt::demonSkyRift
