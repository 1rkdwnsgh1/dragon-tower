#pragma once
#include <array>

namespace dt::win::backdraftAtlas {
inline constexpr int width = 744, height = 164, columns = 5, rows = 10, frames = 49;
inline constexpr float anchorX = 38.f, anchorY = 78.f;
inline constexpr std::array<const char*, 3> layers = {
    "L1-haze", "L2-energy-and-original-branches", "L3-flare-and-runes"
};
} // namespace dt::win::backdraftAtlas
