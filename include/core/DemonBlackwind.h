#pragma once

#include <algorithm>
#include <array>

namespace dt::demonBlackwind {
inline constexpr int frames = 30, fps = 30, columns = 6, rows = 5;
inline constexpr int hitFrame = 18;
inline constexpr float hitTime = static_cast<float>(hitFrame) / fps;
inline constexpr float duration = static_cast<float>(frames) / fps;
inline constexpr float radiusX = 219.f, radiusY = 53.f;
inline constexpr float actorPixelsToWorld = .40f;
struct Atlas { const char* key; int width, height; float anchorX, anchorY; };
inline constexpr std::array<Atlas, 9> atlases{{
    {"ground_shadow",493,338,247,224}, {"warning",493,338,247,224},
    {"wind_back",493,338,247,224}, {"wind_front",493,338,247,224},
    {"rift",493,338,247,224}, {"impact",68,59,34,52},
    {"cast_back",405,277,170,243}, {"cast_front",405,277,170,243},
    {"body",400,272,155,245},
}};
inline int frame(float time) {
    return std::clamp(static_cast<int>(time * fps + 1.e-5f), 0, frames - 1);
}
inline bool inside(float dx, float dy, float rx) {
    if (rx <= 0.f) return false;
    const float x = dx / rx, y = dy / (rx * radiusY / radiusX);
    return x * x + y * y <= 1.f;
}
}  // namespace dt::demonBlackwind
