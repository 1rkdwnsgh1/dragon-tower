#pragma once

#include <algorithm>
#include <cmath>

namespace dt::demonTwinShear {
inline constexpr int slot = 7;
inline constexpr float openTime = .25f;
inline constexpr float leadStart = .38f;
inline constexpr float stagger = .07f;
inline constexpr float travel = .62f;
inline constexpr float meetTime = leadStart + stagger + travel;
inline constexpr float duration = 1.36f;
inline constexpr float depthRatio = .46f;
inline constexpr float halfWidthRatio = .06f;

inline float ease(float u) {
    u = std::clamp(u, 0.f, 1.f);
    return u * u * (3.f - 2.f * u);
}
inline float start(int side, bool facingLeft) {
    return leadStart + (side == (facingLeft ? -1 : 1) ? 0.f : stagger);
}
inline float offset(float t, float span, int side, bool facingLeft) {
    return static_cast<float>(side) * span * (1.f - ease((t - start(side, facingLeft)) / travel));
}
inline bool swept(float x, float y, float span, float before, float after, int side, bool facingLeft) {
    const float begins = start(side, facingLeft), ends = begins + travel;
    if (after < begins || before >= ends || after <= before || std::fabs(y) > span * depthRatio) return false;
    const float prev = offset(before, span, side, facingLeft), next = offset(after, span, side, facingLeft);
    const float width = span * halfWidthRatio;
    return x >= std::min(prev, next) - width && x <= std::max(prev, next) + width;
}
}  // namespace dt::demonTwinShear
