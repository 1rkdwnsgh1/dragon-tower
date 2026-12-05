#pragma once

#include "core/MathUtil.h"

#include <algorithm>
#include <array>

namespace dt::breathHit {
struct Section { float x, above, below; };
inline constexpr float bodyRadiusRatio = .75f;
inline constexpr float anchorX = 64.f;
inline constexpr float umbralVisualTipX = 967.f;
inline const Vec2 revenantMouth{243.f, 129.f};
inline const std::array<Vec2, 12> shadowMouth{{
    {232,112},{233,110},{225,100},{229,100},{224,99},{239,104},
    {246,108},{248,110},{245,113},{232,116},{230,117},{232,117},
}};
// Furnace's stream footprint was authored against the 1.0 attack canvas. The
// mobile muzzle follows the real pose, but body-size normalization must not
// enlarge that approved stream or change its hit silhouette.
inline constexpr float furnaceFxReferenceScale = 1.f;

inline float layeredScale(bool umbral, float configuredRange, float attackBodyHeight) {
    return umbral ? configuredRange/(umbralVisualTipX-anchorX) : attackBodyHeight*(175.f/256.f)/88.f;
}
inline Vec2 mouthPosition(Vec2 actor, Vec2 anchor, bool left, float bodyHeight, float footOffset,
                          float aspect = 1.f) {
    return actor + Vec2{(left ? -1.f : 1.f)*(anchor.x-128.f)/256.f*bodyHeight*aspect,
                        footOffset+(anchor.y-240.f)/256.f*bodyHeight};
}
// Median silhouette of the eight L1 sustain cells; particles, smoke and dim tail are decorative.
// The furnace uses the same L1 core as Bonestorm, with its own animated mouth transform.
inline constexpr std::array<Section, 9> bonestorm{{
    {0,19,21},{80,32,37},{140,44,41},{300,46,45},{490,43,43},
    {690,44,40},{760,44,38},{810,26,22},{850,7,7},
}};
inline constexpr std::array<Section, 9> umbral{{
    {0,30,44},{30,68,57},{80,80,81},{220,84,84},{490,80,82},
    {760,85,85},{810,81,81},{850,72,72},{880,46,46},
}};

template <std::size_t N>
inline bool intersects(Vec2 offset, Vec2 aim, const std::array<Section, N>& core,
                       float sx, float sy, float reach, bool mirror) {
    if (core.size() < 2 || sx <= 0.f || sy <= 0.f) return false;
    const Vec2 p{offset.x * aim.x + offset.y * aim.y,
                 (offset.x * -aim.y + offset.y * aim.x) * (mirror ? -1.f : 1.f)};
    if (p.x < -reach || p.x > core.back().x*sx + reach) return false;
    for (std::size_t i = 1; i < core.size(); ++i) {
        const auto a = core[i-1], b = core[i];
        const float x0 = a.x*sx, x1 = b.x*sx;
        if (p.x < x0-reach || p.x > x1+reach) continue;
        const Vec2 top0{x0,-a.above*sy}, top1{x1,-b.above*sy};
        const Vec2 bottom0{x0,a.below*sy}, bottom1{x1,b.below*sy};
        if (p.y < std::min(top0.y, top1.y)-reach || p.y > std::max(bottom0.y, bottom1.y)+reach) continue;
        if (p.x >= x0 && p.x <= x1) {
            const float f = (p.x-x0)/(x1-x0);
            if (p.y >= top0.y+(top1.y-top0.y)*f &&
                p.y <= bottom0.y+(bottom1.y-bottom0.y)*f) return true;
        }
        if (distancePointSegment(p, top0, top1) <= reach ||
            distancePointSegment(p, bottom0, bottom1) <= reach ||
            (i == 1 && distancePointSegment(p, top0, bottom0) <= reach) ||
            (i+1 == core.size() && distancePointSegment(p, top1, bottom1) <= reach)) return true;
    }
    return false;
}

inline bool bodyOverlaps(Vec2 p, Vec2 actor, Vec2 origin, float reach, float bodyRadius) {
    return distancePointSegment(p, actor, origin) <= bodyRadius + reach;
}
} // namespace dt::breathHit
