#pragma once

#include "core/MathUtil.h"
#include <algorithm>
#include <cmath>

namespace dt {
namespace abyss {
inline constexpr int cap = 6;
inline constexpr int basicsPerMark = 3;
inline constexpr float judgment = .82f;
inline constexpr float duration = 1.46f;
inline constexpr float depth = .40f;

// The ritual is a six-sided ground seal. The animation draws this same hexagon.
inline bool inside(float x, float y, float radius) {
    if (radius <= 0.f) return false;
    const float u = std::abs(x) / radius;
    const float v = std::abs(y) / (radius * depth);
    return v <= 1.f && u + v * .5f <= 1.f;
}
struct Ledger {
    int marks = 0;
    int basicChain = 0;
    int lastSkill = -1;
    bool full() const { return marks >= cap; }
    void skill(int index) {
        if (full() || index == lastSkill) return;
        lastSkill = index;
        ++marks;
    }
    void basic() {
        if (full()) return;
        if (++basicChain >= basicsPerMark) {
            basicChain = 0;
            ++marks;
        }
    }
};
}  // namespace abyss

struct RedLawMark {
    Vec2 center{};
    float radius = 0.f;
    float damage = 0.f;
};
}  // namespace dt
