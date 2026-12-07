#pragma once

#include "core/DemonSkyRift.h"
#include "core/World.h"
#include "Sprites.h"
#include "DemonRedLawArt.h"

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace dt::win::skyRiftArt {
inline constexpr float pi = 3.141592654f;
inline float sat(float v) { return std::clamp(v, 0.f, 1.f); }
inline float ease(float v) { const float x = sat(v); return x * x * (3.f - 2.f * x); }

inline void castTell(Gdiplus::Graphics& g, const SkyRiftZone& zone) {
    using namespace Gdiplus;
    if (zone.elapsed <= 0.f || zone.elapsed >= demonSkyRift::openTime) return;
    const float u = zone.elapsed / demonSkyRift::openTime;
    const float alpha = std::sin(pi * u);
    const float s = zone.scale;
    const float direction = zone.casterLeft ? -1.f : 1.f;
    const float x = zone.caster.x + direction * (24.f + 16.f * u) * s;
    const float y = zone.caster.y - (16.f + 14.f * u) * s;
    for (int k = 0; k < 3; ++k) {
        const float n = static_cast<float>(k);
        const float rx = (5.f + 6.f * n + 4.f * u) * s;
        const float ry = rx * (.70f + .2f * u);
        Pen arc(Color(static_cast<BYTE>((137.f - 17.f * n) * alpha), 226, 35, 25),
                std::max(.8f, 1.35f * s));
        g.DrawArc(&arc, x - rx, y - ry, 2.f * rx, 2.f * ry, 130.f + n * 80.f + direction * u * 90.f, 88.f);
        const float q = (n - 1.f) * .69f;
        g.DrawLine(&arc, x + direction * 2.f * s, y + q * 5.f * s,
                   x + direction * (9.f + 13.f * u) * s, y + q * (8.f + 10.f * u) * s);
    }
}

struct Atlas {
    const char* key;
    int w, h, frames, columns;
};
inline constexpr Atlas atlases[] = {
    {"portal",264,90,106,9}, {"volume",164,256,17,6}, {"core",35,256,9,9},
    {"rays",176,256,100,9}, {"impact_far",196,43,21,7}, {"impact_near",196,43,14,7}
};
inline Gdiplus::RectF bounds(const SkyRiftZone& z) {
    const float s=z.radius/76.f, sky=z.center.y-z.radius*demonSkyRift::heightPerRadius;
    return {z.center.x-134.f*s,sky-47.f*s,268.f*s,z.center.y-sky+83.f*s};
}
inline int phase(float t,float period,int frames) {
    const float u=std::fmod(std::max(0.f,t),period)/period;
    return std::min(frames-1,static_cast<int>(u*frames));
}
inline void draw(Gdiplus::Graphics& g, const SkyRiftZone& zone, const Sprites& sprites,
                 std::uint32_t* surface, int pixelWidth, int pixelHeight) {
    using namespace Gdiplus;
    const float t=zone.elapsed, remaining=zone.duration-t;
    const float open=ease(t/demonSkyRift::openTime)*ease(remaining/demonSkyRift::closeTime);
    if (open<=.001f || !g.IsVisible(bounds(zone))) return;

    const float r=zone.radius, s=r/76.f, ry=r*demonSkyRift::depthRatio;
    const float x=zone.center.x, floor=zone.center.y, sky=floor-r*demonSkyRift::heightPerRadius;
    const Gdiplus::RectF area(x-r,floor-ry,2.f*r,2.f*ry);
    // Quiet outline of the real damage area. No per-tick flash or moving footprint.
    SolidBrush shadow(Color(static_cast<BYTE>(35.f*open),100,18,16));
    g.FillEllipse(&shadow,area);
    Pen rim(Color(static_cast<BYTE>(115.f*open),223,43,29),std::max(.7f,1.45f*s));
    for (int i=0;i<8;++i) g.DrawArc(&rim,area,45.f*i+4.f,35.f);

    const float tBeam=std::max(0.f,t-.29f);
    const float active=ease((t-.29f)/.16f)*ease((remaining-.13f)/.22f);
    const float reach=ease(tBeam/.21f), top=sky+r*demonSkyRift::beamTopOverlapPerRadius, height=floor-top;
    const auto old=g.GetInterpolationMode();
    if (old!=InterpolationModeBilinear) g.SetInterpolationMode(InterpolationModeBilinear);
    const auto layer=[&](int id,int i,float yy,float width,float length,float opacity,float visible=1.f) {
        if (opacity<.003f || length<=0.f || visible<=.001f) return false;
        const auto& atlas=atlases[id];
        const auto* track=sprites.fxTrack(std::string("demon_sky_rift_")+atlas.key);
        if (!track || track->size()!=static_cast<std::size_t>(atlas.frames)) return false;
        const auto& f=(*track)[static_cast<std::size_t>(std::clamp(i,0,atlas.frames-1))];
        if (!f.bitmap) return true;
        const float cut=std::clamp(atlas.h*visible-f.y,0.f,static_cast<float>(f.h));
        if (cut<=.001f) return true;
        const float sx=width/atlas.w, sy=length/atlas.h;
        const Gdiplus::RectF dest(x-width*.5f+f.x*sx,yy+f.y*sy,f.w*sx,cut*sy);
        if (!g.IsVisible(dest)) return true;
        if (opacity>=.999f && cut>=f.h-.001f &&
            redLawArt::fastDraw(g,dest,f,surface,pixelWidth,pixelHeight)) return true;
        ImageAttributes attrs;
        if (opacity<.999f) {
            const ColorMatrix alpha={{{1,0,0,0,0},{0,1,0,0,0},{0,0,1,0,0},
                                       {0,0,0,opacity,0},{0,0,0,0,1}}};
            attrs.SetColorMatrix(&alpha);
        }
        g.DrawImage(f.bitmap.get(),dest,0.f,0.f,static_cast<float>(f.w),cut,UnitPixel,
                    opacity<.999f ? &attrs : nullptr);
        return true;
    };
    if (active>.003f) {
        // Independently descending authored layers. Reveal by clipping so the images never stretch.
        const bool volume=layer(1,phase(tBeam,.68f,17),top,164.f*s,height,active,reach);
        layer(2,phase(tBeam,.36f,9),top,35.f*s,height,active,reach);
        layer(3,static_cast<int>(tBeam*25.f),top,176.f*s,height,active,reach);
        if (!volume) {
            SolidBrush beam(Color(static_cast<BYTE>(130.f*active),203,36,28));
            g.FillRectangle(&beam,x-16.f*s,top,32.f*s,height*reach);
        }
        // Two continuous ground waves, not an afterimage and not a damage marker.
        const float contact=active*ease((reach-.85f)/.15f);
        const float footAge=std::max(0.f,t-.48f);
        layer(4,phase(footAge,.84f,21),floor-24.f*s,192.f*s,34.f*s,contact);
        layer(5,phase(footAge,.53f,14),floor-13.f*s,142.f*s,24.f*s,contact);
    }
    const int gateFrame=std::clamp(static_cast<int>(t*25.f+.0001f),0,atlases[0].frames-1);
    if (!layer(0,gateFrame,sky-45.f*s,264.f*s,90.f*s,1.f)) {
        Pen seal(Color(static_cast<BYTE>(190.f*open),237,44,29),2.f*s);
        g.DrawEllipse(&seal,x-72.f*s,sky-12.f*s,144.f*s,24.f*s);
    }
    if (old!=InterpolationModeBilinear) g.SetInterpolationMode(old);
}
}  // namespace dt::win::skyRiftArt
