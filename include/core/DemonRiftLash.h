#pragma once

#include <algorithm>

namespace dt::demonRift {
inline constexpr int frames = 24, fps = 30, cell = 256, columns = 6, rows = 4;
inline constexpr int hitFrame = 9;  // zero-based: F10 in the approved 24-frame timing sheet
inline constexpr float hitTime = static_cast<float>(hitFrame) / fps;
inline constexpr float duration = static_cast<float>(frames) / fps;
inline constexpr float pivotX = 151.f, pivotY = 124.f;
inline int frame(float elapsed) {
    return std::clamp(static_cast<int>(elapsed * fps + 1e-5f), 0, frames - 1);
}
} // namespace dt::demonRift
