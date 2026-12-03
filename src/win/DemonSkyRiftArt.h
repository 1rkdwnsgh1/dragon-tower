#pragma once

#include "core/DemonSkyRift.h"
#include "core/World.h"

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

inline void draw(Gdiplus::Graphics& g, const SkyRiftZone& zone, bool front) {
    using namespace Gdiplus;
    const float t = zone.elapsed, remaining = zone.duration - t;
    const float open = ease(t / demonSkyRift::openTime);
    const float close = ease(remaining / demonSkyRift::closeTime);
    const float gate = open * close;
    if (gate <= .0001f) return;
    const float activeEnd = zone.duration - demonSkyRift::closeTime;
    const float stream = ease((t - .19f) / .27f) * ease((remaining - .02f) / .28f);
    const float sincePulse = t >= demonSkyRift::firstPulse && t < activeEnd
        ? std::fmod(t - demonSkyRift::firstPulse, demonSkyRift::interval) : demonSkyRift::interval;
    const float strike = ease(1.f - sincePulse / .12f);
    const float r = zone.radius, ry = r * demonSkyRift::depthRatio;
    const float x = zone.center.x, floor = zone.center.y, sky = floor - r * demonSkyRift::heightPerRadius;
    const float stroke = std::max(.7f, r / 76.f);
    const float rxSky = r * (.34f + .66f * gate), rySky = r * (.15f + .15f * gate);
    const auto tint = [](float a, int red, int green, int blue) {
        return Color(static_cast<BYTE>(std::clamp(a, 0.f, 255.f)), static_cast<BYTE>(red),
                     static_cast<BYTE>(green), static_cast<BYTE>(blue));
    };
    auto ellipse = [&](float cy, float rx, float dy, Color col) {
        SolidBrush brush(col);
        g.FillEllipse(&brush, x - rx, cy - dy, 2.f * rx, 2.f * dy);
    };
    auto segment = [&](float ax, float ay, float bx, float by, float px, Color col) {
        Pen pen(col, px * stroke);
        g.DrawLine(&pen, ax, ay, bx, by);
    };

    if (!front) {
        // The lit edge is the same ellipse that is used by the damage test.
        ellipse(floor, r, ry, tint(86.f * gate, 17, 12, 15));
        ellipse(floor, r * .98f, ry * .98f, tint((24.f + strike * 60.f) * gate, 114, 18, 15));
        for (int i = 0; i < 6; ++i) {
            Pen rim(tint((95.f + 84.f * strike) * gate, 210, 41, 29), 1.7f * stroke);
            g.DrawArc(&rim, x - r, floor - ry, 2.f * r, 2.f * ry,
                      60.f * static_cast<float>(i) + 7.f * std::sin(2.f * t + static_cast<float>(i)), 43.f);
        }
        ellipse(sky, rxSky * 1.15f, rySky * 1.4f, tint(33.f * gate, 111, 15, 14));
        ellipse(sky, rxSky * 1.02f, rySky * 1.04f, tint(194.f * gate, 20, 13, 17));
        ellipse(sky, rxSky * .84f, rySky * .76f, tint(226.f * gate, 136, 20, 16));
        ellipse(sky + 2.f * stroke, rxSky * .69f, rySky * .59f, tint(227.f * gate, 54, 11, 14));
        ellipse(sky + 4.f * stroke, rxSky * .47f, rySky * .44f, tint(205.f * gate, 113, 16, 14));

        if (stream > .001f) {
            // Organic broad rear fall. The front pass adds downward filaments without hiding enemies.
            const float tip = sky + (floor - sky) * ease((t - .19f) / .30f);
            const float h = tip - sky;
            std::array<PointF, 14> fall{};
            for (int i = 0; i < 7; ++i) {
                const float v = static_cast<float>(i) / 6.f;
                const float width = r * (.35f - .16f * v + .06f * strike * v);
                const float twist = std::sin(10.f * v - 8.f * t) * r * .05f * v;
                fall[static_cast<size_t>(i)] = {x + twist - width, sky + h * v};
                fall[static_cast<size_t>(13 - i)] = {x + twist + width * .86f, sky + h * v};
            }
            SolidBrush shadow(tint(144.f * stream, 23, 12, 14));
            g.FillPolygon(&shadow, fall.data(), static_cast<INT>(fall.size()));
            // A bright, tapered scarlet core passes behind enemies. The two dark
            // margins preserve the image's sense of depth rather than becoming pink or white.
            std::array<PointF, 14> core{};
            for (int i = 0; i < 7; ++i) {
                const float v = static_cast<float>(i) / 6.f;
                const float width = r * (.22f - .115f * v + .085f * strike * v);
                const float bend = std::sin(v * 13.f - t * 9.f) * r * (.022f + .033f * v);
                core[static_cast<size_t>(i)] = {x + bend - width, sky + h * v};
                core[static_cast<size_t>(13 - i)] = {x + bend + width * .78f, sky + h * v};
            }
            const std::array<Color, 5> tone{{tint(2.f * stream, 96, 14, 17), tint(91.f * stream, 177, 26, 19),
                tint((156.f + 64.f * strike) * stream, 242, 41, 23), tint(116.f * stream, 151, 22, 19),
                tint(3.f * stream, 100, 14, 16)}};
            const std::array<REAL, 5> stops{{0.f, .24f, .47f, .68f, 1.f}};
            LinearGradientBrush heat(PointF{x - .29f * r, sky}, PointF{x + .27f * r, sky},
                                     tone.front(), tone.back());
            heat.SetInterpolationColors(tone.data(), stops.data(), static_cast<INT>(tone.size()));
            g.FillPolygon(&heat, core.data(), static_cast<INT>(core.size()));
            for (int k = 0; k < 7; ++k) {
                const float u = static_cast<float>(k) - 3.f;
                const float sway = std::sin(t * (4.f + .2f * u) + u * 1.7f);
                const float start = x + r * (.088f * u + .035f * sway);
                const float mid = x + r * (.075f * u - .06f * sway);
                const float bottom = x + r * (.052f * u + .04f * sway);
                Pen dark(tint((35.f + 30.f * (1.f - std::fabs(u / 4.f))) * stream,
                              (k % 3 == 0) ? 82 : 161, 17, 14), (4.f + std::fabs(u)) * stroke);
                g.DrawBezier(&dark, start, sky, start - sway * r * .08f, sky + h * .26f,
                             mid, sky + h * .68f, bottom, tip);
            }
        }

        // Broken, asymmetric contours scroll across the red aperture; no whole-screen flash.
        for (int ring = 0; ring < 3; ++ring) {
            const float layer = static_cast<float>(ring), rr = .68f + layer * .18f;
            Pen glow(tint((116.f + layer * 16.f) * gate, 199, 37, 24), (3.1f - .45f * layer) * stroke);
            Pen crest(tint((235.f - layer * 30.f) * gate, 240, 40, 28), (1.45f - .13f * layer) * stroke);
            for (int cut = 0; cut < 3; ++cut) {
                std::array<PointF, 12> path{};
                for (size_t i = 0; i < path.size(); ++i) {
                    const float a = 2.f * pi * static_cast<float>(cut) / 3.f + .39f * layer +
                                    t * (.73f - layer * .46f) + 1.83f * static_cast<float>(i) / 11.f;
                    const float jitter = 1.f + .039f * std::sin(15.f * a - 2.f * t) +
                                         .027f * std::sin(29.f * a + 4.f * t);
                    path[i] = {x + rxSky * rr * std::cos(a) * jitter,
                               sky + rySky * rr * std::sin(a) * jitter};
                }
                g.DrawLines(&glow, path.data(), static_cast<INT>(path.size()));
                g.DrawLines(&crest, path.data(), static_cast<INT>(path.size()));
                if (ring != 2 && cut != 1) {
                    Pen flare(tint((211.f + 34.f * strike) * gate, 255, 59, 29),
                              (1.18f - .20f * layer) * stroke);
                    const size_t start = (static_cast<size_t>(t * (15.f + layer)) +
                        static_cast<size_t>(cut * 3 + ring)) % 8;
                    g.DrawLines(&flare, path.data() + start, 4);
                }
            }
        }
        return;
    }

    if (stream <= .001f) return;
    const float depth = (floor - sky) * ease((t - .19f) / .30f);
    for (int i = 0; i < 14; ++i) {
        const float n = static_cast<float>(i);
        const float q = std::fmod(t * (1.8f + .065f * n) + n * .618f, 1.f);
        const float phase = std::sin(n * 2.4f + t * 5.f);
        const float vx = x + r * (.029f * (n - 6.5f) + .035f * phase) * (1.f - .31f * q);
        const float height = (.034f + .10f * (1.f - std::fabs(phase))) * depth;
        const float by = sky + depth * q;
        const float tail = std::max(sky, by - height);
        segment(vx - phase * r * .026f, tail, vx, by, 1.3f + .45f * std::fabs(phase),
                tint((124.f + 83.f * strike) * stream * std::sin(q * pi), 249, 56, 30));
    }
    if (depth < floor - sky - .1f) return;
    const float ember = stream * (.39f + .61f * strike);
    ellipse(floor, r * (.29f + .16f * strike), ry * (.25f + .10f * strike), tint(118.f * ember, 161, 29, 22));
    for (int i = 0; i < 10; ++i) {
        const float n = static_cast<float>(i);
        const float q = std::fmod(t * (1.8f + .079f * n) + n * .618f, 1.f);
        const float ang = n * 2.399963f;
        const float vx = std::cos(ang) * r * (.17f + .65f * q), vy = std::sin(ang) * ry * q;
        const float leap = r * .19f * std::sin(q * pi);
        segment(x + .82f * vx, floor + vy - .65f * leap, x + vx, floor + vy - leap,
                1.25f, tint(169.f * ember * (1.f - q), 244, 54, 31));
    }
    Pen lip(tint((183.f + 46.f * strike) * gate, 255, 55, 32), 1.8f * stroke);
    g.DrawArc(&lip, x - .81f * rxSky, sky - .71f * rySky, 1.62f * rxSky, 1.42f * rySky, 12.f, 152.f);
}
}  // namespace dt::win::skyRiftArt
