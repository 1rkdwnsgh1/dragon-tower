#pragma once

#include "core/DemonBloodseal.h"
#include "Sprites.h"
#include "core/World.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <gdiplus.h>

namespace dt::win::bloodsealArt {
using namespace Gdiplus;

inline float sat(float t) { return std::clamp(t, 0.f, 1.f); }
inline float ease(float t) { t = sat(t); return t * t * (3.f - 2.f * t); }
inline Color ink(BYTE r, BYTE g, BYTE b, float a) {
    return Color(static_cast<BYTE>(255.f * sat(a)), r, g, b);
}
inline constexpr float pi = 3.14159265359f;
inline PointF polar(const DotZone& z, float radius, float deg) {
    const float angle = deg * (pi / 180.f);
    return {z.pos.x + z.radius * radius * std::cos(angle),
            z.pos.y + z.radius * demonBloodseal::depthRatio * radius * std::sin(angle)};
}

inline constexpr int floorWidth = 448, floorHeight = 144, floorFrames = 72, floorColumns = 8;
inline constexpr int floorFps = 30;
inline constexpr char floorTrack[] = "demon_bloodseal_floor";
inline bool drawFloor(Graphics& g, const DotZone& z, const Sprites& sprites) {
    const auto* track = sprites.fxTrack(floorTrack);
    if (!track || track->size() != floorFrames) return false;
    const float age = z.duration - z.remaining;
    const auto& f = (*track)[std::clamp(static_cast<int>(age * floorFps + .3f), 0, floorFrames - 1)];
    if (!f.bitmap) return true;
    // The painted rim, not the outer glow, matches the same ellipse used by damage.
    const float sx = z.radius / 200.f, sy = z.radius * demonBloodseal::depthRatio / 64.f;
    const Gdiplus::RectF dest(z.pos.x + (f.x - floorWidth * .5f) * sx,
                     z.pos.y + (f.y - floorHeight * .5f) * sy, f.w * sx, f.h * sy);
    if (!g.IsVisible(dest)) return true;
    const auto previous = g.GetInterpolationMode();
    if (previous != InterpolationModeBilinear) g.SetInterpolationMode(InterpolationModeBilinear);
    g.DrawImage(f.bitmap.get(), dest, 0.f, 0.f, static_cast<float>(f.w),
                static_cast<float>(f.h), UnitPixel);
    if (previous != InterpolationModeBilinear) g.SetInterpolationMode(previous);
    return true;
}

inline void ground(Graphics& g, const DotZone& z) {
    const auto& seal = *z.bloodseal;
    const float age = z.duration - z.remaining;
    const float rx = z.radius, ry = rx * demonBloodseal::depthRatio;
    const float scale = rx / 108.f;
    const float reveal = ease((age + .025f) / .37f);
    const float fade = ease(z.remaining / .24f);
    const float since = seal.nextPulse == 0 ? 1.f : std::max(0.f, age - demonBloodseal::pulses[seal.nextPulse - 1]);
    const float beat = 1.f - ease(since / .24f);
    const float charge = seal.nextPulse == demonBloodseal::pulses.size() ? 0.f
        : ease(1.f - (demonBloodseal::pulses[seal.nextPulse] - age) / .32f);
    const float alpha = fade * (.55f + reveal * .45f);
    const auto ellipse = [&](float s) { return Gdiplus::RectF(z.pos.x - rx * s, z.pos.y - ry * s,
                                                      2.f * rx * s, 2.f * ry * s); };

    // A low-opacity footprint, then the actual damage boundary; no solid red fill.
    SolidBrush footprint(ink(29, 12, 16, fade * reveal * .26f));
    g.FillEllipse(&footprint, ellipse(1.f));
    Pen limitDark(ink(25, 12, 17, fade * (.60f + .27f * reveal)), 3.2f * scale);
    Pen limitRed(ink(201, 47, 32, fade * (.37f + .27f * reveal + .32f * beat)), 1.2f * scale);
    g.DrawEllipse(&limitDark, ellipse(1.f));
    g.DrawEllipse(&limitRed, ellipse(1.f));

    constexpr std::array<float, 6> start{{8.f, 54.f, 119.f, 177.f, 235.f, 289.f}};
    constexpr std::array<float, 6> spans{{36.f, 45.f, 52.f, 36.f, 43.f, 65.f}};
    for (std::size_t i = 0; i < start.size(); ++i) {
        const float traced = ease((age - .033f * static_cast<float>(i)) / .25f);
        if (traced <= 0.f) continue;
        const float glow = alpha * traced * (.62f + .23f * charge + .15f * beat);
        Pen shadow(ink(42, 8, 15, glow), 5.0f * scale);
        Pen edge(ink(219, 42, 28, glow), 2.30f * scale);
        const float thick = i % 2 == 0 ? .92f : .90f;
        g.DrawArc(&shadow, ellipse(thick), start[i], spans[i] * traced);
        g.DrawArc(&edge, ellipse(thick), start[i], spans[i] * traced);
    }

    // Rectangular stamps and field lines replace the curved wind silhouette.
    constexpr std::array<float, 5> glyphLoc{{20.f, 103.f, 162.f, 223.f, 318.f}};
    for (std::size_t i = 0; i < glyphLoc.size(); ++i) {
        const float open = ease((age - .10f - .045f * static_cast<float>(i)) / .24f);
        if (open <= 0.f) continue;
        const float loc = glyphLoc[i];
        const PointF a = polar(z, .85f, loc - 8.f);
        const PointF b = polar(z, .60f, loc - 8.f);
        const PointF c = polar(z, .60f, loc + 8.f);
        const PointF d = polar(z, .85f, loc + 8.f);
        PointF path[] = {a, b, c, d};
        PointF slash[] = {polar(z, .80f, loc + 3.f), polar(z, .43f, loc - 4.f), polar(z, .64f, loc + 14.f)};
        Pen under(ink(35, 9, 17, alpha * open * .93f), 4.0f * scale);
        Pen glyph(ink(240, 52, 32, alpha * open * (.70f + .30f * beat)), 1.55f * scale);
        g.DrawLines(&under, path, 4);
        g.DrawLines(&under, slash, 3);
        g.DrawLines(&glyph, path, 4);
        g.DrawLines(&glyph, slash, 3);
    }

    if (reveal > 0.f) {
        PointF diamond[] = {polar(z,.36f, 0.f), polar(z,.50f,90.f), polar(z,.36f,180.f), polar(z,.50f,270.f)};
        Pen deep(ink(96, 24, 23, alpha * reveal * .72f), 3.3f * scale);
        Pen center(ink(231, 42, 24, alpha * reveal * (.49f + .21f * charge + .29f * beat)), 1.4f * scale);
        g.DrawPolygon(&deep, diamond, 4);
        g.DrawPolygon(&center, diamond, 4);
        g.DrawLine(&center, diamond[0], diamond[2]);
        g.DrawLine(&center, diamond[1], diamond[3]);
    }
    if (since < .22f) {
        const float t = since / .22f;
        // Each heartbeat contracts to the central glyph; the outer limit never moves.
        const auto rect = ellipse(.94f - .76f * ease(t));
        Pen echo(ink(198, 36, 21, fade * (1.f - t) * .89f), (3.8f - 2.5f * t) * scale);
        Pen core(ink(255, 115, 75, fade * (1.f - t)), 1.05f * scale);
        g.DrawArc(&echo, rect, 8.f, 128.f);
        g.DrawArc(&echo, rect, 175.f, 164.f);
        g.DrawArc(&core, rect, 8.f, 128.f);
        g.DrawArc(&core, rect, 175.f, 164.f);
    }
}

inline void foreground(Graphics& g, const DotZone& z) {
    const auto& seal = *z.bloodseal;
    const float age = z.duration - z.remaining;
    const float scale = z.radius / 162.f;
    if (age < .38f) {
        const float dir = seal.source.x < z.pos.x ? 1.f : -1.f;
        const PointF origin(seal.source.x + dir * 29.f * scale, seal.source.y - 17.f * scale);
        const float bloom = ease(age / .10f) * ease((.38f - age) / .17f);
        // First the caster draws one angular mark, then a bead leaves for the seal.
        const float n = 9.f * scale;
        PointF rune[] = {{origin.X - n, origin.Y}, {origin.X, origin.Y - n},
                        {origin.X + n, origin.Y}, {origin.X, origin.Y + n}};
        Pen outer(ink(49, 10, 15, bloom), 4.f * scale);
        Pen hot(ink(243, 45, 30, bloom), 1.7f * scale);
        g.DrawPolygon(&outer, rune, 4);
        g.DrawPolygon(&hot, rune, 4);
        g.DrawLine(&hot, origin.X - n, origin.Y, origin.X + n, origin.Y);
        if (age > .08f) {
            const auto lead = [&](float t) {
                t = ease(t);
                return PointF(origin.X + (z.pos.x - origin.X) * t,
                    origin.Y + (z.pos.y - origin.Y) * t - std::sin(t * pi) * 16.f * scale);
            };
            const float t = sat((age - .08f) / .27f);
            const PointF head = lead(t), tail = lead(std::max(0.f, t - .16f));
            Pen track(ink(123, 26, 22, bloom), 2.6f * scale);
            g.DrawLine(&track, tail, head);
            const float dot = 3.2f * bloom * scale;
            SolidBrush bead(ink(255, 97, 52, bloom));
            g.FillEllipse(&bead, head.X - dot, head.Y - dot, dot * 2.f, dot * 2.f);
        }
    }
    if (seal.nextPulse == 0) return;
    const float since = std::max(0.f, age - demonBloodseal::pulses[seal.nextPulse - 1]);
    if (since >= demonBloodseal::impactLife) return;
    const float t = sat(since / demonBloodseal::impactLife);
    const float heat = 1.f - ease(t);
    // A different seal tooth lights at each beat; its three short marks fold
    // toward the core without ever painting another damage footprint.
    constexpr std::array<float, 3> teeth{{234.f, 318.f, 101.f}};
    const float tooth = teeth[seal.nextPulse - 1];
    for (int k = 0; k < 3; ++k) {
        const float a = tooth + (k - 1) * 15.f;
        const PointF base = polar(z, .72f - .22f * ease(t), a);
        const PointF inward = polar(z, .48f - .20f * ease(t), a);
        const float rise = (17.f + 9.f * std::sin(t * pi * .75f)) * scale;
        PointF edge[] = {{base.X, base.Y},
                         {base.X + (inward.X - base.X) * .45f, base.Y - rise},
                         {inward.X, inward.Y - rise * .45f}};
        Pen soot(ink(34, 8, 16, .8f * heat), (k == 1 ? 4.8f : 3.6f) * scale);
        Pen ember(ink(208, 44, 25, (k == 1 ? .98f : .68f) * heat), 1.7f * scale);
        g.DrawLines(&soot, edge, 3);
        g.DrawLines(&ember, edge, 3);
    }
    SolidBrush black(ink(40, 9, 16, heat * .86f));
    SolidBrush red(ink(239, 45, 30, heat));
    Pen highlight(ink(255, 121, 72, heat), 1.35f * scale);
    for (const Vec2 foot : seal.hits) {
        for (int i = 0; i < 3; ++i) {
            const float shift = (i - 1) * (7.f + 7.f * t) * scale;
            const float x = foot.x + shift;
            const float y = foot.y - (9.f + 17.f * t + 3.f * i) * scale;
            const float tip = (i == 1 ? 21.f : 12.f) * scale;
            PointF shards[] = {{x - 4.f * scale, y + (i == 1 ? 1.f : 3.f) * scale}, {x + shift * .36f, y - tip},
                               {x + 4.f * scale, y - 1.5f * scale}, {x, y + 6.f * scale}};
            g.FillPolygon(&black, shards, 4);
            PointF inner[] = {{x, y + 1.f * scale}, shards[1], {x + 2.6f * scale, y - 1.5f * scale}};
            g.FillPolygon(&red, inner, 3);
            g.DrawLine(&highlight, inner[0], inner[1]);
        }
    }
}
}
