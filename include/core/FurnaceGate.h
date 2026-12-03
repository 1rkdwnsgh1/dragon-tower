#pragma once
#include <algorithm>
#include <array>

namespace dt::furnaceGate {
inline constexpr int fps = 24;
inline constexpr int frameCount = 72;
inline constexpr int variants = 3;
inline constexpr int basePillars = 3;
inline constexpr int maxPillars = 10;
inline constexpr int windupFrames = 9;
inline constexpr int volleyGap = 5;
inline constexpr int castPoseEnd = 15;
inline constexpr int hitFxFrames = 13;
inline constexpr int hitFlakeFrames = 7;
inline constexpr const char* hitFxKey = "gate_hit_steel";
inline constexpr float artScale = 0.6f;
inline constexpr float previewHeight = 252.f;
constexpr int ignitionFrame(int slot) { return windupFrames + volleyGap * (slot % variants); }
constexpr int pillarCount(int level, int unlockLevel) {
    return basePillars + std::clamp(level - unlockLevel, 0, maxPillars - basePillars);
}
constexpr float seconds(int frame) { return static_cast<float>(frame) / fps; }

struct Atlas {
    const char* key;
    int width, height, columns, rows, frames, anchorX, anchorY;
};
// 균열·연기 공통, 기둥별 용철 잔류·화염·철편.
inline constexpr Atlas atlases[] = {
    {"01_ground_crack", 310, 88, 6, 7, 39, 155, 57},
    {"05_smoke_embers", 320, 360, 6, 6, 36, 160, 311},
    {"07_molten_fall_1", 320, 332, 6, 9, 51, 160, 290},
    {"03_fire_1_normal", 320, 332, 6, 6, 33, 160, 290},
    {"04_steel_1", 320, 332, 6, 5, 27, 160, 290},
    {"07_molten_fall_2", 320, 332, 6, 9, 51, 160, 290},
    {"03_fire_2_normal", 320, 332, 6, 6, 33, 160, 290},
    {"04_steel_2", 320, 332, 6, 5, 27, 160, 290},
    {"07_molten_fall_3", 320, 332, 6, 9, 51, 160, 290},
    {"03_fire_3_normal", 320, 332, 6, 6, 33, 160, 290},
    {"04_steel_3", 320, 332, 6, 5, 27, 160, 290},
};
}  // namespace dt::furnaceGate
