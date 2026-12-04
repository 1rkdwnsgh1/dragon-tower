#pragma once

#include "core/MathUtil.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace dt {
namespace abyss {
inline constexpr int cap = 6;
inline constexpr int basicsPerMark = 3;
inline constexpr std::array<float, 10> pulseTimes{.90f, 1.05f, 1.20f, 1.35f, 1.50f, 1.65f, 1.80f, 1.95f, 2.10f, 2.25f};
inline constexpr float judgment = 3.10f;
inline constexpr float duration = 4.40f;
inline constexpr float depth = .260f;
inline constexpr float pulseDamage = .40f / pulseTimes.size();
inline constexpr float finalDamage = 3.00f; // 5x the original .60 finisher; pulses are unchanged.

// The authored oval is on the ground plane; both hit phases use this footprint.
inline bool inside(float x, float y, float radius) {
    if (radius <= 0.f) return false;
    const float u = std::abs(x) / radius;
    const float v = std::abs(y) / (radius * depth);
    return u*u + v*v <= 1.000001f;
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
    std::size_t pulses = 0;
};
}  // namespace dt
