#pragma once
#include <array>

namespace dt::furnaceGate {
inline constexpr int fps = 24;
inline constexpr int frameCount = 72;
inline constexpr std::array<int, 3> ignition{9, 14, 19};
inline constexpr std::array<float, 3> previewOffsets{302.f, 576.f, 850.f};
inline constexpr float previewReach = previewOffsets.back();
inline constexpr float previewHeight = 252.f;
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
