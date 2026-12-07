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
inline constexpr float followSpeed = 225.f;
inline constexpr float trackingDelay = .17f;
inline constexpr float acceleration = 755.f;
inline constexpr float braking = 990.f;
inline constexpr float trackingSlack = 6.f;
inline constexpr float steeringStep = 1.f / 120.f;
inline constexpr float releaseMultiplier = 1.28f;
inline constexpr float depthRatio = .43f;
// Shorten just the portal-to-ground beam. Preserve width and 8/76 overlap into the gate.
inline constexpr float beamTopOverlapPerRadius = 8.f / 76.f;
inline constexpr float heightPerRadius = (3.55f - beamTopOverlapPerRadius) * .70f + beamTopOverlapPerRadius;

inline bool inside(float x, float y, float rx) {
    if (!(rx > 0.f)) return false;
    const float nx = x / rx;
    const float ny = y / (rx * depthRatio);
    return nx * nx + ny * ny <= 1.f;
}
}  // namespace dt::demonSkyRift
