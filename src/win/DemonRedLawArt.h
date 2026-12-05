#pragma once
#include "core/World.h"
#include "Sprites.h"
#include <algorithm>
#include <cmath>
#include <iterator>

namespace dt::win::redLawArt {
#include "DemonRedLawFrames.inl"

// Blend the already-premultiplied sprite directly into the same Windows render
// surface used by the game. No intermediate full-frame bitmap or GDI+ scaling.
inline bool fastDraw(Gdiplus::Graphics& g, const Gdiplus::RectF& rect,
                     const PreparedFxFrame& frame, std::uint32_t* surface, int width, int height,
                     bool flip=false,bool* synced=nullptr) {
    using namespace Gdiplus;
    if (!surface || frame.pargb.empty() || width<=0 || height<=0) return false;
    Gdiplus::PointF p[]={{rect.X,rect.Y},{rect.GetRight(),rect.GetBottom()}};
    if (g.TransformPoints(CoordinateSpaceDevice,CoordinateSpaceWorld,p,2)!=Ok ||
        p[1].X<=p[0].X || p[1].Y<=p[0].Y) return false;
    int left=std::clamp(static_cast<int>(std::ceil(p[0].X-.5f)),0,width);
    int top=std::clamp(static_cast<int>(std::ceil(p[0].Y-.5f)),0,height);
    int right=std::clamp(static_cast<int>(std::ceil(p[1].X-.5f)),0,width);
    int bottom=std::clamp(static_cast<int>(std::ceil(p[1].Y-.5f)),0,height);
    if (left>=right || top>=bottom) return true;
    const float dx = frame.w/(p[1].X-p[0].X), dy = frame.h/(p[1].Y-p[0].Y);
    static thread_local std::vector<int> xs;
    xs.resize(static_cast<std::size_t>(right-left));
    for (int x=left;x<right;++x) {
        const int source=std::clamp(static_cast<int>((x+.5f-p[0].X)*dx),0,frame.w-1);
        xs[static_cast<std::size_t>(x-left)]=flip?frame.w-1-source:source;
    }
    if (!synced || !*synced) g.Flush(FlushIntentionSync);
    if (synced) *synced=true;
    constexpr std::uint32_t lo=0x00ff00ffu, round=0x00800080u;
    for (int y=top;y<bottom;++y) {
        auto* dst=surface+static_cast<std::size_t>(y)*width+left;
        const int sy=std::clamp(static_cast<int>((y+.5f-p[0].Y)*dy),0,frame.h-1);
        const auto* source=frame.pargb.data()+static_cast<std::size_t>(sy)*frame.w;
        for (std::size_t x=0;x<xs.size();++x) {
            const std::uint32_t s=source[xs[x]];
            const std::uint32_t a=s>>24u;
            if (!a) continue;
            if (a==255u) { dst[x]=s; continue; }
            const std::uint32_t d=dst[x], inv=255u-a;
            const std::uint32_t rb=((((d&lo)*inv+round)>>8u)&lo)+(s&lo);
            const std::uint32_t ag=((((((d>>8u)&lo)*inv+round)>>8u)&lo)+((s>>8u)&lo))<<8u;
            dst[x]=rb|ag;
        }
    }
    return true;
}
inline Gdiplus::RectF draw(Gdiplus::Graphics& g, const DragonActor& d, const Sprites& sprites, bool fg,
                         std::uint32_t* surface=nullptr, int width=0, int height=0) {
    using namespace Gdiplus;
    if (!d.skillCast || !d.skillCast->redLaw) return {};
    const auto& c = *d.skillCast;
    const auto& m = *c.redLaw;
    // The body-attached stones replace the baked stones during the initial flight.
    if (c.elapsed + .000001f < abyss::runeHandoff && sprites.fxSheet("demon", "runestones").bmp) return {};
    const auto index = std::clamp(static_cast<int>(c.elapsed * 20.f + .00001f), 0, 87);
    const Cell& frame = fg ? front[index] : rear[index];
    const float xScale = m.radius / (390.f * .60f);
    const float yScale = m.radius * abyss::depth / (101.4f * (326.f / 544.f));
    const float ox = 480.f * .60f, oy = 358.f * (326.f / 544.f);
    if (frame.page < 0) return {};
    const auto* track = sprites.fxTrack(fg ? "demon_red_law_front" : "demon_red_law_rear");
    const auto* prepared = track ? &(*track)[static_cast<std::size_t>(index)] : nullptr;
    if (prepared && prepared->bitmap) {
        const Gdiplus::RectF rect(m.center.x + (frame.x-ox)*xScale, m.center.y + (frame.y-oy)*yScale,
                         frame.w*xScale, frame.h*yScale);
        if (g.IsVisible(rect) && !fastDraw(g,rect,*prepared,surface,width,height)) {
            const auto previousInterpolation = g.GetInterpolationMode();
            if (previousInterpolation != InterpolationModeBilinear) g.SetInterpolationMode(InterpolationModeBilinear);
            g.DrawImage(prepared->bitmap.get(), rect, 0.f, 0.f, static_cast<float>(frame.w), static_cast<float>(frame.h), UnitPixel);
            if (previousInterpolation != InterpolationModeBilinear) g.SetInterpolationMode(previousInterpolation);
        }
        return rect;
    }
    if (fg) return {};
    const float ry = m.radius * abyss::depth;
    const Gdiplus::RectF bounds(m.center.x-m.radius, m.center.y-ry, m.radius*2.f, ry*2.f);
    Pen fallback(Color(210,217,43,32), 2.f);
    if (g.IsVisible(bounds)) g.DrawEllipse(&fallback,bounds);
    return bounds;
}
}
