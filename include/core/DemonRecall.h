#pragma once
#include <algorithm>

namespace dt::demonRecall {
inline constexpr float armTime = .16f;
inline constexpr float flightStart = 1.16f, gateArrival = 1.60f, emerge = 1.79f, finish = 2.27f;
inline constexpr float transitLife = .40f;
inline constexpr float minimumTravel = 24.f;
inline constexpr float travelPerLevel = 24.f;
inline constexpr int maxTravelBonusLevels = 7;
constexpr float travelRange(float base, int level, int unlockLevel, float sizeScale) {
    return (base + travelPerLevel * std::clamp(level - unlockLevel, 0, maxTravelBonusLevels)) *
           sizeScale;
}
inline constexpr float autoThreatRadius = 115.f;
inline constexpr int artFps = 25;
} // namespace dt::demonRecall
