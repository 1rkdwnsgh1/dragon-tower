#pragma once
#include <array>
#include <vector>
#include "core/MathUtil.h"

namespace dt {
namespace emberSweep {
inline constexpr float begin = .42f, end = 1.27f, poseEnd = 1.59f;
inline constexpr float first = 1.92f, beat = .09f, finish = 2.73f, life = 4.18f;
inline constexpr float nearOffset = 26.5f, artScale = .5f;
// Calibrated when the ATTACK canvas was drawn at 1.0; keep ground heat at that
// position when the dragon and muzzle alone grow to their IDLE scale.
inline constexpr float groundReferenceBodyScale = 1.f;
inline constexpr float mouthX = .471f, mouthAboveFoot = .181f;
inline constexpr float fps = 24.f;
inline constexpr int cols = 6, cellW = 384, cellH = 208, pivotX = 192, pivotY = 175;
inline constexpr int traceMarks = 120, tracePixelsPerMark = 12, traceHeight = 16;
inline constexpr float traceStep = 3.f;
inline constexpr std::array<float,10> spots{{15,33,69,94,132,150,183,224,244,283}};
inline constexpr std::array<float,10> variation{{.96f,1.f,1.04f,.99f,1.f,.96f,1.02f,.99f,.94f,.88f}};
struct Atlas { const char* key; int frames; };
inline constexpr std::array<Atlas,6> atlases{{
    {"ember_ground",12},{"ember_energy",15},{"ember_shock",15},{"ember_echo",1},{"ember_rear",33},{"ember_front",19}
}};
inline float unit(float x) { return std::clamp(x,0.f,1.f); }
inline float ease(float x) { x=unit(x); return x*x*(3.f-2.f*x); }
inline float progress(float time) {
    const float x=unit((time-begin)/(end-begin));
    return .75f*x+.25f*ease(x);
}
inline float heatBirth(int i) {
    const float goal=spots[i]/315.f;
    float lo=begin, hi=end;
    for (int j=0;j<16;++j) {
        const float m=(lo+hi)*.5f;
        if (progress(m)<goal) lo=m;
        else hi=m;
    }
    return hi;
}
inline float blastTime(int i) { return first+beat*i; }
inline int pose(float t) {
    if (t<begin) return std::min(4,static_cast<int>(5.f*ease(t/begin)));
    if (t<end+.07f) return 5+std::min(2,static_cast<int>(3.f*unit((t-begin)/(end-begin))));
    return std::min(9,7+static_cast<int>(3.f*(t-end-.07f)/.25f));
}
}
struct EmberSweepCast {
    Vec2 mouth, nearPoint, farPoint;
    float scale=1.f, bodyScale=1.f, radius=48.f, rayDamage=0.f, burstDamage=0.f;
    float elapsed=0.f;
    int blasted=0;
    bool left=false;
    std::vector<int> rayHits;
    Vec2 endpoint(float t) const { return nearPoint+(farPoint-nearPoint)*emberSweep::progress(t); }
    Vec2 point(int i) const { return nearPoint+(farPoint-nearPoint)*(emberSweep::spots[i]/315.f); }
};
namespace emberSweep {
inline float cross(Vec2 a,Vec2 b) { return a.x*b.y-a.y*b.x; }
// Union of all ray positions during the step, plus the bright beam's half-width.
inline bool inRay(Vec2 p, Vec2 mouth, Vec2 a, Vec2 b, float reach) {
    const float c1=cross(a-mouth,p-mouth),c2=cross(b-a,p-a),c3=cross(mouth-b,p-b);
    if (std::fabs(cross(a-mouth,b-mouth))>.001f &&
        ((c1>=0.f&&c2>=0.f&&c3>=0.f)||(c1<=0.f&&c2<=0.f&&c3<=0.f))) return true;
    return distancePointSegment(p,mouth,a)<=reach || distancePointSegment(p,mouth,b)<=reach ||
           distancePointSegment(p,a,b)<=reach;
}
inline bool inBlast(Vec2 p,Vec2 foot,float radius,float body) {
    const Vec2 d=p-foot;
    const float x=d.x/(radius+body);
    const float y=d.y/((d.y<0.f?1.09f:.17f)*radius+body);
    return x*x+y*y<=1.f;
}
}
}
