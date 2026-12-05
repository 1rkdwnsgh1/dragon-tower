#pragma once

#include "core/MathUtil.h"
#include <algorithm>

namespace dt::steelReforge {
constexpr float interval = .75f;
constexpr float cooling = 1.15f;
constexpr float pulseLife = .45f;
constexpr float depthRatio = .18f;
constexpr int maxHeat = 6;
constexpr float addedHeal = .0035f;
constexpr int fps = 48;
struct Field {
    Vec2 position;
    float radius = 1.f;
    float duration = 5.25f;
    float baseHeal = .008f;
    float age = 0.f;
    float pulseAge = pulseLife;
    int beat = 1;
    int heat = 0;
};

inline bool inside(const Field& f, Vec2 position) {
    const Vec2 d = position - f.position;
    const float x = d.x / f.radius;
    const float y = d.y / (f.radius * depthRatio);
    return x*x + y*y <= 1.000001f;
}

inline float healFraction(float base, int heat) {
    return base + addedHeal * std::clamp(heat, 0, maxHeat);
}
}
