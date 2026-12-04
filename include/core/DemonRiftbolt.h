#pragma once

namespace dt::demonRiftbolt {
inline constexpr float release = .10f;
inline constexpr float interval = .029f;
inline constexpr float beatInterval = .18f;
inline constexpr float duration = 1.f;
inline constexpr int maxHits = 6;
inline constexpr int beats = 5;
inline constexpr float damageFalloff = .78f;
inline constexpr float linkLife = .18f;
inline constexpr float outlineLife = .164f;
constexpr float time(int beat, int hop) { return release + beat * beatInterval + hop * interval; }
constexpr float actionLockLife = (beats - 1) * beatInterval + outlineLife;
static_assert(time(beats - 1, maxHits - 1) < duration);
}  // namespace dt::demonRiftbolt
