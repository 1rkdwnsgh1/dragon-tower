#pragma once

#include "core/World.h"
#include <array>
#include <cmath>
#include <gdiplus.h>

namespace dt::win::backdraftArt {
using namespace Gdiplus;
inline Color color(float opacity, BYTE r, BYTE g, BYTE b) {
    return Color(static_cast<BYTE>(std::clamp(opacity, 0.f, 255.f)), r, g, b);
}
inline float wave(float x) { return std::sin(x); }
inline float phase(float v) { return v - std::floor(v); }
inline void draw(Graphics& g, const BreathCast& c) {
    const float t = c.elapsed;
    const bool charging = t < backdraft::firstHit;
    const float tail = std::clamp((backdraft::end - t) / (backdraft::end - backdraft::tailStart), 0.f, 1.f);
    const float charge = std::clamp(t / backdraft::firstHit, 0.f, 1.f);
    const float rhythm = 0.72f + .28f * std::exp(-12.f * std::fmod(std::max(0.f, t - backdraft::firstHit), backdraft::interval));
    const auto state = g.Save();
    g.TranslateTransform(c.origin.x, c.origin.y);
    g.RotateTransform(std::atan2(c.aim.y, c.aim.x) * 57.2957795f);
    const auto drawRibbon = [&](float start, float end, float bias, float thick, float seed, float opacity, int type) {
        constexpr int stations = 17;
        std::array<PointF, stations * 2> poly;
        for (int i = 0; i < stations; ++i) {
            const float w = static_cast<float>(i) / (stations - 1);
            const float u = start + (end - start) * w;
            const float envelope = backdraft::width(c.radius, u);
            const float rip = .57f * wave(u * 19.f - t * 17.f + seed) +
                              .20f * wave(u * 51.f - t * 29.f - seed);
            const float middle = envelope * (bias + (.08f + .19f * u) * rip);
            const float edge = envelope * thick * std::pow(std::max(.01f, wave(w * 3.14159265f)), .52f);
            poly[i] = {u * c.range, middle - edge};
            poly[stations * 2 - 1 - i] = {u * c.range, middle + edge};
        }
        SolidBrush b(type == 0 ? color(opacity, 10, 6, 10)
                               : type == 1 ? color(opacity, 60, 15, 25)
                               : color(opacity, 225, 26, 21));
        g.FillPolygon(&b, poly.data(), static_cast<INT>(poly.size()));
    };
    const float drawL = c.range;
    if (charging) {
        // A faint widening pressure tell precedes damage; flowing motes converge to the dragon's mouth.
        Pen lines(color(76.f * charge * charge, 218, 35, 28), 1.f);
        const float a = backdraft::width(c.radius, 1.f);
        g.DrawLine(&lines, 2.f, -backdraft::width(c.radius, 0.f), drawL, -a);
        g.DrawLine(&lines, 2.f,  backdraft::width(c.radius, 0.f), drawL,  a);
        for (int i = 0; i < 17; ++i) {
            const float u = phase(i * .38197f - t * (1.5f + (i % 5) * .37f));
            const float x = u * (16.f + charge * 41.f);
            const float y = (wave(i * 2.191f + t * 5.f) * 15.f) * u;
            Pen ember(color((56.f + (1.f - u) * 155.f) * charge, 249, 46, 30), 1.0f);
            g.DrawLine(&ember, x, y, x + 2.f + u * 3.f, y * 1.06f);
        }
    } else if (tail > 0.f) {
        const float age = t - backdraft::firstHit;
        const float start = t < backdraft::tailStart ? 0.f : .56f * (1.f - tail);
        // The pressure body is solid black, with overlapping hot folds rather than a single blurred line.
        drawRibbon(start, 1.f, -.36f, .51f, 1.7f, 166.f * tail, 0);
        drawRibbon(start,  .97f, .38f, .50f, 5.1f, 158.f * tail, 0);
        drawRibbon(start, 1.f, .04f, .65f, 3.4f, 205.f * tail, 0);
        for (int i = 0; i < 13; ++i) {
            const float drift = phase(age * (1.02f + i * .051f) + i * .618f);
            const float from = std::clamp(start + (1.f - start) * (.62f * drift - .15f), start, .91f);
            const float end = std::min(1.f, from + .32f + (i % 4) * .095f);
            const float bias = ((i * 7) % 13 - 6) / 7.f;
            drawRibbon(from, end, bias, .07f + (i % 3) * .04f, i * 1.7f,
                       (i % 4 == 3 ? 109.f * rhythm : 105.f) * tail, i % 4 == 3 ? 2 : 1);
        }
        // Short, curved scarlet veins make each pressure release legible on charcoal backgrounds.
        for (int strand = 0; strand < 3; ++strand) {
            const float surge = phase(age * (2.4f + strand * .39f) + strand * .319f);
            const float from = std::clamp(start + surge * .60f, start, .90f);
            const float to = std::min(.99f, from + .21f + .10f * (strand == 1));
            const float bias = (strand - 1) * .49f;
            drawRibbon(from, to, bias, .07f, strand * 2.19f,
                       (95.f + 91.f * rhythm) * tail, 2);
        }
        for (int i = 0; i < 43; ++i) {
            const float drift = phase(i * .61803f + age * (.80f + (i % 9) * .105f));
            const float u = start + (1.f - start) * drift;
            const float y = backdraft::width(c.radius, u) * wave(i * 2.172f + age * 4.25f) * .92f;
            const float life = std::sin(drift * 3.14159265f) * tail;
            const bool hot = i % 8 == 0;
            const float len = std::min((1.f - u) * drawL, 3.f + (i % 5) * 2.8f);
            Pen ember(color((hot ? 225.f : 132.f) * life * rhythm,
                            hot ? 255 : 223, hot ? 104 : 33, hot ? 52 : 22), hot ? 1.5f : .85f);
            g.DrawLine(&ember, u * drawL, y, u * drawL + len, y + wave(i + age * 7.f) * len * .16f);
        }
    }
    const float glow = charging ? charge * charge : rhythm * tail;
    if (glow > 0.f) {
        const float r = 3.6f + glow * 2.4f;
        SolidBrush halo(color(87.f * glow, 255, 39, 27));
        SolidBrush mouth(color(203.f * glow, 249, 58, 28));
        g.FillEllipse(&halo, -r * 1.7f, -r * 1.2f, r * 3.4f, r * 2.4f);
        g.FillEllipse(&mouth, -r, -r * .55f, r * 2.f, r * 1.1f);
    }
    g.Restore(state);
}
} // namespace dt::win::backdraftArt
