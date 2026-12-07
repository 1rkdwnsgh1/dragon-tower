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
inline constexpr float attackBonusPerMark = .05f;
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
// Rune identities follow the ultimate atlas order, independent of stack order.
inline constexpr std::array<int, cap> runeOrder{1, 5, 2, 0, 4, 3};
inline const std::array<Vec2, cap> runePins{{
    {.326f,-.174f}, {.386f,-.10f}, {.660f,-.165f},
    {.540f,.339f}, {-.637f,.292f}, {-.447f,-.066f}
}};
// First baked frame after the procedural handoff, in units of the cast's radius.
inline const std::array<Vec2, cap> runeSeats{{
    {-.262f,-.340f}, {.113f,-.340f}, {.440f,-.135f},
    {.291f,.004f}, {-.072f,.013f}, {-.254f,-.092f}
}};
inline constexpr float runeHandoff = .30f;
inline Vec2 runePin(std::size_t rune, bool left) {
    const Vec2 pin = runePins[rune];
    return {left ? -pin.x : pin.x, pin.y};
}
inline Vec2 runeRoute(Vec2 from, Vec2 to, float progress, float lift) {
    const float u = std::clamp(progress, 0.f, 1.f);
    const float s = u*u*(3.f-2.f*u);
    return from + (to-from)*s + Vec2{0.f, -lift*4.f*u*(1.f-u)};
}

struct Ledger {
    int marks = 0;
    int basicChain = 0;
    int lastSkill = -1;
    std::array<float, cap> runeAge{};
    void ageRunes(float dt) {
        for (int i = 0; i < marks && i < cap; ++i)
            runeAge[static_cast<std::size_t>(i)] = std::min(2.f, runeAge[static_cast<std::size_t>(i)] + dt);
    }
    bool full() const { return marks >= cap; }
    float attackMultiplier() const { return 1.f + std::clamp(marks, 0, cap) * attackBonusPerMark; }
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
