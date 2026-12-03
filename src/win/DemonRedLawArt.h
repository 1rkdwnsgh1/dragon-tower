#pragma once

#include "core/World.h"
#include <array>
#include <gdiplus.h>

namespace dt::win::redLawArt {
using namespace Gdiplus;

inline float sat(float a) { return std::clamp(a, 0.f, 1.f); }
inline Color color(int r, int g, int b, float a) { return Color(BYTE(255.f * sat(a)), BYTE(r), BYTE(g), BYTE(b)); }
inline constexpr std::array<float,6> xs{1.f,.5f,-.5f,-1.f,-.5f,.5f};
inline constexpr std::array<float,6> ys{0.f,1.f,1.f,0.f,-1.f,-1.f};
inline PointF shape(const RedLawMark& m, int i, float size, float rise = 0.f) {
    return {m.center.x + xs[static_cast<size_t>(i)] * m.radius * size,
            m.center.y + ys[static_cast<size_t>(i)] * m.radius * abyss::depth * size - rise};
}
inline void segment(Graphics& g, PointF a, PointF b, Color c, float width) {
    Pen pen(c, width);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    g.DrawLine(&pen, a, b);
}
inline void polygon(Graphics& g, const RedLawMark& m, float size, float rise, Color outline, float width, Color fill) {
    std::array<PointF,6> p{};
    for (int i = 0; i < 6; ++i) p[static_cast<size_t>(i)] = shape(m, i, size, rise);
    SolidBrush brush(fill);
    g.FillPolygon(&brush, p.data(), static_cast<INT>(p.size()));
    Pen pen(outline, width);
    pen.SetLineJoin(LineJoinRound);
    g.DrawPolygon(&pen, p.data(), static_cast<INT>(p.size()));
}

inline void draw(Graphics& g, const DragonActor& d, bool front) {
    if (!d.skillCast || !d.skillCast->redLaw) return;
    const auto& cast = *d.skillCast;
    const auto& m = *cast.redLaw;
    const float age = cast.elapsed;
    const float q = sat(age / abyss::judgment);
    const float tail = sat((age - abyss::judgment) / (abyss::duration - abyss::judgment));
    const float life = sat(age / .12f) * (1.f - tail);
    const float shock = cast.hitDone ? (1.f - tail) * (1.f - tail) : 0.f;
    const float r = m.radius;
    const float s = std::clamp(r / 236.f, .43f, 1.8f);
    if (!front) {
        // Reads immediately as a hexagonal area, matching gameplay membership exactly.
        polygon(g, m, 1.f, 0.f, color(23,7,9,.87f*life), 7.f*s, color(22,2,7,(.20f+shock*.32f)*life));
        polygon(g, m, 1.f, 0.f, color(255,27,21,(.52f+.37f*q)*life), 2.35f*s, color(0,0,0,0.f));
        polygon(g, m, .84f, 0.f, color(162,15,20,.68f*life), 1.25f*s, color(0,0,0,0.f));
        for (int i = 0; i < 6; ++i) {
            const auto a = shape(m, i, .81f);
            const auto b = shape(m, (i+2)%6, .81f);
            segment(g,a,b,color(122,17,21,.53f*life),1.3f*s);
        }
        const float lift = (95.f + 45.f * (1.f - q)) * s;
        if (!cast.hitDone)
            polygon(g,m,.77f+.24f*q,lift,color(242,23,28,.65f*life),2.8f*s,color(55,1,9,.17f*life));
        if (shock > 0.f) {
            polygon(g,m,.24f+.76f*sat(tail*2.6f),.9f*s,color(255,73,48,.92f*shock),3.5f*s,
                    color(212,23,17,.34f*shock));
            polygon(g,m,.16f+.82f*sat(tail*2.f),1.8f*s,color(255,185,115,.57f*shock),1.8f*s,
                    color(0,0,0,0.f));
        }
        return;
    }
    // Six hovering tablets compress into their ground anchors. This is not a downpour.
    for (int i = 0; i < 6; ++i) {
        const float step = sat((q - .048f * i) * 1.37f);
        const float lift = (110.f * (1.f-step) + 17.f) * s;
        const float fray = tail * 30.f * s;
        const PointF base = shape(m,i,.91f);
        const PointF mid{base.X + xs[static_cast<size_t>(i)] * fray,
                         base.Y-lift - (cast.hitDone ? tail * 22.f*s : 0.f)};
        const float density = life * sat((q+.065f-.045f*i)*5.f);
        const float half = (9.f+4.f*step)*s;
        const float h = (16.f+12.f*step)*s;
        const std::array<PointF,4> p{{{mid.X,mid.Y-h},{mid.X+half,mid.Y-2.f*s},
                                     {mid.X+2.f*s,mid.Y+h},{mid.X-half,mid.Y+3.f*s}}};
        SolidBrush slab(color(27,3,9,.91f*density));
        g.FillPolygon(&slab,p.data(),static_cast<INT>(p.size()));
        Pen rim(color(238,27,24,.91f*density),2.f*s);
        g.DrawPolygon(&rim,p.data(),static_cast<INT>(p.size()));
        segment(g,{mid.X-3.7f*s,mid.Y+3.f*s},{mid.X+4.f*s,mid.Y-7.f*s},color(255,56,35,.79f*density),1.4f*s);
        segment(g,{mid.X-4.2f*s,mid.Y-2.4f*s},{mid.X+4.8f*s,mid.Y+4.f*s},color(196,24,20,.78f*density),1.1f*s);
        if (shock == 0.f) {
            segment(g,{mid.X,mid.Y+h},base,color(143,17,23,.61f*density),1.15f*s);
        } else {
            for (int j=0;j<4;++j) {
                const float v = static_cast<float>(j);
                const PointF dust{base.X+(v-1.5f)*s*tail*24.f,
                    base.Y-(12.f+v*10.f)*s*tail};
                segment(g,dust,{dust.X+(v-1.5f)*2.4f*s,dust.Y-(6.f+v)*s},
                        color(255,45+int(v)*10,20,.69f*shock), (2.f-v*.25f)*s);
            }
        }
    }
    if (!cast.hitDone) {
        const float drift = .63f+.24f*q;
        const PointF a = shape(m,cast.facingLeft ? 0 : 3,drift,18.f*s);
        const PointF hand{d.pos.x+(cast.facingLeft ? -22.f : 22.f)*s,d.pos.y-10.f*s};
        const PointF fold{(a.X+hand.X)*.5f, std::max(a.Y,hand.Y)-26.f*s};
        segment(g,hand,fold,color(25,2,8,.79f*life),5.5f*s);
        segment(g,fold,a,color(25,2,8,.79f*life),5.5f*s);
        segment(g,hand,fold,color(255,28,27,.78f*life),1.8f*s);
        segment(g,fold,a,color(255,28,27,.78f*life),1.8f*s);
    }
}
}  // namespace dt::win::redLawArt
