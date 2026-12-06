#pragma once
#include <algorithm>
#include "core/MathUtil.h"

namespace dt::shadowEcho {
inline constexpr float depart=.20f, arrive=.46f, hit=.63f, duration=.96f;

struct Trail {
    Vec2 from;
    Vec2 end;
    float radius=30.f;
    float damage=0.f;
};
inline float progress(float time) {
    const float t=std::clamp((time-depart)/(arrive-depart),0.f,1.f);
    return t*t*(3.f-2.f*t);
}
}  // namespace dt::shadowEcho
