#pragma once

#include "core/DemonRecall.h"
#include "core/MathUtil.h"
#include <algorithm>

namespace dt::win::recallArt {
struct Atlas { const char* key; int w,h,frames,cols; float pivotX,pivotY; };
inline constexpr Atlas entry{"entry",424,288,29,5,268,256};
inline constexpr Atlas exit{"exit",424,288,13,5,156,256};
inline constexpr Atlas wind{"wind",944,227,22,4,34,214};
inline constexpr Atlas portal{"portal",212,254,24,6,106,222};
inline constexpr Atlas mark{"mark",212,254,24,6,106,222};
inline constexpr Atlas atlases[]{entry,exit,wind,portal,mark};
inline constexpr float windReferenceDistance = 872.f;
inline constexpr float artToWorld = .40f;
inline constexpr float bodyPivotOffset = 130.f;
// The intact 243px Recall cel should span the same ~122 world px as Demon IDLE.
// Keep this on the body layer; using it for the portal would also enlarge the FX.
inline constexpr float bodySizeRatio = 1.26f;
inline int frame(const Atlas& a, float t, bool loop = false) {
    const int f = static_cast<int>(std::max(0.f,t)*demonRecall::artFps+.0001f);
    return loop ? f%a.frames : std::min(f,a.frames-1);
}
} // namespace dt::win::recallArt
