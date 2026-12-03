#pragma once

#include "core/World.h"
#include <algorithm>
#include <cmath>
#include <gdiplus.h>

namespace dt::win::spireArt {
using namespace Gdiplus;
inline float sat(float x) { return std::clamp(x, 0.f, 1.f); }
inline float curve(float x) { x = sat(x); return x * x * (3.f - 2.f * x); }
inline Color ink(BYTE r, BYTE g, BYTE b, float a) {
    return Color(static_cast<BYTE>(255.f * sat(a)), r, g, b);
}
inline constexpr float pi = 3.14159265f;

template<typename Fn>
inline void each(const World& world, const Fn& fn) {
    if (world.dragon().demonSpire) fn(*world.dragon().demonSpire);
    for (const auto& member : world.party())
        if (member.actor.demonSpire) fn(*member.actor.demonSpire);
}

inline void structure(Graphics& g, const demonSpire::Spire& spire) {
    const float z = spire.scale;
    const float a = spire.age;
    const float rest = demonSpire::lifetime - a;
    const float vanish = curve(rest / .35f);
    const float rise = curve((a - .065f) / .33f) * (spire.bolt ? 1.f : .63f + .37f * vanish);
    const float baseAlpha = vanish * (.52f + .48f * curve(a / .17f));
    const float charge = spire.nextShot == demonSpire::fireTimes.size() ? 0.f :
        curve(1.f - (demonSpire::fireTimes[spire.nextShot] - a) / .18f);
    const float fire = spire.nextShot == 0 ? 0.f :
        1.f - curve((a - demonSpire::fireTimes[spire.nextShot - 1]) / .14f);
    const float hot = std::max(charge * .74f, fire);
    const auto pad = [&](float x, float y) { return PointF(spire.foot.x + x*z, spire.foot.y + y*z); };
    const auto up = [&](float x, float y) { return PointF(spire.foot.x + x*z, spire.foot.y + y*z*rise); };

    PointF foot[] = {pad(-30,5),pad(-13,-9),pad(19,-8),pad(33,4),pad(11,12),pad(-16,12)};
    SolidBrush shade(ink(17,12,18,.53f * baseAlpha));
    g.FillPolygon(&shade, foot, 6);
    Pen seal(ink(165,33,28,.72f * baseAlpha + .23f*hot), 1.25f*z);
    PointF cornerA[] = {pad(-29,4),pad(-14,-8),pad(-2,-8)};
    PointF cornerB[] = {pad(8,11),pad(30,5),pad(20,-2)};
    g.DrawLines(&seal, cornerA, 3);
    g.DrawLines(&seal, cornerB, 3);
    if (rise <= .005f) return;

    // Opaque faceted obsidian rather than a soft pillar of smoke or flame.
    const float hullAlpha = vanish * curve(a / .18f);
    PointF hull[] = {up(-21,2),up(-19,-17),up(-13,-27),up(-18,-51),
                     up(-5,-59),up(5,-77),up(18,-62),up(13,-39),
                     up(22,-23),up(20,-3),up(9,5)};
    SolidBrush deep(ink(25,25,33,hullAlpha));
    Pen boundary(ink(105,103,112,hullAlpha * .86f), 1.25f*z);
    g.FillPolygon(&deep,hull,11);
    g.DrawPolygon(&boundary,hull,11);

    PointF left[] = {up(-21,2),up(-19,-17),up(-13,-27),up(-18,-51),
                     up(-5,-59),up(1,-48),up(-6,-35),up(0,-12),up(-8,4)};
    PointF mid[] = {up(-8,4),up(0,-12),up(-6,-35),up(1,-48),up(5,-77),
                    up(18,-62),up(7,-45),up(8,-23),up(4,-9),up(9,5)};
    PointF tip[] = {up(-4,-60),up(5,-77),up(18,-62),up(2,-57)};
    SolidBrush slate(ink(50,48,59,hullAlpha));
    SolidBrush glass(ink(35,33,43,hullAlpha));
    SolidBrush glint(ink(95,82,90,hullAlpha * .86f));
    g.FillPolygon(&slate,left,9);
    g.FillPolygon(&glass,mid,10);
    g.FillPolygon(&glint,tip,4);

    Pen veinShadow(ink(74,15,23,hullAlpha), 5.5f*z);
    Pen vein(ink(213,36,26,hullAlpha * (.55f + .42f*hot)), 1.65f*z);
    PointF crack[] = {up(8,-65),up(4,-53),up(8,-43),up(0,-32),up(5,-18),up(0,-7)};
    g.DrawLines(&veinShadow,crack,6);
    g.DrawLines(&vein,crack,6);
    PointF smallCut[] = {up(-13,-49),up(-8,-37),up(-12,-23),up(-7,-16)};
    Pen notch(ink(172,48,35,hullAlpha * (.43f + .44f*hot)), 1.1f*z);
    g.DrawLines(&notch,smallCut,4);
    g.DrawLine(&notch, up(7,-28), up(16,-18));
    for (int i = 0; i < 3; ++i) {
        const float y = -16.f - 7.f * i;
        PointF runic[] = {up(-11,y),up(-7,y-4.f),up(-4,y-1.f),up(-8,y+2.f)};
        g.DrawLines(&notch,runic,4);
    }

    if (hot > .05f) {
        const float s = (3.f + 4.f*hot)*z;
        const auto p = up(0,-demonSpire::apex);
        PointF aperture[] = {{p.X,p.Y-s*1.65f},{p.X+s,p.Y+.5f*s},
                             {p.X,p.Y+s*1.2f},{p.X-s,p.Y+.5f*s}};
        SolidBrush halo(ink(112,18,20,.85f*hot*hullAlpha));
        Pen beam(ink(247,57,33,hot*hullAlpha),1.9f*z);
        g.FillPolygon(&halo,aperture,4);
        g.DrawPolygon(&beam,aperture,4);
    }

    if (a < .49f) for (int i = 0; i < 10; ++i) {
        const float t = sat((a - .045f * static_cast<float>(i % 4)) / .45f);
        const float opacity = 4.f * t * (1.f-t) * .75f;
        const float dir = i % 2 == 0 ? -1.f : 1.f;
        const float x = dir * (10.f + 7.f * (i%4) + t*(9.f+2.f*i));
        const float y = -(10.f + (11.f+6.f*i)*t) * (1.f - .36f*t);
        PointF chip[] = {pad(x-2.5f,y+2),pad(x+dir*1.5f,y-4),pad(x+3,y+2)};
        SolidBrush fleck(ink(141,42,33,opacity*vanish));
        g.FillPolygon(&fleck,chip,3);
    }
}

inline void foreground(Graphics& g, const demonSpire::Spire& spire) {
    const float z = spire.scale;
    if (spire.age > .035f && spire.age < .24f) {
        const float t = sat((spire.age - .035f) / .205f);
        const float a = 4.f * t * (1.f-t);
        const auto along = [&](float f) {
            return spire.castFrom + (spire.foot - spire.castFrom) * f -
                   Vec2{0.f, std::sin(f*pi)*18.f*z};
        };
        const std::array<Vec2,3> knots{{along(std::max(0.f,t-.35f)),
                                       along(std::max(0.f,t-.17f)), along(t)}};
        PointF p[3];
        for (std::size_t i=0;i<knots.size();++i) p[i]={knots[i].x,knots[i].y};
        Pen dark(ink(47,9,20,a),3.2f*z);
        Pen edge(ink(232,47,30,a),1.6f*z);
        g.DrawLines(&dark,p,3);
        g.DrawLines(&edge,p,3);
    }
    if (spire.bolt) {
        const auto& bolt = *spire.bolt;
        const float elapsed = demonSpire::boltLifetime - bolt.left;
        const float tailLength = 30.f * curve(elapsed / .042f);
        const Vec2 perp{-bolt.direction.y,bolt.direction.x};
        const auto p = [&](float x, float y) {
            const Vec2 q = bolt.position + (bolt.direction*x + perp*y)*z;
            return PointF(q.x,q.y);
        };
        PointF shaft[] = {p(9,0),p(2,-4),p(-tailLength,-1.1f),p(-9,0),p(-tailLength,1.5f),p(1,4)};
        PointF glow[] = {p(9,0),p(-4,-1.8f),p(-tailLength*.70f,0),p(-3,1.65f)};
        SolidBrush shade(ink(44,6,13,.94f)), hot(ink(239,45,25,.96f));
        Pen trace(ink(181,48,35,.78f),1.f*z);
        g.FillPolygon(&shade,shaft,6);
        g.DrawPolygon(&trace,shaft,6);
        g.FillPolygon(&hot,glow,4);
        Pen tip(ink(255,141,96,.94f),1.15f*z);
        g.DrawLine(&tip,p(-6,0),p(8,0));
    }
    if (spire.impactLeft <= 0.f) return;
    const float t = 1.f - sat(spire.impactLeft/demonSpire::impactLife);
    const float a = 1.f - curve(t);
    const auto axis = spire.impactDirection;
    const Vec2 perp{-axis.y,axis.x};
    for (int i = -2; i <= 2; ++i) {
        const auto v = (axis * (11.f + 17.f*t) + perp*(static_cast<float>(i)*(5.f+9.f*t))) * z;
        const Vec2 tip = spire.impact + v;
        const Vec2 tail = spire.impact + v*(.30f+.48f*t);
        const Vec2 flare = tail + perp * (2.f * z * (i%2 == 0 ? -1.f : 1.f));
        PointF shard[] = {{tail.x,tail.y},{flare.x,flare.y},{tip.x,tip.y}};
        SolidBrush ember(ink(237,53,30,a*.95f));
        Pen dark(ink(63,10,17,a*.86f),1.05f*z);
        g.DrawPolygon(&dark,shard,3);
        g.FillPolygon(&ember,shard,3);
    }
}

}  // namespace dt::win::spireArt
