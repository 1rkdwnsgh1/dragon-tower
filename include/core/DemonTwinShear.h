#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cmath>

namespace dt::demonTwinShear {
inline constexpr int slot = 7;
inline constexpr float openTime = .25f;
inline constexpr float leadStart = .38f;
inline constexpr float stagger = .07f;
inline constexpr float travel = .62f;
inline constexpr float meetTime = leadStart + stagger + travel;
inline constexpr float duration = 1.36f;
inline constexpr float baseSpan = 198.f;
inline constexpr float depthRatio = .46f;
inline constexpr float halfWidthRatio = .06f;

inline float castRange(float configuredRange,float span) {
    const float width=2.f*span*(1.f+halfWidthRatio);
    const float depth=2.f*span*depthRatio;
    return std::max(configuredRange,std::hypot(width,depth));
}

inline float ease(float u) {
    u = std::clamp(u, 0.f, 1.f);
    return u * u * (3.f - 2.f * u);
}
inline bool leads(int side,bool facingLeft) { return side==(facingLeft?-1:1); }
inline float start(int side, bool facingLeft) { return leadStart+(leads(side,facingLeft)?0.f:stagger); }
inline float progress(float t, int side, bool facingLeft) {
    const float u=std::clamp((t-start(side,facingLeft))/(meetTime-start(side,facingLeft)),0.f,1.f);
    constexpr std::array<float,8> time{0.f,.14f,.27f,.42f,.54f,.70f,.80f,1.f};
    constexpr std::array<float,8> first{0.f,.055f,.285f,.345f,.405f,.735f,.807f,1.f};
    constexpr std::array<float,8> second{0.f,.032f,.123f,.280f,.330f,.590f,.790f,1.f};
    const auto& value=leads(side,facingLeft)?first:second;
    size_t i=0;
    while(i+2<time.size() && u>time[i+1]) ++i;
    const auto slope=[&](size_t j) { return (value[j+1]-value[j])/(time[j+1]-time[j]); };
    const auto tangent=[&](size_t j) {
        if(j==0 || j==time.size()-1) return 0.f;
        const float a=slope(j-1),b=slope(j);
        return 2.f*a*b/(a+b);
    };
    const float dx=time[i+1]-time[i], v=(u-time[i])/dx, v2=v*v, v3=v2*v;
    return (2.f*v3-3.f*v2+1.f)*value[i]+(v3-2.f*v2+v)*dx*tangent(i)+
           (-2.f*v3+3.f*v2)*value[i+1]+(v3-v2)*dx*tangent(i+1);
}
inline float offset(float t, float span, int side, bool facingLeft) {
    return static_cast<float>(side)*span*(1.f-progress(t,side,facingLeft));
}
inline bool swept(float x, float y, float span, float before, float after, int side, bool facingLeft) {
    const float begins = start(side, facingLeft), ends = meetTime;
    if (after < begins || before >= ends || after <= before || std::fabs(y) > span * depthRatio) return false;
    const float prev = offset(before, span, side, facingLeft), next = offset(after, span, side, facingLeft);
    const float width = span * halfWidthRatio;
    return x >= std::min(prev, next) - width && x <= std::max(prev, next) + width;
}
}  // namespace dt::demonTwinShear
