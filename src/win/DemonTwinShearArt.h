#pragma once

#include "core/DemonTwinShear.h"
#include "core/World.h"

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace dt::win::twinShearArt {
inline void draw(Gdiplus::Graphics& g, const TwinShearZone& s, bool front) {
    using namespace Gdiplus;
    const float time = s.elapsed, span = s.span;
    const float x = s.center.x, y = s.center.y, depth = span * demonTwinShear::depthRatio;
    const float px = std::max(.55f, span / 132.f);
    const float open = demonTwinShear::ease(time / demonTwinShear::openTime);
    const float fold = 1.f - demonTwinShear::ease((time - demonTwinShear::meetTime) /
                                                 (demonTwinShear::duration - demonTwinShear::meetTime));
    const auto color = [](float a, int r, int gr, int b) {
        return Color(static_cast<BYTE>(std::clamp(a, 0.f, 255.f)), static_cast<BYTE>(r),
                     static_cast<BYTE>(gr), static_cast<BYTE>(b));
    };
    auto line = [&](float ax, float ay, float bx, float by, Color c, float width) {
        Pen pen(c, width * px);
        g.DrawLine(&pen, ax, ay, bx, by);
    };
    if (!front && open > .001f && fold > .001f) {
        // Sparse path rails describe the footprint, not a fixed harmful ground zone.
        for (int rail : {-1, 1}) {
            const float sy = y + static_cast<float>(rail) * depth;
            for (int mark = 0; mark < 5; ++mark) {
                const float lo = x + span * (-1.f + .4f * static_cast<float>(mark));
                const float hi = lo + span * .28f;
                line(lo, sy, hi, sy, color(105.f * open * fold, 139, 23, 18), 1.3f);
            }
        }
    }
    for (const int side : {-1, 1}) {
        const float sign = static_cast<float>(side);
        const float gateX = x + sign * span;
        const float start = demonTwinShear::start(side, s.facingLeft);
        const float end = start + demonTwinShear::travel;
        const float gAlpha = open * (1.f - .92f * demonTwinShear::ease((time - start) / .36f)) * fold;
        if (!front && gAlpha > .004f) {
            // Tall, angular apertures. A narrow scarlet lip frames a deep blood-red center.
            const float h = span * (.68f + .16f * open);
            const float top = y - h, mid = y - h * .52f, w = span * (.036f + .085f * open);
            const std::array<PointF, 7> gate{{{gateX, top}, {gateX + .74f * w, top + h * .18f},
                {gateX + w, mid + h * .06f}, {gateX + .33f * w, y - h * .10f}, {gateX - .19f * w, y + h * .09f},
                {gateX - .66f * w, mid + h * .14f}, {gateX - .78f * w, mid - h * .13f}}};
            SolidBrush shadow(color(222.f * gAlpha, 21, 13, 18));
            g.FillPolygon(&shadow, gate.data(), static_cast<INT>(gate.size()));
            GraphicsPath fissure;
            fissure.AddBezier(gateX, top + .07f * h, gateX + w * .72f, top + .33f * h,
                              gateX + w * .71f, mid + .16f * h, gateX - w * .15f, y - .04f * h);
            fissure.AddBezier(gateX - w * .15f, y - .04f * h, gateX - w * .42f, mid + .13f * h,
                              gateX - w * .21f, top + .42f * h, gateX, top + .07f * h);
            SolidBrush red(color(202.f * gAlpha, 140, 20, 15));
            g.FillPath(&red, &fissure);
            Pen glow(color(88.f * gAlpha, 246, 40, 24), 5.7f * px);
            Pen crest(color(240.f * gAlpha, 239, 39, 26), 1.8f * px);
            g.DrawPath(&glow, &fissure);
            g.DrawPath(&crest, &fissure);
            for (int k = 0; k < 5; ++k) {
                const float n = static_cast<float>(k);
                const float f = std::fmod(time * (.35f + .05f * n) + n * .37f, 1.f);
                const float bend = std::sin(n * 2.1f + 10.f * time);
                line(gateX + w * .85f * bend, top + f * h, gateX + w * 1.40f * bend - sign * 3.f * px,
                     top + (f + .06f) * h, color(138.f * gAlpha, 216, 38, 26), 1.2f);
            }
        }
        if (time < start || time >= end) continue;
        const float progress = std::clamp((time - start) / demonTwinShear::travel, 0.f, 1.f);
        const float wallX = x + demonTwinShear::offset(time, span, side, s.facingLeft);
        const float h = span * (.74f + .12f * std::sin(progress * 3.141593f));
        const float edgeWidth = span * demonTwinShear::halfWidthRatio;
        if (!front) {
            const std::array<PointF, 4> foot{{{wallX - edgeWidth, y - depth}, {wallX + edgeWidth, y - depth},
                {wallX + edgeWidth, y + depth}, {wallX - edgeWidth, y + depth}}};
            SolidBrush footGlow(color(96.f, 183, 23, 17));
            g.FillPolygon(&footGlow, foot.data(), static_cast<INT>(foot.size()));
            line(wallX, y - depth, wallX, y + depth, color(228.f, 245, 44, 25), 2.1f);
            // The scarlet membrane bends back into its own wake; its leading floor edge is exact.
            const float crest = span * (.28f + .055f * std::sin(progress * 3.141593f));
            const std::array<PointF, 7> veil{{{wallX, y - depth},
                {wallX + sign * crest * .23f, y - depth - h * .53f},
                {wallX + sign * crest * .73f, y - depth - h * .66f},
                {wallX + sign * crest, y - h * .91f},
                {wallX + sign * crest * .64f, y - h * .37f},
                {wallX + sign * crest * .39f, y + depth - h * .61f}, {wallX, y + depth}}};
            const std::array<Color, 5> shades{{color(205.f, 21, 11, 16), color(209.f, 95, 15, 16),
                color(220.f, 175, 23, 18), color(246.f, 237, 34, 21), color(31.f, 230, 32, 18)}};
            const std::array<REAL, 5> stops{{0.f, .36f, .61f, .85f, 1.f}};
            LinearGradientBrush surface(PointF{wallX + sign * crest, y - h}, PointF{wallX - sign * span * .045f, y - h},
                                        shades.front(), shades.back());
            surface.SetInterpolationColors(shades.data(), stops.data(), static_cast<INT>(shades.size()));
            g.FillPolygon(&surface, veil.data(), static_cast<INT>(veil.size()));
            Pen glow(color(85.f, 241, 40, 25), 6.2f * px);
            Pen edge(color(236.f, 246, 42, 26), 1.9f * px);
            g.DrawLines(&glow, veil.data(), 3);
            g.DrawLines(&edge, veil.data(), 3);
            // The foil has multiple unaligned folds, rather than one rigid red polygon.
            for (int foldIndex = 0; foldIndex < 3; ++foldIndex) {
                const float f = static_cast<float>(foldIndex);
                const float shift = std::sin(time * 17.f + f * 3.f) * .035f * crest;
                Pen crease(color(119.f - f * 21.f, 247, 48, 28), (1.35f - f * .18f) * px);
                g.DrawBezier(&crease, wallX + sign * crest * (.59f + f * .12f), y - h * (.94f - f * .14f),
                    wallX + sign * crest * (.44f + f * .10f), y - h * (.50f - f * .09f),
                    wallX + sign * crest * .24f + shift, y + depth - h * (.53f - f * .06f),
                    wallX + sign * (f * .052f) * crest, y + depth * (.86f - .19f * f));
            }
            // Long horizontal wakes make the inward movement visible at game scale.
            for (int trail = 0; trail < 8; ++trail) {
                const float n = static_cast<float>(trail);
                const float bend = std::sin(n * 1.8f + time * 14.f);
                const float vx = wallX + sign * span * (.023f + .118f * n / 7.f);
                const float vy = y - h * (.10f + .85f * n / 7.f) + 5.f * px * bend;
                const float tail = span * (.17f + .24f * std::fabs(bend)) * (.58f + .42f * progress);
                const float sx = vx + sign * tail;
                Pen smoke(color(80.f, 69, 20, 20), (4.1f - .25f * n) * px);
                Pen thread(color(54.f + 57.f * std::fabs(bend), 208, 32, 24), (1.25f + .085f * n) * px);
                g.DrawBezier(&smoke, sx, vy + 8.f * px, vx + sign * tail * .54f, vy - 2.f * px,
                             vx + sign * tail * .15f, vy - 5.f * px, vx, vy);
                g.DrawBezier(&thread, sx, vy + 8.f * px, vx + sign * tail * .54f, vy - 2.f * px,
                             vx + sign * tail * .15f, vy - 5.f * px, vx, vy);
            }
        } else {
            line(wallX + sign * span * .11f, y + depth - h * .66f, wallX, y + depth,
                 color(198.f, 252, 53, 31), 1.8f);
            for (int k = 0; k < 7; ++k) {
                const float n = static_cast<float>(k);
                const float f = std::fmod(time * (3.7f + .09f * n) + n * .61f, 1.f);
                const float sy = y + depth * (.18f + .82f * std::cos(n * 1.6f)) - f * h * .15f;
                const float ax = wallX + sign * (f * span * .27f + 4.f * px);
                line(ax, sy, ax + sign * (4.f + 8.f * f) * px, sy - 2.7f * px,
                     color(162.f * (1.f - f), 248, 54, 33), 1.05f);
            }
        }
    }
    if (front && time >= demonTwinShear::meetTime && fold > .001f) {
        // The V-fold only stitches shut: no flash or additional impact.
        const float h = span * .70f * fold;
        const float seam = span * .15f * (1.f - fold);
        line(x + seam, y - h - .35f * depth, x, y + .45f * depth,
             color(221.f * fold, 245, 46, 27), 1.5f);
        line(x - seam, y - h - .35f * depth, x, y + .45f * depth,
             color(150.f * fold, 208, 28, 19), 1.1f);
    }
    if (front && time > 0.f && time < demonTwinShear::openTime + .05f) {
        const float t = time / (demonTwinShear::openTime + .05f), dir = s.facingLeft ? -1.f : 1.f;
        const float ax = s.caster.x + dir * (21.f + 7.f * t) * px, ay = s.caster.y - (11.f + 7.f * t) * px;
        const float a = 187.f * std::sin(t * 3.141593f);
        line(ax, ay, ax + dir * 17.f * px, ay - 7.f * px, color(a, 230, 39, 24), 1.6f);
        line(ax + dir * 6.f * px, ay + 6.f * px, ax + dir * 19.f * px, ay + 3.f * px,
             color(a * .72f, 199, 32, 21), 1.3f);
    }
}
}  // namespace dt::win::twinShearArt
