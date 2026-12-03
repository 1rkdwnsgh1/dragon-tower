#pragma once

#include <algorithm>
#include <cmath>

namespace dt::moltenArt {
inline constexpr char file[] = "fx_molten_deposit.png";
inline constexpr char key[] = "molten_deposit";
inline constexpr int width = 320, height = 256, columns = 3, rows = 4, frames = 12;
inline constexpr float anchorX = 160.f, anchorY = 184.f;
inline constexpr float paintedRadiusX = 131.f, paintedRadiusY = 42.f;

struct Sample {
    int frame;
    float drop;
    float opacity;
};

inline Sample sample(double age, double coolAge, float fadeDuration) {
    if (coolAge >= 0.0) {
        const float c = static_cast<float>(std::clamp(coolAge / fadeDuration, 0.0, 1.0));
        return {8 + std::min(3, static_cast<int>(c * 4.f)), 0.f, std::min(1.f, (1.f - c) / .28f)};
    }
    if (age < .10) {
        const float t = static_cast<float>(std::clamp(age / .10, 0.0, 1.0));
        return {0, 63.f * t * t, 1.f};
    }
    if (age < .17) return {1, 0.f, 1.f};
    if (age < .24) return {2, 0.f, 1.f};
    // 다섯 장이 안정된 용철의 내부 흐름을 반복한다. 크기나 접지점은 변하지 않는다.
    return {3 + static_cast<int>(std::floor((age - .24) * 6.0 + 1e-6)) % 5, 0.f, 1.f};
}
}  // namespace dt::moltenArt
