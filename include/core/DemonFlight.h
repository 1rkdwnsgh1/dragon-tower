#pragma once
#include <array>
#include <cmath>

namespace dt::demonFlight {
inline constexpr std::array<int, 16> endsMs{100, 160, 220, 290, 350, 420, 490, 560,
                                           710, 880, 980, 1100, 1230, 1350, 1480, 1600};
inline constexpr int periodMs = endsMs.back();
inline constexpr int fxFps = 24;
inline constexpr int fxFrames = 8 * fxFps;
inline constexpr int fxWidth = 192, fxHeight = 130, fxColumns = 8;

inline int bodyFrame(double elapsed) {
    double ms = std::fmod(elapsed > 0.0 ? elapsed * 1000.0 : 0.0, periodMs);
    for (int i = 0; i < static_cast<int>(endsMs.size()); ++i)
        if (ms < endsMs[static_cast<size_t>(i)]) return i;
    return 0;
}
inline int effectFrame(double elapsed) {
    const double seconds = std::fmod(elapsed > 0.0 ? elapsed : 0.0, 8.0);
    return static_cast<int>(seconds * fxFps) % fxFrames;
}
} // namespace dt::demonFlight
