#pragma once

#include "core/World.h"
#include "Sprites.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace dt::win::spireArt {
using namespace Gdiplus;
inline constexpr std::array<const char*, 12> assets = {
    "tower", "ground", "fissure", "fragment-a", "fragment-b", "fragment-c", "soot",
    "laser", "aperture", "contact", "mark", "rupture"
};
// These are oversampled game-size sources, never replacements for the authored images.
inline constexpr std::array<std::array<int,2>, assets.size()> mipSizes{{
    {{112,164}}, {{204,64}}, {{204,60}}, {{48,48}}, {{48,48}}, {{48,48}},
    {{128,56}}, {{512,28}}, {{64,56}}, {{64,48}}, {{64,64}}, {{144,136}}
}};
inline float sat(float x) { return std::clamp(x, 0.f, 1.f); }
inline float curve(float x) { x = sat(x); return x * x * (3.f - 2.f * x); }
inline float fade(float t, float start, float span) { return 1.f - curve((t - start) / span); }
inline constexpr float pi = 3.14159265f;

template<typename Fn>
inline void each(const World& world, const Fn& fn) {
    if (world.dragon().demonSpire) fn(*world.dragon().demonSpire);
    for (const auto& member : world.party())
        if (member.actor.demonSpire) fn(*member.actor.demonSpire);
}

inline void paint(Graphics& g, const Sprites& sprites, const char* asset, Vec2 center,
                  float w, float h, float alpha = 1.f, float angle = 0.f) {
    if (alpha <= .004f || w <= .02f || h <= .02f) return;
    const std::string key=std::string("demon_spire_")+asset;
    Bitmap* bmp=sprites.get(key);
    if (!bmp) return;
    // Full-size source remains available for zoomed previews/high-DPI. Using device
    // bounds avoids upsampling the small source on uncommon transforms.
    if (Bitmap* mip=sprites.get(key+"_mip")) {
        PointF device[]={{0,0},{w,0},{0,h}};
        if (g.TransformPoints(CoordinateSpaceDevice,CoordinateSpaceWorld,device,3)==Ok) {
            const float dw=std::hypot(device[1].X-device[0].X,device[1].Y-device[0].Y);
            const float dh=std::hypot(device[2].X-device[0].X,device[2].Y-device[0].Y);
            if (dw*1.38f <= mip->GetWidth() && dh*1.38f <= mip->GetHeight()) bmp=mip;
        }
    }
    // The laser itself is always 97% opaque; this factor is baked into both sources.
    if (asset==assets[7]) alpha=1.f;
    const auto state = g.Save();
    g.TranslateTransform(center.x, center.y);
    if (angle != 0.f) g.RotateTransform(angle * (180.f / pi));
    ColorMatrix tint = {{{1,0,0,0,0}, {0,1,0,0,0}, {0,0,1,0,0}, {0,0,0,sat(alpha),0}, {0,0,0,0,1}}};
    ImageAttributes attrs;
    if (alpha<.999f) attrs.SetColorMatrix(&tint);
    attrs.SetWrapMode(WrapModeTileFlipXY);
    g.DrawImage(bmp, Gdiplus::RectF(-w*.5f, -h*.5f, w, h), 0.f, 0.f,
                static_cast<float>(bmp->GetWidth()), static_cast<float>(bmp->GetHeight()), UnitPixel, &attrs);
    g.Restore(state);
}

inline void structure(Graphics& g, const demonSpire::Spire& spire, const Sprites& sprites) {
    const float t = spire.age, z = spire.scale;
    const float live = fade(t, spire.expiresAt-.37f, .37f);
    const auto place = [&](float x, float y) { return spire.foot + Vec2{x*z, y*z}; };
    const float settle = (t - .22f) / .085f;
    const float jolt = std::exp(-settle * settle);
    paint(g, sprites, "ground", place(0.f, 2.f + jolt*1.8f), 102.f*z, 32.f*z, live*curve((t-.045f)/.11f));
    const float spread = curve((t-.023f)/.155f);
    if (spread > 0.f && t < .80f) {
        const auto state = g.Save();
        g.SetClip(Gdiplus::RectF(spire.foot.x - 54.f*z*spread, spire.foot.y - 24.f*z,
                        108.f*z*spread, 48.f*z), CombineModeIntersect);
        paint(g, sprites, "fissure", place(0.f, 2.f), 102.f*z, 30.f*z, fade(t,.25f,.55f));
        g.Restore(state);
    }
    for (int i = 0; i < 3; ++i) {
        const float dt = t - (.188f + i*.045f);
        if (dt <= 0.f || dt >= .49f) continue;
        const float side = i == 1 ? -1.f : 1.f;
        paint(g, sprites, "soot", place(side*(25.f + 60.f*dt), -2.f - 19.f*dt),
              (24.f + 50.f*dt)*z, (9.f + 24.f*dt)*z, .62f*curve(dt/.07f)*fade(dt,.13f,.36f), -side*.13f);
    }
    const float rise = curve((t-.153f)/.168f);
    if (rise <= 0.f) return;
    const float bump = t > .285f ? 4.2f * std::sin(pi * sat((t-.285f)/.13f)) : 0.f;
    const float shift = 90.f*(1.f-rise) - bump;
    const auto state = g.Save();
    g.SetClip(Gdiplus::RectF(spire.foot.x - 38.f*z, spire.foot.y - 95.f*z,
                    76.f*z, 99.f*z), CombineModeIntersect);
    paint(g, sprites, "tower", place(0.f, -38.f + shift), 54.3f*z, 83.f*z, live);
    g.Restore(state);
}

inline void foreground(Graphics& g, const demonSpire::Spire& spire, const Sprites& sprites) {
    const float t = spire.age, z = spire.scale;
    for (int i = 0; i < 10 && t < .74f; ++i) {
        const float dt = t - (.168f + (i%5)*.017f);
        if (dt <= 0.f || dt > .53f) continue;
        const float side = (i%2 == 0) ? -1.f : 1.f;
        const float dx = side*(12.f + 3.1f*i + dt*(34.f + 5.f*i));
        const float dy = 3.f - (154.f + 9.f*i)*dt + 365.f*dt*dt;
        if (dy > 12.f) continue;
        const char* name = assets[3 + i%3];
        const float w = (5.4f + (i%4)*1.8f)*z;
        constexpr float heights[] = {.64f, .27f, .64f};
        paint(g, sprites, name, spire.foot + Vec2{dx*z,dy*z}, w, w*heights[i%3],
              curve(dt/.025f)*fade(dt,.26f,.21f), side*(.19f*i+dt*4.f));
    }

    const Vec2 from = spire.nozzle();
    const float grow = curve((t - spire.nextFire)/.055f);
    const float charge = curve((t-(spire.nextFire-.19f))/.19f)*fade(t,spire.nextFire+demonSpire::linkTime,.085f);
    if (charge > .004f) {
        const Vec2 aim = spire.links.empty() ? Vec2{1.f, 0.f} : spire.links.front().contact - from;
        paint(g, sprites, "aperture", from, (17.f+9.f*(1.f-grow))*z, 18.f*z, charge,
              std::atan2(aim.y,aim.x));
    }
    for (const auto& link : spire.links) {
        const Vec2 delta = link.contact - from;
        const float angle = std::atan2(delta.y, delta.x);
        const float thickness = (8.5f+1.3f*std::sin(t*32.f))*z;
        const Vec2 trail = from + delta*grow;
        paint(g, sprites, assets[7], (trail+from)*.5f, delta.length()*grow, thickness, .97f, angle);
        if (grow < .85f) continue;
        const float phase = std::fmod((t-spire.nextFire)*2.4f,1.f);
        paint(g, sprites, "contact", from+delta*phase, 11.f*z, 4.f*z, .54f*std::sin(pi*phase), angle);
        paint(g, sprites, "contact", link.contact, 15.f*z, 11.f*z, .84f, angle);
        paint(g, sprites, "mark", link.contact - Vec2{0.f, 11.f*z}, 17.f*z, 18.f*z,
              .85f*curve((t-spire.nextFire)/.17f));
    }
    const float age = t - spire.lastImpactAt;
    const float spread = curve(age/.31f);
    const float pulse = fade(age,.065f,.30f);
    for (Vec2 p : spire.impacts) {
        paint(g, sprites, "rupture", p, (26.f+44.f*spread)*z, (27.f+45.f*spread)*z, pulse, -.12f-.10f*spread);
        paint(g, sprites, "contact", p, (15.f+21.f*spread)*z, (10.f+9.f*spread)*z, .87f*pulse);
    }
}
}  // namespace dt::win::spireArt
