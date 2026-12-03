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
        if (shock > 0.f) {
            // A compact scarlet pressure flash sits behind the actors; tapered rays echo the hex gate.
            const float travel = .28f+.64f*sat(tail*5.2f);
            for (int i = 0; i < 6; ++i) {
                const PointF end = shape(m,i,travel,-2.f*s);
                const PointF rim = shape(m,(i+1)%6,travel,-2.f*s);
                const PointF foot{(end.X+rim.X)*.5f,(end.Y+rim.Y)*.5f};
                const PointF c{m.center.x,m.center.y-3.f*s};
                const PointF bend{.58f*foot.X+.42f*c.X+.08f*(rim.X-end.X),
                                  .58f*foot.Y+.42f*c.Y-.11f*(rim.Y-end.Y)};
                const std::array<PointF,5> crack{{c,{bend.X-8.f*s,bend.Y+4.f*s},foot,
                                                  {bend.X+9.f*s,bend.Y-5.f*s},{c.X-3.f*s,c.Y-5.f*s}}};
                SolidBrush ember(color(249,37,23,.34f*shock));
                g.FillPolygon(&ember,crack.data(),static_cast<INT>(crack.size()));
                segment(g,c,bend,color(255,65,41,.77f*shock),2.f*s);
                segment(g,bend,foot,color(239,27,21,.63f*shock),1.4f*s);
            }
        }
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
        if (!cast.hitDone) {
            const float mask = .77f+.24f*q;
            polygon(g,m,mask,lift,color(28,4,8,.95f*life),7.4f*s,color(44,2,9,.19f*life));
            polygon(g,m,mask,lift,color(245,27,25,.86f*life),2.4f*s,color(0,0,0,0.f));
            polygon(g,m,mask*.93f,lift-2.f*s,color(176,19,25,.74f*life),1.4f*s,color(0,0,0,0.f));
            for (int i=0;i<6;++i) {
                const auto a=shape(m,i,mask*.86f,lift);
                const auto b=shape(m,(i+1)%6,mask*.86f,lift);
                const PointF mid{(a.X+b.X)*.5f,(a.Y+b.Y)*.5f};
                const PointF toward{mid.X*.89f+m.center.x*.11f,
                    mid.Y*.89f+(m.center.y-lift)*.11f};
                segment(g,a,toward,color(211,21,29,.68f*life),1.3f*s);
                segment(g,toward,b,color(137,15,20,.62f*life),1.15f*s);
            }
        }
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
        const float half = (11.f+6.f*step)*s;
        const float h = (19.f+14.f*step)*s;
        const std::array<PointF,4> p{{{mid.X,mid.Y-h},{mid.X+half,mid.Y-2.f*s},
                                     {mid.X+2.f*s,mid.Y+h},{mid.X-half,mid.Y+3.f*s}}};
        SolidBrush slab(color(27,3,9,.91f*density));
        g.FillPolygon(&slab,p.data(),static_cast<INT>(p.size()));
        const std::array<PointF,3> edge{{p[0],p[1],{mid.X+1.f*s,mid.Y+2.f*s}}};
        SolidBrush spec(color(117,9,19,.84f*density));
        g.FillPolygon(&spec,edge.data(),static_cast<INT>(edge.size()));
        Pen rim(color(238,27,24,.91f*density),2.15f*s);
        g.DrawPolygon(&rim,p.data(),static_cast<INT>(p.size()));
        const float burn = (.72f+.28f*shock)*density;
        const PointF upper{mid.X+2.f*s,mid.Y-10.f*s};
        const PointF heart{mid.X-4.f*s,mid.Y-2.f*s};
        const PointF lower{mid.X+3.f*s,mid.Y+8.f*s};
        segment(g,upper,heart,color(255,63,44,burn),1.55f*s);
        segment(g,heart,lower,color(255,35,24,burn),1.55f*s);
        segment(g,{mid.X-5.f*s,mid.Y+5.f*s},{mid.X+5.f*s,mid.Y-4.f*s},color(210,23,22,burn),1.25f*s);
        if (shock > 0.f) {
            const PointF crest{base.X+(mid.X-base.X)*1.4f,base.Y-13.f*s-31.f*s*tail};
            segment(g,{base.X-8.f*s,base.Y+3.f*s},crest,color(255,29,22,.83f*shock),2.1f*s);
            segment(g,crest,{base.X+13.f*s,base.Y-4.f*s},color(238,24,22,.65f*shock),1.5f*s);
        }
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
