#pragma once
#include "core/World.h"
#include "Sprites.h"
#include <algorithm>
#include <cmath>
#include <iterator>

namespace dt::win::redLawArt {
#include "DemonRedLawFrames.inl"

inline Gdiplus::RectF draw(Gdiplus::Graphics& g, const DragonActor& d, const Sprites& sprites, bool fg) {
    using namespace Gdiplus;
    if (!d.skillCast || !d.skillCast->redLaw) return {};
    const auto& c = *d.skillCast;
    const auto& m = *c.redLaw;
    const auto index = std::clamp(static_cast<int>(c.elapsed * 20.f + .00001f), 0, 87);
    const Cell& frame = fg ? front[index] : rear[index];
    const float xScale = m.radius / (390.f * .60f);
    const float yScale = m.radius * abyss::depth / (101.4f * (326.f / 544.f));
    const float ox = 480.f * .60f, oy = 358.f * (326.f / 544.f);
    if (frame.page < 0) return {};
    const auto* track = sprites.fxTrack(fg ? "demon_red_law_front" : "demon_red_law_rear");
    auto* image = track ? (*track)[static_cast<std::size_t>(index)].bitmap.get() : nullptr;
    if (image) {
        const Gdiplus::RectF rect(m.center.x + (frame.x-ox)*xScale, m.center.y + (frame.y-oy)*yScale,
                         frame.w*xScale, frame.h*yScale);
        if (g.IsVisible(rect)) g.DrawImage(image, rect, 0.f, 0.f,
                         static_cast<float>(frame.w), static_cast<float>(frame.h), UnitPixel);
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
