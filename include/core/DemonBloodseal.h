#pragma once

#include <array>

namespace dt::demonBloodseal {
inline constexpr float duration = 2.32f;
inline constexpr float depthRatio = .32f;
inline constexpr float impactLife = .22f;
inline constexpr std::array<float, 3> pulses{{.45f, 1.20f, 1.95f}};
inline bool inside(float dx, float dy, float rx) {
    if (rx <= 0.f) return false;
    const float x = dx / rx, y = dy / (rx * depthRatio);
    return x * x + y * y <= 1.f;
}
}
