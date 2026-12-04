#pragma once
#include <array>
#include "core/DemonBackdraft.h"

namespace dt::win::backdraftAtlas {
inline constexpr int width = 744, height = 164, columns = 5, rows = 10, frames = 49;
inline constexpr float anchorX = 38.f, anchorY = 78.f;
// Match the visible sustain core of Steel Furnace Breath at 100%.
// The same world-size setting now scales both beams proportionally.
inline constexpr float steelLengthFit = 1.01f;
inline constexpr float steelCoreWidthFit = 1.95f;
inline constexpr std::array<const char*, 3> layers = {
    "L1-haze", "L2-energy-and-original-branches", "L3-flare-and-runes"
};
struct Sample { int current, next; float fade; };
// Sample the short overlap at the game's native 120 Hz simulation cadence.
inline constexpr int blendHz = 120;
inline constexpr int blendTicks = static_cast<int>(backdraft::end*blendHz) + 1;
inline int blendTick(float elapsed) {
    return std::clamp(static_cast<int>(elapsed*blendHz + 1e-4f), 0, blendTicks-1);
}

inline float ease(float x) { x = std::clamp(x, 0.f, 1.f); return x*x*(3.f-2.f*x); }
inline Sample sustain(float elapsed) {
    const float step = (elapsed - backdraft::firstHit) * backdraft::fps;
    // Continue forward motion, with a short overlap before returning to a live sustain frame.
    const float phase = step < 22.f ? 11.f + step : 15.f + std::fmod(step-22.f, 18.f);
    if (phase >= 29.f)
        return {static_cast<int>(phase), 11 + static_cast<int>(phase-29.f), ease((phase-29.f)*.25f)};
    return {static_cast<int>(phase), 0, 0.f};
}
inline Sample sample(float elapsed) {
    if (elapsed < backdraft::firstHit)
        return {static_cast<int>(11.f*std::max(0.f, elapsed)/backdraft::firstHit), 0, 0.f};
    if (elapsed < backdraft::tailStart) return sustain(elapsed);
    const float ending = std::clamp((elapsed-backdraft::tailStart)/(backdraft::end-backdraft::tailStart),0.f,1.f);
    const int tail = 34 + static_cast<int>(ending*14.f);
    if (ending >= .22f) return {tail, 0, 0.f};
    const Sample last = sustain(backdraft::tailStart - .001f);
    return {last.fade > .5f ? last.next : last.current, tail, ease(ending/.22f)};
}
} // namespace dt::win::backdraftAtlas
