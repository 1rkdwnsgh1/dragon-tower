#include "ReforgeArt.h"
#include "core/DemonRiftLash.h"
#include "core/DemonBlackwind.h"
#include "core/DemonRiftbolt.h"
#include "RiftboltOutline.h"
#include "DemonSkyRiftArt.h"
#include "DemonTwinShearArt.h"
#include "DemonBackdraftArt.h"
#include "DemonBackdraftAtlas.h"
#include "core/DemonRecall.h"
#include "DemonRecallArt.h"
#include "HeatBladeAtlases.h"
#include "DemonAura.h"
#include "core/CarpetBombardment.h"
#include "core/FurnaceGate.h"
#include "core/SteelShatterburst.h"
#include "core/MoltenDepositArt.h"
#include "Renderer.h"
#include <chrono>
#include "DemonBloodsealArt.h"
#include "DemonSpireArt.h"
#include "DemonRedLawArt.h"
#include "core/DemonFlight.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string_view>

#include "FrameProfiler.h"
#include "Platform.h"
#include "core/Config.h"
#include "core/Progression.h"

using namespace Gdiplus;

namespace dt::win {

// dt::RectF(게임 좌표)와 구분: 이 파일의 RectF는 GDI+ 사각형이다.
using RectF = Gdiplus::RectF;

namespace {

Color col(uint32_t argb, float alphaMul = 1.f) {
    int a = static_cast<int>(((argb >> 24) & 0xFF) * alphaMul);
    a = std::clamp(a, 0, 255);
    return Color(static_cast<BYTE>(a), static_cast<BYTE>((argb >> 16) & 0xFF), static_cast<BYTE>((argb >> 8) & 0xFF),
                 static_cast<BYTE>(argb & 0xFF));
}

uint32_t lighten(uint32_t argb, float t) {
    auto ch = [&](int shift) {
        int v = (argb >> shift) & 0xFF;
        return static_cast<uint32_t>(std::clamp(static_cast<int>(v + (255 - v) * t), 0, 255));
    };
    return (argb & 0xFF000000) | (ch(16) << 16) | (ch(8) << 8) | ch(0);
}

uint32_t darken(uint32_t argb, float t) {
    auto ch = [&](int shift) {
        int v = (argb >> shift) & 0xFF;
        return static_cast<uint32_t>(std::clamp(static_cast<int>(v * (1.f - t)), 0, 255));
    };
    return (argb & 0xFF000000) | (ch(16) << 16) | (ch(8) << 8) | ch(0);
}

void roundRect(GraphicsPath& p, const RectF& r, float rad) {
    float d = std::min(rad * 2.f, std::min(r.Width, r.Height));
    if (d <= 1.f) {
        p.AddRectangle(r);
        return;
    }
    p.AddArc(r.X, r.Y, d, d, 180.f, 90.f);
    p.AddArc(r.X + r.Width - d, r.Y, d, d, 270.f, 90.f);
    p.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0.f, 90.f);
    p.AddArc(r.X, r.Y + r.Height - d, d, d, 90.f, 90.f);
    p.CloseFigure();
}

void fillRound(Graphics& g, const RectF& r, float rad, const Color& c) {
    GraphicsPath p;
    roundRect(p, r, rad);
    SolidBrush b(c);
    g.FillPath(&b, &p);
}

void strokeRound(Graphics& g, const RectF& r, float rad, const Color& c, float w) {
    GraphicsPath p;
    roundRect(p, r, rad);
    Pen pen(c, w);
    g.DrawPath(&pen, &p);
}

void fillCircle(Graphics& g, float cx, float cy, float r, const Color& c) {
    SolidBrush b(c);
    g.FillEllipse(&b, cx - r, cy - r, r * 2.f, r * 2.f);
}

void strokeCircle(Graphics& g, float cx, float cy, float r, const Color& c, float w) {
    Pen pen(c, w);
    g.DrawEllipse(&pen, cx - r, cy - r, r * 2.f, r * 2.f);
}

// 금속 파편의 달군 모서리와 어두운 면을 따로 그리고, 이동 벡터를 따라 눕힌다.
void gateFlake(Graphics& g, Vec2 p, Vec2 axis, float len, float width, float fuel, float opacity) {
    const Vec2 side{-axis.y, axis.x};
    const Vec2 tip = p + axis * len;
    const PointF face[]{{p.x - side.x * width, p.y - side.y * width}, {tip.x, tip.y},
                        {p.x + side.x * width, p.y + side.y * width},
                        {p.x - axis.x * len * .38f, p.y - axis.y * len * .38f}};
    const auto a = static_cast<BYTE>(255.f * std::clamp(opacity, 0.f, 1.f));
    SolidBrush body(Color(a, 62, 38, 43));
    g.FillPolygon(&body, face, 4);
    Pen edge(Color(a, static_cast<BYTE>(132.f + 123.f * fuel),
                   static_cast<BYTE>(37.f + 158.f * fuel), static_cast<BYTE>(25.f + 86.f * fuel)),
             std::max(1.f, width * .62f));
    g.DrawLine(&edge, face[0], face[1]);
}

// 시전자와 표적이 같은 불씨를 쓰되 크기만 각자의 실루엣에 맞춘다.
void gateOrbit(Graphics& g, Vec2 center, float rx, float ry, float size, float f,
               float charge, bool front, float opacity = 1.f) {
    for (int i = 0; i < 4; ++i) {
        const float angle = 0.78f + 1.5707963f * i + f * .079f;
        const float depth = std::sin(angle);
        if ((depth > 0.f) != front) continue;
        const float k = size * (front ? 1.f : .8f) * (.79f + .22f * charge) *
                        (1.f + .10f * std::sin(f * 1.03f + i * 2.41f));
        const float amber = opacity * (front ? .94f : .67f) * (.75f + charge * .25f);
        const Vec2 p{center.x + rx * std::cos(angle), center.y + ry * depth};
        const float lean = depth * k * .49f;
        const auto a = static_cast<BYTE>(255.f * std::clamp(amber, 0.f, 1.f));
        GraphicsPath shell;
        shell.AddBezier(p.x, p.y, p.x - k * .69f, p.y - k * .10f,
                        p.x - k * .69f, p.y - k * .70f, p.x + lean, p.y - k * 1.22f);
        shell.AddBezier(p.x + lean, p.y - k * 1.22f, p.x + lean * .72f, p.y - k * .63f,
                        p.x + k * .77f, p.y - k * .29f, p.x, p.y);
        SolidBrush skin(Color(a, 229, 65, 13));
        g.FillPath(&skin, &shell);
        GraphicsPath core;
        core.AddBezier(p.x, p.y - k * .10f, p.x - k * .36f, p.y - k * .23f,
                       p.x - k * .25f, p.y - k * .46f, p.x + lean * .6f, p.y - k * .84f);
        core.AddBezier(p.x + lean * .6f, p.y - k * .84f, p.x + k * .22f, p.y - k * .46f,
                       p.x + k * .42f, p.y - k * .17f, p.x, p.y - k * .10f);
        SolidBrush hot(Color(a, 255, static_cast<BYTE>(172.f + 43.f * charge), 75));
        g.FillPath(&hot, &core);
        fillCircle(g, p.x, p.y - k * .23f, k * .14f, Color(a, 255, 234, 154));
        const Vec2 wake{center.x + rx * std::cos(angle - .22f), center.y + ry * std::sin(angle - .22f)};
        fillCircle(g, wake.x, wake.y - k * .18f, k * .125f, Color(a / 2, 255, 132, 37));
    }
}

void gateCore(Graphics& g, Vec2 origin, float size, float facing, float f, float alpha) {
    const float charge = std::clamp((f + 1.f) / 9.f, 0.f, 1.f);
    const float release = std::clamp((f - 9.f) / 6.f, 0.f, 1.f);
    const float fade = (1.f - release) * alpha;
    for (int slat = 0; slat < 3; ++slat) {
        const float x = origin.x + facing * (slat * .054f - .045f) * size;
        const float y = origin.y + (slat * .022f + release * .016f) * size;
        const float w = size * (.054f + charge * .04f);
        const float h = size * (.018f + charge * .013f);
        const PointF plate[]{{x - facing * w, y - h}, {x + facing * w * .43f, y - h * .8f},
                             {x + facing * w, y + h * .2f}, {x - facing * w * .47f, y + h}};
        const BYTE a = static_cast<BYTE>(235.f * fade * (.25f + .75f * charge));
        SolidBrush tunnel(Color(a, 117, 38, 25));
        g.FillPolygon(&tunnel, plate, 4);
        Pen rim(Color(a, 255, static_cast<BYTE>(88.f + 130.f * charge), 64),
                std::max(1.f, size * .019f));
        g.DrawLine(&rim, plate[0], plate[1]);
    }
}

void gateSteam(Graphics& g, Vec2 origin, float size, float facing, float f, float alpha) {
    for (int i = 0; i < 3; ++i) {
        const float p = (f - 8.f - i * .65f) / (6.2f - i * .35f);
        if (p < 0.f || p >= 1.f) continue;
        const float opacity = (1.f - p) * (.9f - .11f * i) * alpha;
        const Vec2 a{origin.x - facing * size * (.035f * i + .06f * p), origin.y - size * .032f * i};
        const float length = size * (.09f + p * (.26f + .05f * i));
        const Vec2 b{a.x - facing * length, a.y - size * (.07f + p * .22f)};
        const float w = size * (.022f + p * .035f);
        GraphicsPath plume;
        plume.AddBezier(a.x, a.y, a.x - facing * length * .38f, a.y - w * 2.f,
                        b.x + facing * length * .24f, b.y - w * 1.7f, b.x, b.y - w);
        plume.AddBezier(b.x, b.y - w, b.x + facing * length * .08f, b.y + w * 1.3f,
                        a.x - facing * length * .45f, a.y + w, a.x, a.y);
        plume.CloseFigure();
        SolidBrush vapor(Color(static_cast<BYTE>(174.f * opacity), 245, 240, 226));
        g.FillPath(&vapor, &plume);
    }
}

void gateImpact(Graphics& g, const Fx& fx, float charScale) {
    const float p = fx.t / furnaceGate::seconds(furnaceGate::hitFlakeFrames);
    if (p >= 1.f) return;
    const float s = std::clamp(fx.radius, 13.f, 48.f) * charScale;
    const Vec2 axes[]{{-.88f, -.48f}, {.76f, -.65f}, {-.36f, -.93f}, {.98f, -.18f}, {.40f, -.91f}};
    for (int i = 0; i < std::min(5, 2 + static_cast<int>(fx.scale)); ++i) {
        const float reach = s * (.55f + p * (1.42f + .18f * i));
        Vec2 pos = fx.a + axes[i] * reach;
        pos.y += s * p * p * .79f;
        gateFlake(g, pos, axes[i], s * (.33f - .024f * i) * (1.f - .52f * p),
                  std::max(1.3f, s * .115f), 1.f - p, 1.f - p * p);
    }
}

// 피격 스프라이트의 알파를 얇은 수평 띠로 나눠 실제 적의 외곽선을 열기처럼 흔든다.
void gateSilhouette(Graphics& g, const Sprites& sprites, FrameCache& cache, const Fx& fx, float charScale) {
    if (!fx.gateShadow) return;
    const auto& e = enemyDef(fx.gateShadow->kind);
    const std::string key = "enemy:" + e.key;
    AnimState state = AnimState::Hit;
    const Sheet sheet = sprites.sheet(key, state, &state);
    const float p = std::clamp(fx.t / fx.duration, 0.f, 1.f);
    const float bodyH = fx.radius * 2.6f * charScale;
    const float lift = bodyH * (.52f * std::sin(p * 1.5707963f));
    const float opacity = 1.f - std::clamp((p - .56f) / .44f, 0.f, 1.f);
    if (opacity <= .004f) return;
    if (!sheet.bmp || sheet.frameH <= 0) {
        if (!g.IsVisible(RectF(fx.a.x-fx.radius, fx.a.y-fx.radius-lift, fx.radius*2.f, fx.radius*2.f))) return;
        SolidBrush shadow(Color(static_cast<BYTE>(243.f * opacity), 14, 9, 17));
        g.FillEllipse(&shadow, fx.a.x - fx.radius, fx.a.y - fx.radius - lift, fx.radius * 2.f, fx.radius * 2.f);
        return;
    }
    const auto& anim = e.anims[static_cast<int>(state)];
    const int frame = animFrame(fx.t, anim.fps, sheet.frames, false);
    const int cols = sheet.columns > 0 ? sheet.columns : sheet.frames;
    const float h = bodyH * anim.renderScale * (1.f + .12f * p);
    const float w = h * sheet.frameW / sheet.frameH;
    const float y = fx.a.y + fx.radius - h * (240.f / 256.f) - lift;
    if (!g.IsVisible(RectF(fx.a.x-w*.5f-.08f*h, y, w+.16f*h, h+1.f))) return;
    int srcX = (frame % cols) * sheet.frameW, srcY = (frame / cols) * sheet.frameH;
    const bool flip = e.artFacesRight ? fx.gateShadow->facing < 0.f : fx.gateShadow->facing > 0.f;
    int pad = 0;
    if (auto* ink = cache.gateShadow({sheet.bmp,srcX,srcY,sheet.frameW,sheet.frameH},p,pad)) {
        const float width = w + 2.f*pad*h/sheet.frameH;
        const auto transform = g.Save();
        g.TranslateTransform(fx.a.x,y);
        if (flip) g.ScaleTransform(-1.f,1.f);
        ImageAttributes fade;
        if (opacity < 1.f) {
            ColorMatrix alpha = {{{1,0,0,0,0}, {0,1,0,0,0}, {0,0,1,0,0},
                                   {0,0,0,opacity,0}, {0,0,0,0,1}}};
            fade.SetColorMatrix(&alpha);
        }
        fade.SetWrapMode(WrapModeTileFlipXY);
        g.DrawImage(ink,RectF(-width*.5f,0.f,width,h),0.f,0.f,static_cast<float>(ink->GetWidth()),
                    static_cast<float>(ink->GetHeight()),UnitPixel,&fade);
        g.Restore(transform);
        return;
    }
    Bitmap* source = sheet.bmp;
    if (auto* cell = cache.cell({sheet.bmp,srcX,srcY,sheet.frameW,sheet.frameH})) {
        source = cell;
        srcX = srcY = 0;
    }
    ColorMatrix ink = {{{0.f, 0.f, 0.f, 0.f, 0.f}, {0.f, 0.f, 0.f, 0.f, 0.f},
                        {0.f, 0.f, 0.f, 0.f, 0.f}, {0.f, 0.f, 0.f, opacity, 0.f},
                        {.036f, .019f, .047f, 0.f, 1.f}}};
    ImageAttributes ia;
    ia.SetColorMatrix(&ink, ColorMatrixFlagsDefault, ColorAdjustTypeBitmap);
    ia.SetWrapMode(WrapModeTileFlipXY);
    const auto transform = g.Save();
    g.TranslateTransform(fx.a.x, y);
    if (flip) g.ScaleTransform(-1.f, 1.f);
    constexpr int bands = 12;
    for (int i = 0; i < bands; ++i) {
        const int top = i * sheet.frameH / bands;
        const int bottom = (i + 1) * sheet.frameH / bands;
        if (bottom <= top) continue;
        const float frac = float(top) / sheet.frameH;
        const float bend = std::sin(13.f * frac - p * 14.f) * h * (.015f + .057f * p) *
                           (1.f - frac * .55f);
        g.DrawImage(source, RectF(-w * .5f + bend, frac * h, w,
                    (bottom - top) * h / sheet.frameH + .16f),
                    static_cast<REAL>(srcX), static_cast<REAL>(srcY + top),
                    static_cast<REAL>(sheet.frameW), static_cast<REAL>(bottom - top), UnitPixel, &ia);
    }
    g.Restore(transform);
}

std::string fmtInt(float v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%d", static_cast<int>(std::ceil(v)));
    return buf;
}

std::string fmtPct(float v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%d%%", static_cast<int>(v * 100.f + 0.5f));
    return buf;
}

std::string dragonName(const DragonRecord& d) {
    return std::string(speciesDef(d.species).name) + " #" + std::to_string(d.id);
}

const uint32_t kText = 0xFFF2F4F8;
const uint32_t kSub = 0xFFAAB2C4;
const uint32_t kWarnC = 0xFFFFD166;
const uint32_t kDanger = 0xFFFF7A7A;
const uint32_t kHpC = 0xFF5BD46B;
const uint32_t kExpC = 0xFF5AA9FF;
const uint32_t kAutoC = 0xFFB98CFF;

}  // namespace

bool Renderer::init() {
    family_ = std::make_unique<FontFamily>(L"Malgun Gothic");
    if (!family_->IsAvailable()) {
        family_.reset(FontFamily::GenericSansSerif()->Clone());
    }
    return family_ != nullptr;
}

Renderer::~Renderer() {
    frameCache_.shutdown();
}

void Renderer::shutdown() {
    frameCache_.shutdown();  // 뒤 스레드가 GDI+ 를 쓰는 중에 GDI+ 를 끄면 안 된다
    enemyStatusBadges_.clear();
    curseFlashes_.clear();
    pieceCache_.clear();  // GDI+ 를 끄기 전에 합성해 둔 그림을 먼저 놓는다
    fonts_.clear();
    family_.reset();
}

Font* Renderer::font(float size, bool bold) {
    int key = static_cast<int>(size * 10.f) * 2 + (bold ? 1 : 0);
    auto it = fonts_.find(key);
    if (it != fonts_.end()) return it->second.get();
    auto f = std::make_unique<Font>(family_.get(), size, bold ? FontStyleBold : FontStyleRegular, UnitPixel);
    Font* raw = f.get();
    fonts_[key] = std::move(f);
    return raw;
}

void Renderer::text(Graphics& g, const std::string& s, float x, float y, float size, uint32_t color, int align,
                    bool bold, bool strongShadow) {
    if (s.empty()) return;
    std::wstring w = widen(s);
    StringFormat fmt;
    fmt.SetFormatFlags(StringFormatFlagsNoWrap);
    fmt.SetAlignment(align == 0 ? StringAlignmentNear : (align == 1 ? StringAlignmentCenter : StringAlignmentFar));
    const float span = 4000.f;
    RectF r(align == 0 ? x : (align == 1 ? x - span * 0.5f : x - span), y, span, size * 1.8f);
    Font* f = font(size, bold);
    float alpha = ((color >> 24) & 0xFF) / 255.f;
    SolidBrush shadow(Color(static_cast<BYTE>(200 * alpha), 0, 0, 0));
    if (strongShadow) {
        const float o[4][2] = {{-1.5f, 0.f}, {1.5f, 0.f}, {0.f, -1.5f}, {0.f, 1.5f}};
        for (auto& d : o) {
            RectF rr(r.X + d[0], r.Y + d[1], r.Width, r.Height);
            g.DrawString(w.c_str(), static_cast<INT>(w.size()), f, rr, &fmt, &shadow);
        }
    } else {
        RectF rr(r.X + 1.f, r.Y + 1.f, r.Width, r.Height);
        g.DrawString(w.c_str(), static_cast<INT>(w.size()), f, rr, &fmt, &shadow);
    }
    SolidBrush b(col(color));
    g.DrawString(w.c_str(), static_cast<INT>(w.size()), f, r, &fmt, &b);
}

void Renderer::drawCombatNumber(Graphics& g,const FloatText& t,uint32_t color) {
    if ((color >> 24)==0 || t.text.empty()) return;
    // Cache the same outlined glyphs; never coalesce, drop or delay damage numbers.
    // Longer combat messages keep the normal text path.
    if (t.text.size()>10 || t.text.find_first_not_of("0123456789+-.")!=std::string::npos ||
        scale_<.5f || scale_>4.f || t.size<7.f || t.size>45.f) {
        text(g,t.text,t.pos.x,t.pos.y,t.size,color,1,true,true);
        return;
    }
    const float logicalW=t.size*(t.text.size()+.7f)+8.f;
    const float logicalH=t.size*1.8f+6.f;
    const RectF dest(t.pos.x-logicalW*.5f,t.pos.y-3.f,logicalW,logicalH);
    if (!g.IsVisible(dest)) return;
    const uint32_t rgb=color | 0xFF000000;
    const CombatNumberKey key{t.text,static_cast<int>(std::lround(t.size*100.f)),rgb,
                             static_cast<int>(std::lround(scale_*1000.f))};
    auto it=combatNumbers_.find(key);
    if (it==combatNumbers_.end()) {
        constexpr size_t limit=192;
        if (combatNumbers_.size()>=limit) combatNumbers_.erase(combatNumbers_.begin());
        const int w=static_cast<int>(std::ceil(logicalW*scale_));
        const int h=static_cast<int>(std::ceil(logicalH*scale_));
        auto bmp=std::make_unique<Bitmap>(w,h,PixelFormat32bppPARGB);
        if (bmp->GetLastStatus()!=Ok) {
            text(g,t.text,t.pos.x,t.pos.y,t.size,color,1,true,true);
            return;
        }
        {
            Graphics canvas(bmp.get());
            canvas.Clear(Color(0,0,0,0));
            canvas.SetTextRenderingHint(TextRenderingHintAntiAlias);
            canvas.ScaleTransform(w/logicalW,h/logicalH);
            text(canvas,t.text,logicalW*.5f,3.f,t.size,rgb,1,true,true);
        }
        it=combatNumbers_.emplace(key,std::move(bmp)).first;
    }
    Bitmap* bmp=it->second.get();
    const float a=static_cast<float>(color >> 24)/255.f;
    ImageAttributes attrs;
    if (a<.999f) {
        ColorMatrix cm={{{1,0,0,0,0},{0,1,0,0,0},{0,0,1,0,0},{0,0,0,a,0},{0,0,0,0,1}}};
        attrs.SetColorMatrix(&cm);
        attrs.SetWrapMode(WrapModeTileFlipXY);
    }
    g.DrawImage(bmp,dest,0.f,0.f,static_cast<float>(bmp->GetWidth()),static_cast<float>(bmp->GetHeight()),
                UnitPixel,a<.999f?&attrs:nullptr);
}

void Renderer::paragraph(Graphics& g, const std::string& s, const RectF& r, float size, uint32_t color, int align,
                         bool bold) {
    if (s.empty()) return;
    std::wstring w = widen(s);
    StringFormat fmt;
    fmt.SetAlignment(align == 0 ? StringAlignmentNear : (align == 1 ? StringAlignmentCenter : StringAlignmentFar));
    SolidBrush b(col(color));
    g.DrawString(w.c_str(), static_cast<INT>(w.size()), font(size, bold), r, &fmt, &b);
}

// 이번 프레임에 모은 영역. drawOverlay 동안만 유효하다.
static FrameRegions* g_regions = nullptr;
static void markRegion(const RectF& r, float pad = 6.f) {
    if (!g_regions) return;
    RectF padded(r.X - pad, r.Y - pad, r.Width + pad * 2.f, r.Height + pad * 2.f);
    g_regions->add(padded);
}

// 장식이 목적지에 비해 너무 크면 그림 대신 도형으로 그린다. 1109px짜리 창틀을 270px 상태창에
// 9조각으로 욱여넣으면 테두리가 가운데를 다 먹어 장식만 남는다(v0.9에서 실제로 그랬다).
// 테두리가 목적지의 이 비율을 넘지 않도록 줄이고, 그래도 너무 작아지면 포기한다.
static const float kBorderShare = 0.35f;  // 테두리가 차지해도 되는 최대 비율
static const float kMinArtScale = 0.55f;  // 이보다 더 줄여야 하면 그림을 쓰지 않는다

// 한 조각을 목적지에 맞춰 그린다. content 에는 글자를 놓아도 되는 안쪽 영역을 돌려준다.
// 그리지 않았으면 false (부르는 쪽에서 도형으로 그린다).
static bool drawPieceRaw(Graphics& g, const UiPiece& p, const RectF& dst, float alpha, RectF* content) {
    ImageAttributes ia;
    ColorMatrix cm = {{{1.f, 0.f, 0.f, 0.f, 0.f},
                       {0.f, 1.f, 0.f, 0.f, 0.f},
                       {0.f, 0.f, 1.f, 0.f, 0.f},
                       {0.f, 0.f, 0.f, alpha, 0.f},
                       {0.f, 0.f, 0.f, 0.f, 1.f}}};
    ia.SetColorMatrix(&cm, ColorMatrixFlagsDefault, ColorAdjustTypeBitmap);
    ia.SetWrapMode(WrapModeTileFlipXY);  // 가장자리에서 바깥 픽셀이 번지지 않게 한다
    float sw = static_cast<float>(p.bmp->GetWidth());
    float sh = static_cast<float>(p.bmp->GetHeight());
    if (sw <= 0.f || sh <= 0.f || dst.Width <= 0.f || dst.Height <= 0.f) return false;
    if (content) *content = dst;

    // 모양이 정해진 것(토글·체크)은 비율을 지켜 가운데에 넣는다.
    if (p.fit == UiFit::Contain) {
        float s = std::min(dst.Width / sw, dst.Height / sh);
        float w = sw * s, h = sh * s;
        RectF d(dst.X + (dst.Width - w) * 0.5f, dst.Y + (dst.Height - h) * 0.5f, w, h);
        g.DrawImage(p.bmp, d, 0.f, 0.f, sw, sh, UnitPixel, &ia);
        return true;
    }
    if (!p.stretch()) {
        g.DrawImage(p.bmp, dst, 0.f, 0.f, sw, sh, UnitPixel, &ia);
        return true;
    }
    float l = static_cast<float>(p.left), tp = static_cast<float>(p.top);
    float rt = static_cast<float>(p.right), bt = static_cast<float>(p.bottom);

    // 높이 맞춤: 세로로는 절대 늘리거나 줄이지 않고 통째로 축소한 뒤 가로만 늘린다.
    // 버튼·막대처럼 낮고 가로로 긴 것에 쓴다. 세로 눌림이 생기지 않는다.
    if (p.fit == UiFit::Height) {
        float s = dst.Height / sh;
        float dl = l * s, dr = rt * s;
        if (dl + dr > dst.Width) {  // 아주 좁은 자리면 양끝 장식만 줄인다
            float k = dst.Width / (dl + dr);
            dl *= k;
            dr *= k;
        }
        float sxs[4] = {0.f, l, sw - rt, sw};
        float dxs[4] = {dst.X, dst.X + dl, dst.GetRight() - dr, dst.GetRight()};
        for (int ix = 0; ix < 3; ++ix) {
            float dw = dxs[ix + 1] - dxs[ix], sw2 = sxs[ix + 1] - sxs[ix];
            if (dw <= 0.f || sw2 <= 0.f) continue;
            g.DrawImage(p.bmp, RectF(dxs[ix], dst.Y, dw, dst.Height), sxs[ix], 0.f, sw2, sh, UnitPixel, &ia);
        }
        if (content) *content = RectF(dst.X + dl, dst.Y, std::max(0.f, dst.Width - dl - dr), dst.Height);
        return true;
    }

    // 9조각: 테두리가 목적지를 다 먹지 않도록 가로·세로 같은 배율로 줄인다.
    float s = 1.f;
    if (l + rt > 0.f) s = std::min(s, dst.Width * kBorderShare / (l + rt));
    if (tp + bt > 0.f) s = std::min(s, dst.Height * kBorderShare / (tp + bt));
    if (s < kMinArtScale) return false;  // 이 자리에 쓰기엔 장식이 너무 큰 그림이다
    float dl = l * s, dr = rt * s, dt_ = tp * s, db = bt * s;
    float sxs[4] = {0.f, l, sw - rt, sw};
    float sys[4] = {0.f, tp, sh - bt, sh};
    float dxs[4] = {dst.X, dst.X + dl, dst.GetRight() - dr, dst.GetRight()};
    float dys[4] = {dst.Y, dst.Y + dt_, dst.GetBottom() - db, dst.GetBottom()};
    for (int iy = 0; iy < 3; ++iy) {
        for (int ix = 0; ix < 3; ++ix) {
            float dw = dxs[ix + 1] - dxs[ix], dh = dys[iy + 1] - dys[iy];
            float sw2 = sxs[ix + 1] - sxs[ix], sh2 = sys[iy + 1] - sys[iy];
            if (dw <= 0.f || dh <= 0.f || sw2 <= 0.f || sh2 <= 0.f) continue;
            g.DrawImage(p.bmp, RectF(dxs[ix], dys[iy], dw, dh), sxs[ix], sys[iy], sw2, sh2, UnitPixel, &ia);
        }
    }
    if (content)
        *content = RectF(dst.X + dl, dst.Y + dt_, std::max(0.f, dst.Width - dl - dr),
                         std::max(0.f, dst.Height - dt_ - db));
    return true;
}


// UI 조각 캐시 (큐 12번). 선언과 이유는 Renderer.h 를 볼 것.
//
// 하는 일: 목적지 크기를 **장치 픽셀**로 바꿔 그 크기의 비트맵에 조각을 한 번 그려 두고,
// 다음부터는 변환을 끄고 1:1 로 붙인다. 1:1 이고 ColorMatrix 가 없으면 GDI+ 가 빠른 경로를 쓴다.
//
// 장치 픽셀로 캐시하는 이유: Graphics 에 ScaleTransform(dpi) 이 걸려 있다. 논리 크기로 캐시하면
// 붙일 때 또 배율이 먹어 다시 리샘플되고(느리고 흐리다) 캐시한 의미가 없다.
bool Renderer::drawPieceCached(Graphics& g, const UiPiece& p, const RectF& dst, float alpha, float scale,
                               RectF* content) {
    if (!cfg::kUiPieceCache || scale <= 0.f || !p.bmp) return drawPieceRaw(g, p, dst, alpha, content);
    if (dst.Width <= 0.f || dst.Height <= 0.f) return false;

    // 왼쪽 위와 오른쪽 아래를 각각 반올림해서 폭을 낸다. 가장자리가 어긋나지 않는다.
    const int devX = static_cast<int>(std::floor(dst.X * scale + 0.5f));
    const int devY = static_cast<int>(std::floor(dst.Y * scale + 0.5f));
    const int devW = static_cast<int>(std::floor(dst.GetRight() * scale + 0.5f)) - devX;
    const int devH = static_cast<int>(std::floor(dst.GetBottom() * scale + 0.5f)) - devY;
    if (devW <= 0 || devH <= 0) return false;
    // 화면만 한 조각은 캐시해 봐야 이득이 없고 메모리만 먹는다. 그냥 그린다.
    if (static_cast<size_t>(devW) * devH > cfg::kUiPieceCacheMaxPixels)
        return drawPieceRaw(g, p, dst, alpha, content);

    PieceKey key;
    key.bmp = p.bmp;
    key.fit = static_cast<int>(p.fit);
    key.l = p.left;
    key.t = p.top;
    key.r = p.right;
    key.b = p.bottom;
    key.devW = devW;
    key.devH = devH;
    key.alphaQ = static_cast<int>(alpha * 255.f + 0.5f);

    auto it = pieceCache_.find(key);
    if (it == pieceCache_.end()) {
        // 창 크기를 바꾸거나 스킨을 오가면 항목이 늘어난다. 한도를 넘으면 통째로 비운다
        // (LRU 를 두는 것보다 단순하고, 다시 채우는 값이 한 프레임이면 끝난다).
        if (pieceCache_.size() >= cfg::kUiPieceCacheMaxEntries ||
            pieceCacheBytes_ >= cfg::kUiPieceCacheMaxBytes) {
            pieceCache_.clear();
            pieceCacheBytes_ = 0;
        }
        PieceEntry e;
        auto cached = std::make_unique<Bitmap>(devW, devH, PixelFormat32bppPARGB);
        if (cached->GetLastStatus() != Ok) return drawPieceRaw(g, p, dst, alpha, content);
        {
            Graphics cg(cached.get());
            // 목적지와 같은 품질로 그려야 결과가 같다.
            cg.SetCompositingMode(CompositingModeSourceCopy);
            cg.Clear(Color(0, 0, 0, 0));
            cg.SetCompositingMode(CompositingModeSourceOver);
            cg.SetSmoothingMode(SmoothingModeAntiAlias);
            cg.SetInterpolationMode(InterpolationModeBilinear);
            RectF local(0.f, 0.f, static_cast<float>(devW), static_cast<float>(devH));
            RectF contentDev = local;
            e.drawn = drawPieceRaw(cg, p, local, alpha, &contentDev);
            e.contentDev = contentDev;
        }
        if (e.drawn) {
            e.bmp = std::move(cached);
            pieceCacheBytes_ += static_cast<size_t>(devW) * devH * 4;
        }
        it = pieceCache_.emplace(key, std::move(e)).first;
    }

    const PieceEntry& e = it->second;
    if (!e.drawn) {
        if (content) *content = dst;
        return false;  // 이 자리엔 그림을 쓰지 않는다(부르는 쪽이 도형으로 그린다)
    }

    // 변환을 끄고 장치 좌표에 1:1 로 붙인다.
    Matrix saved;
    g.GetTransform(&saved);
    g.ResetTransform();
    g.DrawImage(e.bmp.get(), devX, devY);
    g.SetTransform(&saved);

    if (content) {
        const float inv = 1.f / scale;
        *content = RectF(dst.X + e.contentDev.X * inv, dst.Y + e.contentDev.Y * inv,
                         e.contentDev.Width * inv, e.contentDev.Height * inv);
    }
    return true;
}

bool Renderer::piece(Graphics& g, const char* name, const RectF& r, float alpha, RectF* content) {
    if (!sprites_) return false;
    UiPiece p = sprites_->ui(skin_, name);
    if (!p.valid()) return false;
    return drawPieceCached(g, p, r, alpha, scale_, content);
}

void Renderer::panel(Graphics& g, const RectF& r, uint8_t alpha, bool hit) {
    if (hit) markRegion(r);
    if (piece(g, "panel", r, alpha / 255.f)) return;
    fillRound(g, RectF(r.X + 3.f, r.Y + 5.f, r.Width, r.Height), 14.f, Color(static_cast<BYTE>(alpha / 3), 0, 0, 0));
    fillRound(g, r, 14.f, Color(alpha, 24, 26, 38));
    strokeRound(g, r, 14.f, Color(255, 86, 96, 140), 1.5f);
}

RectF Renderer::modalPanel(Graphics& g, RectF content, uint8_t alpha) {
    UiPiece frame = sprites_ ? sprites_->ui(skin_, "panel") : UiPiece{};
    if (frame.valid() && frame.fit == UiFit::Nine && frame.stretch()) {
        // 기본·그림자 패널의 보라색/녹색 안쪽 기준선. 꼭대기와 모서리 장식은 이 밖에 둔다.
        const float w = static_cast<float>(frame.bmp->GetWidth());
        const float h = static_cast<float>(frame.bmp->GetHeight());
        frame.left = frame.right = static_cast<int>(std::round(w * 0.052f));
        frame.top = static_cast<int>(std::round(h * 0.172f));
        frame.bottom = static_cast<int>(std::round(h * 0.103f));
        const float sides = static_cast<float>(frame.left + frame.right);
        const float ends = static_cast<float>(frame.top + frame.bottom);
        const float share = kBorderShare / (1.f - kBorderShare);
        const float borderScale = std::min({1.f, content.Width * share / std::max(1.f, sides),
                                                content.Height * share / std::max(1.f, ends)});
        const RectF outer(content.X - sides * borderScale * 0.5f, content.Y - ends * borderScale * 0.5f,
                          content.Width + sides * borderScale, content.Height + ends * borderScale);
        RectF inner = content;
        if (drawPieceCached(g, frame, outer, alpha / 255.f, scale_, &inner)) {
            markRegion(outer);
            return inner;
        }
    }
    markRegion(content);
    fillRound(g, content, 14.f, Color(alpha, 24, 26, 38));
    strokeRound(g, content, 14.f, Color(255, 86, 96, 140), 1.5f);
    return content;
}

void Renderer::button(Graphics& g, std::vector<UiButton>& out, const RenderContext& ctx, const RectF& r,
                      const std::string& label, UiAction action, int arg, bool enabled, bool selected, bool danger) {
    bool hover = enabled && r.Contains(PointF(ctx.mouseX, ctx.mouseY));
    // 그림이 있으면 그림으로. 눌린 느낌(selected)과 hover 는 같은 "켜진" 그림을 쓴다.
    const char* art = !enabled ? "button_off" : (selected || hover) ? "button_hover" : "button";
    RectF content = r;
    if (!piece(g, art, r, 1.f, &content)) {
        content = r;
        Color fill = !enabled ? Color(200, 48, 50, 60)
                     : selected ? Color(255, 70, 128, 214)
                     : danger ? (hover ? Color(255, 170, 70, 70) : Color(255, 132, 52, 56))
                              : (hover ? Color(255, 80, 92, 134) : Color(255, 56, 64, 94));
        fillRound(g, r, 8.f, fill);
        if (selected) strokeRound(g, r, 8.f, Color(255, 170, 210, 255), 2.f);
        else if (hover) strokeRound(g, r, 8.f, Color(255, 150, 160, 200), 1.5f);
    } else if (danger) {
        // 위험한 버튼은 그림 위에 붉은 기를 덧입혀 구분한다
        fillRound(g, r, 8.f, Color(70, 200, 60, 60));
    }
    // 글자는 장식 안쪽(content)에 놓는다. 밝은 뼈 장식 위에 글자가 올라가지 않게 한다.
    float size = r.Height >= 40.f ? 16.f : 14.f;
    if (content.Width < size * 2.f) content = r;  // 안쪽이 너무 좁으면 그냥 가운데
    text(g, label, content.X + content.Width * 0.5f, content.Y + (content.Height - size * 1.35f) * 0.5f, size,
         enabled ? kText : 0xFF7C8090, 1, true);
    UiButton b;
    b.rect = r;
    b.action = action;
    b.arg = arg;
    b.enabled = enabled;
    out.push_back(b);
    markRegion(r);
}

void Renderer::bar(Graphics& g, const RectF& r, float ratio, uint32_t color, const std::string& label) {
    ratio = std::clamp(ratio, 0.f, 1.f);
    // 채움 그림은 색으로 고른다. 체력은 적게 남으면 빨간 그림으로 바꾼다.
    const char* fillArt = color == kHpC ? (ratio <= cfg::kLowHpRatio   ? "bar_fill_low"
                                           : ratio <= cfg::kMidHpRatio ? "bar_fill_hp_mid"
                                                                       : "bar_fill_hp")
                          : color == kExpC ? "bar_fill_exp"
                          : color == kAutoC ? "bar_fill_auto"
                                            : nullptr;
    RectF track = r;
    bool framed = piece(g, "bar_frame", r, 1.f, &track);
    if (!framed) {
        fillRound(g, r, r.Height * 0.5f, Color(220, 12, 14, 20));
        track = r;
    }
    if (ratio > 0.f) {
        float visible = std::max(1.f, track.Width * ratio);
        bool drawn = false;
        if (fillArt) {
            // 값마다 텍스처를 짧게 눌러 그리면 무늬와 양끝 장식이 찌그러진다.
            // 꽉 찬 길이로 그려 놓고 보이는 만큼만 잘라서 보여 준다.
            GraphicsState st = g.Save();
            g.SetClip(RectF(track.X, track.Y, visible, track.Height), CombineModeIntersect);
            drawn = piece(g, fillArt, track);
            g.Restore(st);
        }
        if (!drawn) fillRound(g, RectF(track.X, track.Y, std::max(track.Height, visible), track.Height),
                              track.Height * 0.5f, col(color));
    }
    if (!framed) strokeRound(g, r, r.Height * 0.5f, Color(160, 0, 0, 0), 1.f);
    if (!label.empty()) {
        float size = std::max(10.f, r.Height - 3.f);
        text(g, label, r.X + r.Width * 0.5f, r.Y + (r.Height - size * 1.35f) * 0.5f, size, kText, 1, true);
    }
}

// ---------------------------------------------------------------------------
// 오버레이 전체
// ---------------------------------------------------------------------------

void Renderer::drawOverlay(Graphics& g, const Game& game, const Sprites& sprites, const RenderContext& ctx,
                           std::vector<UiButton>& out, FrameRegions* outRegions) {
    // v0.9: 이번 프레임에 쓸 UI 스킨을 정한다(드래곤마다 다를 수 있다).
    sprites_ = &sprites;
    frameCache_.beginFrame(sprites.generation());
    skin_ = game.uiSkin();
    scale_ = ctx.scale > 0.f ? ctx.scale : 1.f;
    g_regions = outRegions;
    // 큐 11번: 프레임 측정. 꺼져 있으면 아래 stage() 는 분기 하나로 끝난다.
    // 켜져 있을 때만 단계마다 Flush 한다 — GDI+ 가 모아서 처리하면 단계별 숫자가 섞인다.
    FrameProfiler& prof = frameProfiler();
    auto stage = [&](FrameStage st) {
        if (!prof.enabled()) return;
        g.Flush(Gdiplus::FlushIntentionSync);
        prof.mark(st);
    };
    if (outRegions) {
        outRegions->hit.clear();
        // 선택 화면·탑·모달이 떠 있으면 화면 전체에서 입력을 받는다(배경 클릭 방지).
        outRegions->fullScreen = game.screen() != Screen::Desktop;
    }
    struct RegionGuard {
        ~RegionGuard() { g_regions = nullptr; }
    } guard;
    out.clear();
    width_ = game.desktopBounds().w;
    height_ = game.desktopBounds().h;
    Screen sc = game.screen();
    towerListRect_ = {};
    if (sc == Screen::TowerSelect) {
        if (outRegions) outRegions->fullScreen = false;
        g_regions = nullptr;  // 변환된 선택창 외곽만 클릭 영역에 넣는다.
        drawTowerSelection(g, game, sprites, ctx, out, outRegions);
        return;
    }
    towerArtTime_ = -1.f;

    // #48: 키보드를 받는 동안 화면 전체를 살짝 어둡게 하던 표시를 없앴다. 바탕화면 전투를 시작하면
    // 키보드가 저절로 켜져서(syncKeyboard) 화면 전체에 필터를 씌운 것처럼 보였다.

    if (game.inTowerFlow()) {
        RectF a(game.arena().x, game.arena().y, game.arena().w, game.arena().h);
        fillRound(g, RectF(a.X - 6.f, a.Y - 6.f, a.Width + 12.f, a.Height + 12.f), 18.f, Color(150, 0, 0, 0));
        fillRound(g, a, 14.f, Color(225, 26, 22, 36));
        // 2026-11-25: 층의 지역 배경(1~10층 숲 입구 … 91~100층 심연). 그림이 없으면 예전처럼 격자.
        if (!drawTowerBackground(g, std::max(1, game.towerFloor()), a)) {
            Pen grid(Color(40, 140, 120, 200), 1.f);
            for (float x = a.X + 60.f; x < a.GetRight(); x += 60.f) g.DrawLine(&grid, x, a.Y, x, a.GetBottom());
            for (float y = a.Y + 60.f; y < a.GetBottom(); y += 60.f) g.DrawLine(&grid, a.X, y, a.GetRight(), y);
        }
        strokeRound(g, a, 14.f, Color(255, 150, 110, 220), 2.f);
    }

    if (game.hasDragon() || sc == Screen::Death) drawWorld(g, game, sprites, ctx);
    stage(FrameStage::World);  // 여기까지가 스프라이트(배경 띠·드래곤·적·효과)

    if (game.hasDragon()) drawStatusCard(g, game, sprites, ctx, out);
    if (sc == Screen::Tower) {
        drawTowerHud(g, game);
        drawTowerPotions(g, game, ctx, out);
    }
    // v1.0: 메뉴는 키보드 조작과 상관없이 열려 있으면 그린다. 마우스로 언제든 쓸 수 있다.
    if (sc == Screen::Desktop && game.menuOpen() && game.hasDragon()) drawMenu(g, game, ctx, out);
    drawMotionMenu(g, game, sprites, ctx, out);

    drawNotices(g, game);

    if (game.combatPaused() && !game.pauseReason().empty()) {
        RectF r(width_ * 0.5f - 300.f, height_ * 0.5f - 30.f, 600.f, 60.f);
        if (game.inTowerFlow()) r.Y = game.arena().y + game.arena().h * 0.5f - 30.f;
        panel(g, r, 220);
        text(g, "일시정지", r.X + r.Width * 0.5f, r.Y + 6.f, 16.f, kWarnC, 1, true);
        text(g, game.pauseReason(), r.X + r.Width * 0.5f, r.Y + 30.f, 14.f, kText, 1);
    }

    drawModal(g, game, sprites, ctx, out);

    if (!ctx.inputEnabled && game.needsInput()) {
        RectF r(width_ * 0.5f - 280.f, 70.f, 560.f, 40.f);
        panel(g, r, 230);
        text(g, "창 안을 눌러 고르세요.", r.X + r.Width * 0.5f, r.Y + 10.f, 15.f, kWarnC, 1,
             true);
    }
    stage(FrameStage::Ui);  // 여기까지가 UI(상태창·알림·메뉴·모달)

    // 측정 표시는 맨 마지막에, 자기 비용을 따로 떼어 센다.
    if (prof.enabled()) {
        drawFrameStats(g, prof.stats());
        stage(FrameStage::Debug);
    }
}

// ---------------------------------------------------------------------------
// 큐 11번: 프레임 측정 표시 (기본 꺼짐, 트레이 메뉴로 켠다)
// ---------------------------------------------------------------------------
// 재기만 한다 — 어떤 그리기도 고치지 않는다. 숫자는 평균·최대(ms)다.
// 자리는 왼쪽 위 고정. 상태창(오른쪽)·알림(가운데 위)과 겹치지 않는 자리를 골랐다.
void Renderer::drawFrameStats(Graphics& g, const FrameStats& st) {
    struct Line {
        const char* label;
        FrameStage stage;
    };
    static const Line kLines[] = {
        {"지우기", FrameStage::Clear},
        {"스프라이트", FrameStage::World},
        {"UI", FrameStage::Ui},
        {"측정 표시", FrameStage::Debug},
        {"ULW(합성)", FrameStage::Present},
    };
    const float rowH = 20.f;
    const int rows = static_cast<int>(sizeof(kLines) / sizeof(kLines[0]));
    RectF r(16.f, 16.f, 268.f, 98.f + rowH * (rows + 1));  // +16: UI 캐시 줄, +16: 그림 캐시 줄
    // 2026-11-20: 누를 것이 없는 표라 클릭을 아래로 통과시킨다(상호작용 없는 그림은 통과, 사용자 결정).
    panel(g, r, 232, false);

    float x0 = r.X + 14.f;
    float xAvg = r.GetRight() - 86.f;
    float xMax = r.GetRight() - 14.f;
    text(g, "프레임 측정", x0, r.Y + 10.f, 15.f, kWarnC, 0, true);

    char buf[128];
    if (st.hasAverage()) {
        std::snprintf(buf, sizeof(buf), "%.1f fps · %.2f ms", st.fps(), st.avgTotalMs());
    } else {
        std::snprintf(buf, sizeof(buf), "모으는 중 (%d 프레임)", st.window());
    }
    text(g, buf, xMax, r.Y + 12.f, 13.f, kSub, 2);

    float y = r.Y + 36.f;
    text(g, "단계", x0, y, 12.f, kSub, 0);
    text(g, "평균", xAvg, y, 12.f, kSub, 2);
    text(g, "최대", xMax, y, 12.f, kSub, 2);
    y += rowH;

    double total = st.avgTotalMs();
    for (const Line& ln : kLines) {
        FrameStats::Row row = st.row(ln.stage);
        // 전체의 40%를 넘게 먹는 단계를 눈에 띄게 한다 — "어디가 범인인가"가 이 표의 목적이다.
        bool hot = total > 0.0 && row.avgMs > total * 0.4;
        uint32_t c = hot ? kDanger : kText;
        text(g, ln.label, x0, y, 13.f, c, 0, hot);
        std::snprintf(buf, sizeof(buf), "%.2f", row.avgMs);
        text(g, buf, xAvg, y, 13.f, c, 2, hot);
        std::snprintf(buf, sizeof(buf), "%.2f", row.maxMs);
        text(g, buf, xMax, y, 13.f, kSub, 2);
        y += rowH;
    }

    std::snprintf(buf, sizeof(buf), "%.0f x %.0f · 프레임 %lld", width_, height_, st.totalFrames());
    text(g, buf, x0, y + 4.f, 12.f, kSub, 0);
    // UI 조각 캐시가 실제로 쌓이는지 사람이 볼 수 있게 한 줄 더 (큐 12번).
    // 숫자가 늘기만 하고 멈추지 않으면 키가 매 프레임 달라지고 있다는 뜻이다 — 그때는 버그다.
    std::snprintf(buf, sizeof(buf), "UI 캐시 %zu개 · %.1f MB%s", uiCacheCount(),
                  uiCacheBytes() / (1024.0 * 1024.0), cfg::kUiPieceCache ? "" : " (꺼짐)");
    text(g, buf, x0, y + 20.f, 12.f, kSub, 0);
    // 그림 캐시(FrameCache). "만드는 중"이 줄지 않고 계속 쌓이면 키가 매 프레임 달라지고 있다는 뜻이다.
    std::snprintf(buf, sizeof(buf), "그림 캐시 %zu장 · %.0f MB · 만드는 중 %zu%s", frameCache_.count(),
                  frameCache_.bytes() / (1024.0 * 1024.0), frameCache_.pending(), cfg::kFrameCache ? "" : " (꺼짐)");
    text(g, buf, x0, y + 36.f, 12.f, kSub, 0);
}

// ---------------------------------------------------------------------------
// 월드
// ---------------------------------------------------------------------------

void Renderer::drawSprite(Graphics& g, Bitmap* bmp, float cx, float cy, float height, bool flip, float flash,
                          float alpha) {
    if (!bmp || bmp->GetHeight() == 0) return;
    const float bw = static_cast<float>(bmp->GetWidth());
    const float bh = static_cast<float>(bmp->GetHeight());
    const FrameCache::Source src{bmp, 0, 0, static_cast<int>(bw), static_cast<int>(bh)};
    drawFrameCached(g, src, cx, cy, height * bw / bh, height, flip, flash, alpha);
}

void Renderer::drawSheetFrame(Graphics& g, const Sheet& sh, int frame, float cx, float cy, float height, bool flip,
                              float flash, float alpha) {
    if (!sh.bmp || sh.frames <= 0 || sh.frameH <= 0) return;
    const int f = std::clamp(frame, 0, sh.frames - 1);
    const int columns = sh.columns > 0 ? sh.columns : sh.frames;
    const auto cellOf = [&](int i) {
        return FrameCache::Source{sh.bmp, sh.frameW * (i % columns), sh.frameH * (i / columns), sh.frameW, sh.frameH};
    };
    const float w = height * static_cast<float>(sh.frameW) / static_cast<float>(sh.frameH);
    drawFrameCached(g, cellOf(f), cx, cy, w, height, flip, flash, alpha);
    // 애니메이션의 다음 두 칸을 미리 맡긴다 — 지금 칸이 이미 있으면(크기가 자리 잡았으면) 뒤 스레드가
    // 앞서 나가 있어 칸이 바뀌는 순간에도 키운 그림을 쓴다.
    int devW = 0, devH = 0;
    const InterpolationMode interp = g.GetInterpolationMode();
    if (cfg::kFrameCache && !laneRaster_ && sh.frames > 1 && frameDeviceSize(g, w, height, devW, devH) &&
        frameCache_.find(cellOf(f), devW, devH, flip, flash, interp)) {
        for (int step = 1; step <= 2; ++step)
            frameCache_.prefetch(cellOf((f + step) % sh.frames), devW, devH, flip, flash, interp);
    }
}

bool Renderer::frameDeviceSize(Graphics& g, float w, float h, int& devW, int& devH) {
    Matrix m;
    g.GetTransform(&m);
    REAL e[6];
    m.GetElements(e);
    const float ds = std::sqrt(std::fabs(e[0] * e[3] - e[1] * e[2]));
    float dw = std::fabs(w) * ds, dh = std::fabs(h) * ds;
    bool full = true;
    const float px = dw * dh;
    if (px > static_cast<float>(cfg::kFrameCacheMaxPixels)) {
        const float k = std::sqrt(static_cast<float>(cfg::kFrameCacheMaxPixels) / px);
        dw *= k;
        dh *= k;
        full = false;
    }
    devW = std::max(1, static_cast<int>(std::lround(dw)));
    devH = std::max(1, static_cast<int>(std::lround(dh)));
    return full;
}

void Renderer::drawFrameDirect(Graphics& g, const FrameCache::Source& src, float cx, float cy, float w, float h,
                               bool flip, float flash, float alpha) {
    GraphicsState st = g.Save();
    g.TranslateTransform(cx, cy);
    if (flip) g.ScaleTransform(-1.f, 1.f);
    ColorMatrix cm = {{{1.f, 0.f, 0.f, 0.f, 0.f},
                       {0.f, 1.f, 0.f, 0.f, 0.f},
                       {0.f, 0.f, 1.f, 0.f, 0.f},
                       {0.f, 0.f, 0.f, alpha, 0.f},
                       {flash, flash, flash, 0.f, 1.f}}};
    ImageAttributes ia;
    if (alpha != 1.f || flash != 0.f) ia.SetColorMatrix(&cm, ColorMatrixFlagsDefault, ColorAdjustTypeBitmap);
    ia.SetWrapMode(WrapModeTileFlipXY);  // 칸 경계에서 옆 칸 픽셀이 번지지 않게 한다
    g.DrawImage(src.bmp, RectF(-w * 0.5f, -h * 0.5f, w, h), static_cast<REAL>(src.x), static_cast<REAL>(src.y),
                static_cast<REAL>(src.w), static_cast<REAL>(src.h), UnitPixel, &ia);
    g.Restore(st);
}

void Renderer::drawFrameCached(Graphics& g, const FrameCache::Source& src, float cx, float cy, float w, float h,
                               bool flip, float flash, float alpha) {
    if (!src.bmp || alpha <= 0.004f || w <= 0.f || h <= 0.f) return;
    if (!cfg::kFrameCache) return drawFrameDirect(g, src, cx, cy, w, h, flip, flash, alpha);

    int devW = 0, devH = 0;
    const bool fullRes = frameDeviceSize(g, w, h, devW, devH);
    Matrix m;
    g.GetTransform(&m);
    REAL e[6];
    m.GetElements(e);
    // 회전·뒤집기가 없는 보통 화면이면 장치 좌표에 정수로 찍는다(가장 빠르다).
    const bool axisAligned = fullRes && std::fabs(e[1]) < 1e-5f && std::fabs(e[2]) < 1e-5f && e[0] > 0.f && e[3] > 0.f;

    ImageAttributes fade;
    const bool faded = alpha < 0.996f;
    if (faded) {
        ColorMatrix cm = {{{1.f, 0.f, 0.f, 0.f, 0.f},
                           {0.f, 1.f, 0.f, 0.f, 0.f},
                           {0.f, 0.f, 1.f, 0.f, 0.f},
                           {0.f, 0.f, 0.f, alpha, 0.f},
                           {0.f, 0.f, 0.f, 0.f, 1.f}}};
        fade.SetColorMatrix(&cm, ColorMatrixFlagsDefault, ColorAdjustTypeBitmap);
    }

    const bool fastLane=laneRaster_ && axisAligned &&
        g.GetInterpolationMode()==InterpolationModeBilinear && devW*devH<=480000;
    if(fastLane && !g.IsVisible(RectF(cx-w*.5f,cy-h*.5f,w,h))) return;
    Bitmap* scaled=fastLane?frameCache_.laneFrame(src,devW,devH,flip,flash):
        frameCache_.find(src,devW,devH,flip,flash,g.GetInterpolationMode());
    if (scaled) {
        if (axisAligned) {
            const float dcx = e[0] * cx + e[2] * cy + e[4];
            const float dcy = e[1] * cx + e[3] * cy + e[5];
            const INT x0 = static_cast<INT>(std::floor(dcx - devW * 0.5f + 0.5f));
            const INT y0 = static_cast<INT>(std::floor(dcy - devH * 0.5f + 0.5f));
            g.ResetTransform();
            g.DrawImage(scaled, Rect(x0, y0, devW, devH), 0, 0, devW, devH, UnitPixel, faded ? &fade : nullptr);
            g.SetTransform(&m);
            return;
        }
        // 회전이 있거나(숨결) 상한에 걸려 늘려야 하면 최근접으로 붙인다. 1:1 이면 원본 픽셀 그대로다.
        const InterpolationMode saved = g.GetInterpolationMode();
        g.SetInterpolationMode(InterpolationModeNearestNeighbor);
        g.DrawImage(scaled, RectF(cx - w * 0.5f, cy - h * 0.5f, w, h), 0.f, 0.f, static_cast<REAL>(devW),
                    static_cast<REAL>(devH), UnitPixel, faded ? &fade : nullptr);
        g.SetInterpolationMode(saved);
        return;
    }

    // 키운 그림이 아직 없다 — 잘라 둔 칸을 대신 그린다. 긴 시트를 통째로 다루지 않으니 그것만으로도 빠르고,
    // 작은 그림은 양선형(예전과 같은 모양), 큰 그림은 최근접(한두 프레임만 조금 거칠다)으로 그린다.
    Bitmap* cell = frameCache_.cell(src);
    if (!cell) return drawFrameDirect(g, src, cx, cy, w, h, flip, flash, alpha);
    const InterpolationMode saved = g.GetInterpolationMode();
    const bool smooth = static_cast<size_t>(devW) * devH <= cfg::kFrameCacheSmoothFallbackPixels;
    g.SetInterpolationMode(smooth ? saved : InterpolationModeNearestNeighbor);
    drawFrameDirect(g, FrameCache::Source{cell, 0, 0, src.w, src.h}, cx, cy, w, h, flip, flash, alpha);
    g.SetInterpolationMode(saved);
}

// Short ballistic debris rendered directly at the ground anchor.
static void drawSoulfireDebris(Graphics& g, Vec2 anchor, float size, float progress, bool landing, int seed) {
    if (progress < 0.f || progress >= 1.f || size <= 0.f) return;
    const float fade = 1.f - progress;
    const Color hue = landing ? Color(188, 172, 139) : Color(112, 244, 221);
    for (int i = 0; i < 9; ++i) {
        const int pattern = (i * 7 + seed * 3) % 11;
        const float direction = i % 2 ? -1.f : 1.f;
        const float spread = (0.11f + 0.036f * pattern) * size;
        const float x = anchor.x + direction * spread * (0.14f + progress);
        const float y = anchor.y - spread * 2.1f * progress * fade;
        const float chip = size * (0.018f + 0.003f * (pattern % 4));
        SolidBrush brush(Color(static_cast<BYTE>(185.f * fade), hue.GetR(), hue.GetG(), hue.GetB()));
        PointF points[] = {{x - chip, y + chip * 0.3f}, {x + chip * direction, y - chip},
                           {x + chip, y + chip * 0.45f}};
        g.FillPolygon(&brush, points, 3);
    }
}

namespace {
struct SoulfireAnchors {
    Vec2 wingTip, tornMembrane, mouth;
};

// Source coordinates in the 256px body cells, starting at zero-based frame 8.
const SoulfireAnchors kSoulfireAnchors[] = {
    {{51,111},{65,147},{186,134}}, {{44,132},{66,157},{180,110}},
    {{46,136},{62,153},{182,108}}, {{48,117},{67,142},{186,111}},
    {{43,136},{61,161},{183,119}}, {{50,121},{65,148},{195,117}},
    {{61,152},{75,174},{184,112}}, {{62,160},{76,180},{191,126}},
    {{85,67},{101,110},{194,123}}, {{84,78},{103,115},{194,140}},
    {{74,66},{95,101},{193,141}}, {{73,66},{93,104},{193,148}},
    {{74,49},{96,95},{192,149}}, {{61,71},{87,101},{192,149}},
    {{45,91},{73,112},{192,149}}, {{41,111},{67,125},{192,149}},
    {{90,164},{99,176},{192,149}}, {{101,177},{106,191},{192,149}},
    {{50,108},{77,132},{192,149}}, {{53,81},{80,105},{192,149}},
    {{49,72},{77,91},{192,149}}, {{78,54},{95,99},{192,149}},
    {{84,68},{102,110},{187,124}}, {{42,110},{65,137},{196,116}},
    {{60,88},{72,123},{196,116}}, {{52,94},{75,129},{194,117}},
    {{65,112},{83,140},{199,151}}, {{48,85},{68,131},{193,123}},
};

// Tail tips in the same source cells as kSoulfireAnchors.
const Vec2 kSoulfireTailTips[] = {
    {26,205}, {12,207}, {28,200}, {26,193}, {23,201}, {21,184},
    {42,211}, {19,127}, {16,127}, {38,135}, {42,135}, {41,135},
    {29,136}, {28,135}, {28,135}, {38,142}, {27,134}, {28,133},
    {26,134}, {28,135}, {28,133}, {28,134}, {38,136}, {20,170},
    {20,160}, {17,180}, {19,172}, {18,183},
};
static_assert(std::size(kSoulfireTailTips) == std::size(kSoulfireAnchors));
}

void Renderer::drawSoulfireBodyVfx(Graphics& g, const DragonActor& d, const Sprites& sprites,
                                   const std::string& key, int frame, Vec2 center, float size,
                                   bool flip, bool front) {
    const SkillCast& cast = *d.skillCast;
    const Vec2 earlyMouth[] = {{185,157}, {193,151}, {198,131}, {187,158},
                                {213,157}, {198,136}, {194,157}, {188,154}};
    if (frame < 0 || frame >= 8 + static_cast<int>(std::size(kSoulfireAnchors))) return;
    const bool early = frame < 8;
    const SoulfireAnchors& anchors = kSoulfireAnchors[std::max(0, frame - 8)];
    const float sign = flip ? -1.f : 1.f;
    const float unit = size / 256.f;
    const auto worldPoint = [&](Vec2 p) {
        return center + Vec2{sign * (p.x - 128.f) * unit, (p.y - 128.f) * unit};
    };
    const float age = cast.elapsed;
    const float launch = age / cast.fxTime;
    const float flight = age - cast.fxTime;
    const float wingAlpha = std::clamp((launch - .59f) / .25f, 0.f, 1.f) *
                            std::clamp(1.f - (flight - kSoulfireBreathDuration) / .19f, 0.f, 1.f);
    const Sheet mote = sprites.fxSheet(key, "soulfire_mote");
    if (!early && wingAlpha > 0.f) {
        const Sheet wing = sprites.fxSheet(key, front ? "soulfire_wing_front" : "soulfire_wing");
        const float speed = d.stats.speed * cfg::kIdleFlySpeed *
                            (d.hasteTime > 0.f ? 1.f + d.hasteSpeed : 1.f);
        const float stretch = std::clamp(speed / 230.f, .75f, 1.45f);
        if (front && wing.bmp) {
            const Vec2 flank = worldPoint({(anchors.tornMembrane.x + anchors.mouth.x) * .5f - 19.f,
                                          (anchors.tornMembrane.y + anchors.mouth.y) * .5f + 15.f});
            const float extent = size * .62f;
            markRegion(RectF(flank.x - extent * .5f, flank.y - extent * .5f, extent, extent), 3.f);
            drawSheetFrame(g, wing, animFrame(age, 20.f, wing.frames, true),
                           flank.x, flank.y, extent, flip, 0.f, wingAlpha * .56f);
        }
        for (int i = 0; i < 2; ++i) {
            const Vec2 wingRoot = anchors.wingTip * .65f + anchors.tornMembrane * .35f;
            const Vec2 attachment = i == 0 ? wingRoot : kSoulfireTailTips[frame - 8];
            const Vec2 anchor = worldPoint(attachment + Vec2{i == 0 ? 24.f : 36.f, 0.f});
            const float extent = size * (i == 0 ? .80f : .62f);
            if (!front && wing.bmp) {
                markRegion(RectF(anchor.x - extent * stretch, anchor.y - extent * .5f,
                                 extent * stretch * 2.f, extent), 3.f);
                const auto state = g.Save();
                g.TranslateTransform(anchor.x, anchor.y);
                g.ScaleTransform(stretch, i == 0 ? 1.f : .74f);
                drawSheetFrame(g, wing, animFrame(age + i * .17f, 20.f, wing.frames, true),
                               -sign * .34f * extent, 0.f, extent, flip, 0.f,
                               wingAlpha * (i == 0 ? .95f : .76f));
                g.Restore(state);
            }
            for (int j = 0; front && mote.bmp && j < 5; ++j) {
                const float phase = std::fmod(age * (2.3f + .18f * j) + j * .218f + i * .37f, 1.f);
                const Vec2 ember = anchor + Vec2{-sign * extent * stretch * phase,
                                                extent * phase * .22f * std::sin(j * 2.4f + age * 7.f)};
                const float emberSize = size * .095f;
                markRegion(RectF(ember.x - emberSize * .5f, ember.y - emberSize * .5f,
                                 emberSize, emberSize), 2.f);
                drawSheetFrame(g, mote, animFrame(age, 20.f, mote.frames, true),
                               ember.x, ember.y, emberSize, flip, 0.f,
                               wingAlpha * (1.f - phase) * .85f);
            }
        }
    }

    const Vec2 mouth = worldPoint(early ? earlyMouth[frame] : anchors.mouth);
    const float gather = std::clamp((launch - .10f) / .90f, 0.f, 1.f);
    const float release = std::clamp(1.f - flight / .13f, 0.f, 1.f);
    if (gather <= 0.f || release <= 0.f || (front && flight >= 0.f)) return;

    const Sheet layer = sprites.fxSheet(key, front ? "soulfire_core" : "soulfire_orbit");
    if (!layer.bmp) return;
    const float extent = size * (front ? (.10f + .26f * gather) : (.66f - .22f * gather));
    const float opacity = release * std::min(gather * (front ? 1.55f : 3.5f), 1.f);
    markRegion(RectF(mouth.x - extent, mouth.y - extent, extent * 2.f, extent * 2.f), 3.f);
    const auto state = g.Save();
    g.TranslateTransform(mouth.x, mouth.y);
    g.ScaleTransform(sign, 1.f);
    if (!front) g.RotateTransform(270.f * gather);
    drawSheetFrame(g, layer, animFrame(age, 20.f, layer.frames, true),
                   0.f, 0.f, extent, false, 0.f, opacity);
    g.Restore(state);
}

namespace {
struct RecallDrawRoute { Vec2 origin, landing; float sx, sy; };
RecallDrawRoute recallDrawRoute(const DemonRecallFlight& cast) {
    const float sign = cast.facingLeft ? -1.f : 1.f;
    const float scale = recallArt::artToWorld * cast.scale;
    const float length = distance(cast.from,cast.to);
    const float offset = std::min(recallArt::bodyPivotOffset * scale, length * .27f);
    return {cast.from + Vec2{sign*offset,cfg::kDragonRadius},
            cast.to + Vec2{-sign*offset,cfg::kDragonRadius},
            offset / recallArt::bodyPivotOffset, scale};
}
}

bool Renderer::drawRecallLayer(Graphics& g, const Sprites& sprites, const char* key, int frame, Vec2 anchor,
                               Vec2 pivot, float sx, float sy, bool flip, float alpha, float flash, bool dirty) {
    const auto* track = sprites.fxTrack(std::string("demon_recall_")+key);
    if (!track || frame < 0 || static_cast<size_t>(frame) >= track->size()) return false;
    const auto& tile = (*track)[frame];
    if (!tile.bitmap || alpha < .005f) return true;
    const float x = anchor.x + (tile.x+tile.w*.5f-pivot.x)*sx*(flip?-1.f:1.f);
    const float y = anchor.y + (tile.y+tile.h*.5f-pivot.y)*sy;
    const float w = tile.w*sx, h = tile.h*sy;
    const RectF rect(x-w*.5f,y-h*.5f,w,h);
    if (!g.IsVisible(rect)) return true;
    if (dirty) markRegion(rect, 4.f);
    drawFrameDirect(g,{tile.bitmap.get(),0,0,tile.w,tile.h},x,y,w,h,flip,flash,alpha);
    return true;
}

void Renderer::drawWingAtlas(Graphics& g,const Sprites& sprites,const steelWingGust::Atlas& a,int frame,
                             float x,float y,float sx,float sy,bool flip,float opacity) {
    if(frame<0 || frame>=a.frames) return;
    const auto* track=sprites.fxTrack(a.key);
    if(!track || frame>=static_cast<int>(track->size())) return;
    const auto& tile=(*track)[frame];
    if(!tile.bitmap) return;
    const float w=tile.w*sx,h=tile.h*sy;
    const float cx=x+(tile.x+tile.w*.5f-a.px)*sx*(flip?-1.f:1.f),cy=y+(tile.y+tile.h*.5f-a.py)*sy;
    const RectF rect(cx-w*.5f,cy-h*.5f,w,h);
    if(!g.IsVisible(rect)) return;
    markRegion(rect,2.f);
    drawFrameCached(g,{tile.bitmap.get(),0,0,tile.w,tile.h},cx,cy,w,h,flip,0.f,opacity);
}

void Renderer::drawReforgeZones(Graphics& g,const World& w,const Sprites& sprites,bool front) {
    const auto draw = [&](const DragonActor& d) {
        if (!d.alive || !d.reforge) return;
        const auto& f = *d.reforge;
        const float x=f.position.x, y=f.position.y+cfg::kDragonRadius;
        const float heat=static_cast<float>(f.heat)/steelReforge::maxHeat;
        const float sx=f.radius/110.4f;
        const float rise=f.radius/178.f;
        const float ramp=std::clamp(f.age/.26f,0.f,1.f);
        const float tail=std::clamp((f.age-f.duration)/steelReforge::cooling,0.f,1.f);
        if (!front && f.age < f.duration) {
            // The side-view decal is foreshortened independently of the world-space heal test.
            constexpr float groundProjection=.046f;
            const float sy=f.radius*groundProjection/29.f;
            drawWingAtlas(g,sprites,reforgeArt::ring,0,x,y,f.radius/146.f,sy,false,
                ramp*(.83f+.17f*heat)*std::clamp((f.duration-f.age)/.16f,0.f,1.f));
        }
        const auto& layer=front?reforgeArt::front:reforgeArt::rear;
        const int frame=std::min(layer.frames-1,static_cast<int>(f.age*steelReforge::fps));
        // Stronger foreground and rear vapor still use the same two authored passes.
        const float opacity=(front?.60f+.32f*heat:.72f+.26f*heat)*(1.f-tail*tail);
        // Hue changes on the current cropped vapor cel only. The ring, model and weld stay intact.
        // Reuse the two existing smoke draws; do not bake seven copies of the atlas.
        const auto* track=sprites.fxTrack(layer.key);
        if (!track || frame<0 || frame>=static_cast<int>(track->size())) return;
        const auto& tile=(*track)[frame];
        if (!tile.bitmap || opacity < .01f) return;
        const float sy=rise*(.69f+.41f*heat)*(front?1.72f:1.30f);
        const float width=tile.w*sx, height=tile.h*sy;
        const RectF dest(x+(tile.x-layer.px)*sx,y+(tile.y-layer.py)*sy,width,height);
        if (!g.IsVisible(dest)) return;
        // The hue shift preserves luma before the warm emission boost.
        // Level 0 is the original frame. Cooling restores its original painted tones.
        // Limit the hue rotation so the hottest smoke stays warm amber, not olive.
        constexpr float shiftByHeat[]={0.f,.085f,.18f,.25f,.29f,.325f,.36f};
        static_assert(sizeof(shiftByHeat)/sizeof(shiftByHeat[0])==steelReforge::maxHeat+1);
        const float toGold=shiftByHeat[std::clamp(f.heat,0,steelReforge::maxHeat)]*(1.f-tail*tail);
        constexpr float redToGreen=.2126f/.7152f;
        const float emission=front?1.28f:1.24f;
        ColorMatrix colors={{{emission*(1.f-toGold),emission*redToGreen*toGold,0.f,0.f,0.f},
                            {emission*toGold,emission*(1.f-redToGreen*toGold),0.f,0.f,0.f},
                            {0.f,0.f,emission,0.f,0.f},
                            {0.f,0.f,0.f,opacity,0.f},
                            {0.f,0.f,0.f,0.f,1.f}}};
        ImageAttributes attrs;
        attrs.SetColorMatrix(&colors,ColorMatrixFlagsDefault,ColorAdjustTypeBitmap);
        attrs.SetWrapMode(WrapModeTileFlipXY);
        markRegion(dest,2.f);
        g.DrawImage(tile.bitmap.get(),dest,0.f,0.f,static_cast<float>(tile.w),
                    static_cast<float>(tile.h),UnitPixel,&attrs);
    };
    draw(w.dragon());
    for (const auto& ally:w.party()) draw(ally.actor);
}

void Renderer::drawReforgeWeld(Graphics& g,const DragonActor& d,const Sprites& sprites,float scale) {
    if (!d.alive || !d.reforge || d.flying || !steelReforge::inside(*d.reforge,d.pos)) return;
    const auto& f=*d.reforge;
    const bool spark=f.pulseAge<steelReforge::pulseLife;
    if (f.age>=f.duration && !spark) return;
    const float axis=d.facing.x < 0.f ? -1.f : 1.f;
    const float h=cfg::kDragonRadius*3.f*scale*speciesDef(d.species).anims[static_cast<int>(d.anim)].renderScale;
    const float warm=static_cast<float>(f.heat)/steelReforge::maxHeat;
    const float x=d.pos.x+axis*h*.098f, y=d.pos.y+cfg::kDragonRadius-h*(.282f+.018f*warm);
    drawWingAtlas(g,sprites,reforgeArt::weld,std::min(7,1+f.heat),x,y,h/153.f,h/153.f,axis<0.f,
        .40f+.53f*warm);
    if (spark)
        drawWingAtlas(g,sprites,reforgeArt::weld,8+static_cast<int>(f.pulseAge*steelReforge::fps),
            x,y,h/153.f,h/153.f,axis<0.f,.65f+.35f*warm);
}

void Renderer::drawReforgeHeat(Graphics& g,const DragonActor& d,float above) {
    if (!d.reforge || d.reforge->age>=d.reforge->duration) return;
    const auto& f=*d.reforge;
    const bool inside=!d.flying && steelReforge::inside(f,d.pos);
    for (int i=0;i<steelReforge::maxHeat;++i) {
        const float x=d.pos.x-22.f+8.f*i;
        fillRound(g,RectF(x,above,5.f,2.5f),1.f,i<f.heat
            ? Color(inside?255:120,255,150+i*13,55) : Color(155,87,61,59));
    }
    markRegion(RectF(d.pos.x-25.f,above-2.f,50.f,7.f));
}

void Renderer::drawWingWake(Graphics& g,const World& w,const Sprites& sprites) {
    for(const auto& p:w.projectiles()) if(p.wingGust) {
        const auto& f=*p.wingGust;
        // The authored wake still has visible pixels at the projectile's visual cutoff.
        // Fade the silhouette to zero without changing the front or the burn clock.
        const float tail=std::clamp((steelWingGust::fxLife-p.t)/.42f,0.f,1.f);
        const float opacity=tail*tail*(3.f-2.f*tail);
        drawWingAtlas(g,sprites,steelWingGust::wake,static_cast<int>(p.t*steelWingGust::fps),
            p.pos.x,p.pos.y+cfg::kDragonRadius,f.length/545.f,.75f*f.scale,f.direction<0.f,opacity);
    }
}

void Renderer::drawDragon(Graphics& g, const DragonActor& d, const Sprites& sprites, float time, float x, float y,
                          float height, bool preview, bool showBody, bool effects, double effectTime) {
    if(!preview && d.alive && d.defenseHurricane) {
        if(!showBody) return;
        const auto& sp=speciesDef(d.species);
        const auto motion=d.moving?AnimState::Move:AnimState::Idle;
        auto resolved=motion;
        auto sheet=sprites.sheet(sp.key,motion,&resolved);
        if(d.awakened) {
            auto alternate=sprites.sheet(sp.key+":awakened",motion,&resolved);
            if(alternate.bmp) sheet=alternate;
            else sheet=sprites.sheet(sp.key,motion,&resolved);
        }
        if(!sheet.bmp || sheet.frames<=0) return;
        const auto& pose=sp.anims[static_cast<int>(resolved)];
        const float size=height*(d.awakened?kAwakenedBodyScale:pose.renderScale);
        const float cy=y-(240.f/256.f-.5f)*(size-height);
        const auto f=animFrame(d.animTime,pose.fps,sheet.frames,true);
        drawSheetFrame(g,sheet,f,x,cy,size,sp.flipAllowed && d.facing.x<0.f,
                       d.hitFlash>0.f?.25f:0.f,1.f);
        markRegion(RectF(x-size*.5f,cy-size*.5f,size,size),4.f);
        return;
    }
    if (!preview && d.alive && d.skillCast && d.skillCast->skill >= 0) {
        const auto& def = speciesDef(d.species);
        if (d.skillCast->skill < static_cast<int>(def.skills.size()) &&
            def.skills[d.skillCast->skill].steelWingGust && sprites.fxTrack(steelWingGust::cast.key)) {
            if (showBody) {
                const float normalHeight = height * def.anims[static_cast<int>(AnimState::Idle)].renderScale;
                drawWingAtlas(g,sprites,steelWingGust::cast,static_cast<int>(d.skillCast->elapsed*steelWingGust::fps),
                    x,y+(240.f/256.f-.5f)*height,normalHeight/225.f,normalHeight/225.f,d.skillCast->facingLeft);
            }
            return;
        }
    }
    const auto drawRunestones = [&](Vec2 pivot, float h, bool left, float opacity, bool front) {
        if (preview || !effects || !d.alive || d.abyssLedger.marks == 0) return;
        const auto sheet = sprites.fxSheet("demon", "runestones");
        if (!sheet.bmp) return;
        const SkillCast* cast = d.skillCast && d.skillCast->redLaw ? &*d.skillCast : nullptr;
        if (cast && cast->elapsed + .000001f >= abyss::runeHandoff) return;
        for (int i = 0; i < std::min(d.abyssLedger.marks, abyss::cap); ++i) {
            const auto k = static_cast<std::size_t>(i);
            const auto rune = static_cast<std::size_t>(abyss::runeOrder[k]);
            if ((rune == 0 || rune == 5) == front) continue; // back and far wing behind the model
            const float age = d.abyssLedger.runeAge[k];
            const float birth = cast ? 1.f : std::clamp(age / .26f, 0.f, 1.f);
            const float tick = static_cast<float>(effectTime >= 0.0 ? effectTime : time);
            const float bob = .013f * std::sin((cast ? tick - cast->elapsed : tick) * 2.35f + i * 1.19f);
            const Vec2 local = abyss::runePin(rune, cast ? cast->facingLeft : left);
            const Vec2 a = pivot + (local * (.68f + .32f*birth) + Vec2{0.f, bob + (1.f-birth)*.07f})*h;
            Vec2 center = a;
            float spriteH = h * (.075f + .047f*birth);
            if (cast) {
                const auto& mark = *cast->redLaw;
                const Vec2 b = mark.center + abyss::runeSeats[rune]*mark.radius;
                const float delay = .011f * static_cast<float>(i%3);
                const float u = (cast->elapsed-delay)/(abyss::runeHandoff-delay);
                center = abyss::runeRoute(a,b,u,h*.12f);
                spriteH += (mark.radius*.051f - spriteH)*std::clamp(u,0.f,1.f);
                for (int j=3; j>=1; --j) {
                    if (u <= .05f*j || u >= .99f) continue;
                    const Vec2 p = abyss::runeRoute(a,b,u-.072f*j,h*.12f);
                    drawSheetFrame(g,sheet,static_cast<int>(rune),p.x,p.y,spriteH*(1.f-.12f*j),
                        false,0.f,opacity*.16f*(4-j)*std::sin(std::clamp(u,0.f,1.f)*3.14159265f));
                    markRegion(RectF(p.x-spriteH*.5f,p.y-spriteH*.5f,spriteH,spriteH),2.f);
                }
            }
            const float burst = cast ? 0.f : std::max(0.f,1.f-age/.32f);
            const float phase = (d.abyssLedger.runeAge.back() - .14f - .028f*i)/.14f;
            const float full = !cast && d.abyssLedger.full() ? std::max(0.f,1.f-std::abs(phase))*.78f : 0.f;
            const float flare = std::max(burst,full);
            if (flare > .02f && birth > 0.f) {
                const float rr = spriteH*(.40f + .17f*flare);
                fillCircle(g,center.x,center.y,rr,Color(static_cast<BYTE>(65.f*flare*birth*opacity),238,39,23));
            }
            drawSheetFrame(g,sheet,static_cast<int>(rune),center.x,center.y,spriteH,
                           false,.17f*flare,opacity*birth);
            markRegion(RectF(center.x-spriteH*.65f,center.y-spriteH*.65f,spriteH*1.3f,spriteH*1.3f),2.f);
        }
    };
    if (!preview && d.alive && d.recallFlight && sprites.fxTrack("demon_recall_entry") &&
        sprites.fxTrack("demon_recall_exit")) {
        const auto& cast = *d.recallFlight;
        const auto route = recallDrawRoute(cast);
        const auto& atlas = cast.emerged ? recallArt::exit : recallArt::entry;
        if (showBody && (cast.emerged || cast.elapsed < demonRecall::flightStart)) {
            const float t = cast.emerged ? cast.elapsed-demonRecall::emerge : cast.elapsed;
            const int cel = recallArt::frame(atlas,t);
            const float bodyScale = route.sy * recallArt::bodySizeRatio;
            Vec2 pivot = cast.emerged ? route.landing : route.origin;
            const float sign = cast.facingLeft ? -1.f : 1.f;
            const float standing = cast.emerged ? std::clamp((cel-7.f)/5.f,0.f,1.f)
                                               : 1.f-std::clamp((cel-6.f)/10.f,0.f,1.f);
            const float portalToBody = cast.emerged ? 130.5f : 129.5f;
            pivot.x += sign * (cast.emerged ? -1.f : 1.f) *
                (portalToBody*bodyScale - recallArt::bodyPivotOffset*route.sx) * standing;
            drawRecallLayer(g,sprites,atlas.key,cel,pivot,{atlas.pivotX,atlas.pivotY+14.f},
                            bodyScale,bodyScale,cast.facingLeft,d.invuln > 0.f ? .55f : 1.f,
                            d.hitFlash > 0.f ? .25f : 0.f);
        }
        return;
    }
    if (!preview && d.alive && d.skillCast && d.skillCast->blackwind &&
        sprites.fxSheet("demon", "blackwind_body").bmp) {
        const auto& cast = *d.skillCast;
        const int frame = demonBlackwind::frame(cast.elapsed);
        const float scale = demonBlackwind::actorPixelsToWorld * .90f *
            height / (cfg::kDragonRadius * 3.f);  // 340px cast width -> idle's ~122px on screen
        const Vec2 anchor{x, y + (240.f / 256.f - .5f) * height};
        const float opacity = d.invuln > 0.f ? .55f : 1.f;
        const float runeH = height * 1.308f;
        const Vec2 runePivot{x, anchor.y - .4375f*runeH};
        drawRunestones(runePivot,runeH,cast.facingLeft,opacity,false);
        if (effects) drawBlackwindLayer(g, sprites, 6, frame, anchor, scale, cast.facingLeft);
        if (showBody) drawBlackwindLayer(g, sprites, 8, frame, anchor, scale, cast.facingLeft,
                                         opacity, d.hitFlash > 0.f ? .25f : 0.f);
        if (effects) drawBlackwindLayer(g, sprites, 7, frame, anchor, scale, cast.facingLeft);
        drawRunestones(runePivot,runeH,cast.facingLeft,opacity,true);
        return;
    }
    const bool soulfire = !preview && d.skillCast && d.skillCast->soulfireCastId;
    const CarpetCast* bombing = !preview && d.alive && d.carpetCast ? &*d.carpetCast : nullptr;
    const SpeciesDef& sp = speciesDef(d.species);
    bool flip = sp.flipAllowed && d.facing.x < 0.f;
    float alpha = (!preview && d.invuln > 0.f) ? 0.55f : 1.f;
    // v1.5: 맞았을 때 번쩍임을 낮췄다(0.6 -> 0.25). 전에는 그림이 안 보일 만큼 밝았다.
    float flash = (!preview && d.hitFlash > 0.f) ? 0.25f : 0.f;

    // 시트 애니메이션이 있으면 그것으로 그린다(v0.2). 미리보기는 항상 대기 동작.
    AnimState state = preview ? AnimState::Idle : bombing ? AnimState::Fly : d.anim;
    const SkillDef* breath = !preview && d.breath ? &sp.skills[static_cast<size_t>(d.breath->skill)] : nullptr;
    const Sheet breathBody = breath ? sprites.breathBody(sp, *breath) : Sheet{};
    const bool breathing = breathBody.bmp != nullptr;
    const float gateFrame = d.furnaceGate ? d.furnaceGate->elapsed * furnaceGate::fps : -1.f;
    const bool gateCast = !preview && d.alive && !breathing && !bombing &&
        state != AnimState::Hit && state != AnimState::Death &&
        gateFrame >= 0.f && gateFrame < furnaceGate::castPoseEnd;
    const bool emberCast = !preview && d.alive && d.emberSweep && !breathing &&
        d.emberSweep->elapsed < emberSweep::poseEnd;
    if (gateCast || emberCast) state = AnimState::Attack;
    if (emberCast) flip = sp.flipAllowed && d.emberSweep->left;
    if (breathing) state = AnimState::Attack;
    AnimState sheetState = state;
    Sheet sh = breathing ? breathBody : sprites.sheet(sp.key, state, &sheetState);
    // v1.4: 스킬 전용 본체 모션이 재생 중이고 그 시트가 있으면 공용 attack 대신 그것을 쓴다.
    // 시트가 없으면 아래에서 공용 attack(sh)으로 그려진다 — 데이터만 있고 그림이 없어도 괜찮다.
    const AnimDef* skillAnim = nullptr;
    if (breathing) {
        flip = sp.flipAllowed && d.breath->facingLeft;
        if (breath->usesUmbralBreath()) skillAnim = &breath->motionAnim;
    }
    if (!preview && !breathing && d.skillMotion >= 0 && d.skillMotion < static_cast<int>(sp.skills.size())) {
        const SkillDef& sk = sp.skills[static_cast<size_t>(d.skillMotion)];
        Sheet ms = sprites.skillSheet(sp.key, sk.motion);
        if (ms.bmp) {
            sh = ms;
            skillAnim = &sk.motionAnim;
        }
    }
    const bool riftPose = !preview && d.alive && d.riftLash && d.riftLash->casterPose &&
        state == AnimState::Attack && !d.skillCast && !skillAnim && !breathing;
    if (riftPose) {
        const Sheet cast = sprites.fxSheet(sp.key, "demon_rift_body_cast");
        if (cast.bmp) { sh = cast; sheetState = state; }
        flip = sp.flipAllowed && d.riftLash->facingLeft;
    }
    const bool backdraftPose = breath && breath->demonBackdraft && d.alive &&
        state == AnimState::Attack && sprites.fxSheet(sp.key, "demon_rift_body_cast").bmp;
    if (backdraftPose) {
        sh = sprites.fxSheet(sp.key, "demon_rift_body_cast");
        sheetState = state;
        flip = sp.flipAllowed && d.breath->facingLeft;
    }
    const bool boneShotMotion = skillAnim && d.skillMotion >= 0 && sp.skills[d.skillMotion].boneShot;
    AnimDef awakenedAnim{};
    const bool showAwakened = !preview && d.alive && d.awakened && !breathing && !soulfire &&
        (!skillAnim || (d.skillMotion >= 0 && !sp.skills[d.skillMotion].spectralCleave &&
                        !sp.skills[d.skillMotion].ultimate));
    if (showAwakened && !boneShotMotion) {
        AnimState resolved = state;
        const Sheet alternate = sprites.sheet(sp.key + ":awakened", state, &resolved);
        if (alternate.bmp) {
            sh = alternate;
            awakenedAnim.fps = resolved == AnimState::Move ? 7.5f : resolved == AnimState::Attack ? 24.f : 3.f;
            awakenedAnim.loop = resolved != AnimState::Attack;
            awakenedAnim.renderScale = kAwakenedBodyScale;
            skillAnim = &awakenedAnim;
        }
    }
    bool animated = sh.bmp != nullptr && sh.frames > 1;

    // 시트가 여러 칸이면 그림 자체가 움직이므로 위아래 흔들기를 하지 않는다.
    float bob = (animated || !sp.idleBob) ? 0.f : std::sin(time * (d.moving ? 9.f : 3.f)) * (d.moving ? 4.f : 2.5f);
    float cy = y + bob - (bombing ? carpet::lift(bombing->time, height / (cfg::kDragonRadius * 3.f)) : 0.f);

    // 그림자. 날고 있으면 작고 옅게 그려 공중에 떠 있는 것을 알린다.
    if (showBody) {
        float shrink = (!preview && d.flying) ? 0.6f : 1.f;
        if (soulfire) {
            const SkillCast& cast = *d.skillCast;
            const float flightEnd = cast.fxTime + kSoulfireBreathDuration;
            const float landing = cast.lockTime - flightEnd;
            shrink = 1.f - 2.2f * soulfireLift(cast.elapsed, cast.fxTime, landing, 1.f);
            const float footY = y + (240.f / 256.f - 0.5f) * height;
            const float push = (cast.elapsed / cast.fxTime - 0.44f) / 0.5f;
            const float contact = ((cast.elapsed - flightEnd) / landing - 0.72f) / 0.28f;
            if (effects) {
                drawSoulfireDebris(g, {x, footY}, height * 0.65f, push, true, 1);
                drawSoulfireDebris(g, {x, footY}, height, contact, true, 2);
            }
        }
        BYTE a = static_cast<BYTE>(70 * alpha * (soulfire ? shrink : (shrink < 1.f ? 0.55f : 1.f)));
        float w = height * 0.64f * shrink;
        SolidBrush sh2(Color(a, 0, 0, 0));
        g.FillEllipse(&sh2, x - w * 0.5f, y + height * 0.38f, w, height * 0.14f * shrink);
    }

    if (sh.bmp) {
        const AnimDef& ad = skillAnim ? *skillAnim : sp.anims[static_cast<int>(sheetState)];
        float t = preview ? time : bombing ? bombing->time : d.animTime;
        // render_scale 로 이 상태만 크게/작게 그린다. 칸 안의 바닥 기준선(240/256)이
        // 제자리에 남도록 그만큼 위로 올려 그려, 발 위치가 흔들리지 않게 한다.
        const float kAnchorFrac = 240.f / 256.f;
        const float k = emberCast ? d.emberSweep->bodyScale :
            ad.renderScale * (boneShotMotion ? kAwakenedBodyScale : 1.f);
        float drawH = height * k;
        float cyAdj = cy - (kAnchorFrac - 0.5f) * height * (k - 1.f);
        if (skillAnim && soulfire) {
            const SkillCast& cast = *d.skillCast;
            flip = sp.flipAllowed && cast.facingLeft;
            x += (flip ? -1.f : 1.f) * kSoulfireBodyOffsetX * height;
            const float flightEnd = cast.fxTime + kSoulfireBreathDuration;
            const float landing = cast.lockTime - flightEnd;
            cyAdj += (kAnchorFrac - kSoulfireFoot) * drawH -
                     soulfireLift(cast.elapsed, cast.fxTime, landing, height);
            // Hold the loaded crouch, then drive through the launch in a quick stroke.
            const float launch = std::clamp(cast.elapsed / cast.fxTime, 0.f, 1.f);
            const float wing = std::fmod(std::max(0.f, cast.elapsed - cast.fxTime), 1.f);
            const float stroke = wing < 0.36f ? wing * (0.6f / 0.36f)
                                              : 0.6f + (wing - 0.36f) * (0.4f / 0.64f);
            const float recovery = std::clamp((cast.elapsed - flightEnd) / landing, 0.f, 1.f);
            t = cast.elapsed < cast.fxTime ? 2.f * launch * launch
                : cast.elapsed < flightEnd ? 2.f + stroke
                : 3.f + recovery;
        }
        const SkillCast* cleave = !preview && d.skillCast && d.skillCast->skill >= 0 &&
                d.skillCast->skill < static_cast<int>(sp.skills.size()) &&
                skillAnim && sp.skills[d.skillCast->skill].spectralCleave ? &*d.skillCast : nullptr;
        if (skillAnim && d.skillCast && d.skillCast->boneShotOrigin) {
            t = d.skillCast->elapsed;
            flip = sp.flipAllowed && d.skillCast->facingLeft;
        }
        if (cleave) {
            t = cleave->elapsed;
            flip = sp.flipAllowed && cleave->facingLeft;
        }
        if (!preview)
            markRegion(RectF(x - drawH * 0.5f, cyAdj - drawH * 0.5f, drawH, drawH), 4.f);
        const bool c03 = sp.demonAura && state == AnimState::Fly &&
            sh.frames == static_cast<int>(demonFlight::endsMs.size());
        int frame = backdraftPose ? backdraft::bodyFrame(d.breath->elapsed) :
            riftPose ? demonRift::frame(d.riftLash->elapsed) :
            c03 ? demonFlight::bodyFrame(t) :
            breathing ? d.breath->bodyFrame(*breath) : animFrame(t, ad.fps, sh.frames, ad.loop);
        if (emberCast && !skillAnim) frame=std::min(sh.frames-1,emberSweep::pose(d.emberSweep->elapsed));
        if (gateCast && !skillAnim) {
            // 승인된 ATTACK 시트에서 압축하고 버틴 뒤 첫 점화에 빠르게 푸는 시전 포즈.
            constexpr int poses[]{0, 1, 2, 3, 3, 3, 4, 4, 4, 5, 6, 7, 8, 8, 9};
            frame = std::min(sh.frames - 1, poses[static_cast<int>(gateFrame)]);
        }
        const bool steelMotion = !preview && !skillAnim && !breathing && sp.key == "steel_dragon";
        int idleVentFrame = -1;
        if (steelMotion && state == AnimState::Idle && sh.frames == steel::idleFrames) {
            const Sheet ventBody = sprites.fxSheet(sp.key, "idle_vent_body");
            const Sheet ventFx = sprites.fxSheet(sp.key, "idle_vent");
            if (ventBody.frames == steel::ventBodyFrames && ventFx.frames == steel::ventFrames) {
                // V5 미리보기 순서: IDLE F01–F24 → VENT F01–F20 → IDLE F02–F24.
                const int cycle = animFrame(t, ad.fps, steel::idleCycleFrames, true);
                const int ventEnd = steel::idleFrames + steel::ventFrames;
                if (cycle >= steel::idleFrames && cycle < ventEnd) {
                    idleVentFrame = cycle - steel::idleFrames;
                    sh = ventBody;
                    frame = std::min(idleVentFrame, ventBody.frames - 1);
                } else {
                    frame = cycle < steel::idleFrames ? cycle : cycle - ventEnd + 1;
                }
            }
        }
        if (soulfire && skillAnim && effects)
            drawSoulfireBodyVfx(g, d, sprites, sp.key, frame, {x, cyAdj}, drawH, flip, false);
        const auto drawCleaveCast = [&](const char* layer) {
            const SkillDef& skill = sp.skills[cleave->skill];
            const Sheet sheet = sprites.fxSheet(sp.key, skill.fx + layer);
            // The FX canvas is 360 logical pixels centered on the 256px motion cell.
            drawSheetFrame(g, sheet, frame, x, cyAdj, drawH * (360.f / 256.f), flip, 0.f, alpha);
            return sheet.bmp != nullptr;
        };
        if (cleave && effects && !drawCleaveCast("_cast_rear") && t >= cleave->fxTime && t < cleave->hitTime) {
            const SkillDef& skill = sp.skills[cleave->skill];
            const Sheet swing = sprites.fxSheet(sp.key, skill.fx + "_swing");
            drawSheetFrame(g, swing, animFrame(t - cleave->fxTime, skill.fxAnim.fps, swing.frames, false),
                           x, cyAdj, drawH, flip, 0.f, alpha);
        }
        const auto orbit = [&](bool front) {
            if (!effects || !d.alive || !d.heatBladeStorm) return;
            const int tick = static_cast<int>(d.heatBladeStorm->time * 60.f + .0001f);
            const Vec2 torso = heatBladeTorso(state);
            const float anchorX = x + (flip ? -1.f : 1.f) * (torso.x - 128.f) * drawH / 256.f;
            const float anchorY = cyAdj + (torso.y - 128.f) * drawH / 256.f;
            for (int i = 0; i < heatBlade::orbitLayers; ++i) {
                const auto& layer = heatBlade::atlases[i];
                if ((layer.z > 0) != front || tick < layer.startTick || tick >= layer.stopTick) continue;
                const bool mirror = layer.mirror && flip;
                const float scale = layer.scale * height / 102.f;
                const int local = (tick - layer.startTick) * layer.fps / 60;
                const int index = layer.loop ? local % layer.frames : std::min(local, layer.frames - 1);
                const Sheet sheet = sprites.fxSheet(sp.key, layer.path);
                drawSheetFrame(g, sheet, index,
                               anchorX + (mirror ? -1.f : 1.f) * (layer.width * .5f - layer.anchorX) * scale,
                               anchorY + (layer.height * .5f - layer.anchorY) * scale,
                               layer.height * scale, mirror, 0.f, alpha);
            }
        };
        const bool showAura = !preview && effects && d.alive && sp.demonAura && state != AnimState::Death;
        const bool flyingDemon = showAura && state == AnimState::Fly && (c03 || sh.frames == 8);
        // The new wing sprite has a different render scale. Keep the original FX scale and
        // virtual body anchor so the two smoke and two lightning passes are unchanged.
        const float fxDrawH = c03 ? height * demonFlight::legacyFxScale : drawH;
        const float fxCy = c03 ? cy - (kAnchorFrac - 0.5f) * height * (demonFlight::legacyFxScale - 1.f) : cyAdj;
        const auto flightLayer = [&](const char* key, int phase, float scale, float dx, float dy, float opacity) {
            if (!flyingDemon) return;
            const Sheet layer = sprites.fxSheet(sp.key, key);
            const int frame = animFrame(t + phase / 12.f, 12.f, layer.frames, true);
            drawSheetFrame(g, layer, frame, x + (flip ? -dx : dx) * fxDrawH,
                           fxCy + (48.f / 256.f + dy) * fxDrawH, fxDrawH * .5f * scale,
                           flip, 0.f, alpha * opacity);
        };
        const auto aura = [&](bool front) {
            if (!showAura || flyingDemon) return;
            using namespace demonAura;
            const double elapsed = effectTime >= 0.0 ? effectTime : time;
            const int tick = static_cast<int>(std::fmod(elapsed, double(period) / tickRate) * tickRate + 1e-6) % period;
            const float size = drawH / 256.f;
            const float direction = flip ? -1.f : 1.f;
            if (!front) {
                const Sheet smoke = sprites.fxSheet(sp.key, "demon_miasma");
                drawSheetFrame(g, smoke, (tick / (tickRate / miasmaFps)) % miasmaFrames,
                               x + direction * (miasmaCenterX - 128.f) * size,
                               cyAdj + (miasmaCenterY - 128.f) * size, miasmaHeight * size, flip, 0.f, alpha);
            }
            // 유형별로 승인된 이벤트를 하나씩 건너뛰어 각 유형의 발생 빈도를 절반으로 줄인다.
            int seen[3]{};
            for (const auto& flash : flashes) {
                if (seen[flash.type]++ % 2 != 0) continue;
                const int frame = age(tick, flash.start);
                if (flash.front != front || frame >= lifetime) continue;
                const float cellX = offsetX + (sourceWidth - flash.x) * (float(resizedWidth) / sourceWidth);
                const float cellY = offsetY + flash.y * (float(resizedHeight) / sourceHeight);
                const auto transform = g.Save();
                g.TranslateTransform(x + direction * (cellX - 128.f) * size, cyAdj + (cellY - 128.f) * size);
                // The source angle is CCW in the original left-facing coordinate system.
                g.RotateTransform(direction * flash.angle);
                const Sheet bolt = sprites.fxSheet(sp.key, bolts[flash.type]);
                drawSheetFrame(g, bolt, frame, 0.f, 0.f,
                               boltHeight * flash.scale * (float(resizedHeight) / sourceHeight) * size,
                               !flip, 0.f, alpha);
                g.Restore(transform);
            }
        };
        flightLayer("demon_flight_smoke", 0, 1.22f, -.03f, -.02f, .68f);
        aura(false);
        orbit(false);
        if (effects && bombing && sh.frames == 24) {
            const Vec2 pin = carpet::port(frame);
            const Vec2 muzzle{x + (flip ? -1.f : 1.f) * (pin.x - 128.f) * drawH / 256.f,
                              cyAdj + (pin.y - 128.f) * drawH / 256.f};
            for (int i = 0; i < bombing->nextShot; ++i) {
                drawCarpetSprite(g, sprites, carpet::ignition, muzzle, t - carpet::shots[i].launch,
                                 height / (cfg::kDragonRadius * 3.f), 0.f, flip);
            }
        }
        const float push = gateCast ? std::clamp(gateFrame / 8.f, 0.f, 1.f) : 0.f;
        const float recoil = gateCast ? std::clamp((gateFrame - 9.f) / 5.f, 0.f, 1.f) : 0.f;
        const float squat = gateCast ? (gateFrame < 9.f ? .10f * push * push : -.045f * (1.f - recoil)) : 0.f;
        const float drawY = cyAdj + squat * drawH * .44f;
        const float dir = flip ? -1.f : 1.f;
        const auto castOrbit = [&](bool front) {
            if (!effects || !gateCast || gateFrame >= furnaceGate::windupFrames) return;
            const float charge = gateFrame / furnaceGate::windupFrames;
            gateOrbit(g, {x, drawY + drawH * .18f}, drawH * .56f, drawH * .16f,
                      std::clamp(drawH * .13f, 7.f, 22.f), gateFrame, charge, front, alpha);
        };
        drawRunestones({x,cyAdj},drawH,flip,alpha,false);
        castOrbit(false);
        if (effects && gateCast)
            gateSteam(g, {x - dir * .08f * drawH, drawY + .07f * drawH}, drawH, dir, gateFrame, alpha);
        if (showBody) {
            const auto transform = g.Save();
            if (gateCast) {
                // 세로 압축은 발 앵커를 기준으로 한다. 이동과 충돌 판정은 건드리지 않는다.
                g.TranslateTransform(x, cyAdj + .4375f * drawH);
                g.ScaleTransform(1.f, 1.f - squat);
                g.TranslateTransform(-x, -(cyAdj + .4375f * drawH));
            }
            drawSheetFrame(g, sh, frame, x, cyAdj, drawH, flip, flash, alpha);
            g.Restore(transform);
        }
        if (effects && gateCast)
            gateCore(g, {x + dir * .12f * drawH, drawY + .18f * drawH}, drawH, dir, gateFrame, alpha);
        castOrbit(true);
        drawRunestones({x,cyAdj},drawH,flip,alpha,true);
        if (steelMotion && effects && (d.overheatSkill >= 0 || d.overheatResidual > 0.f)) {
            const char* mask = nullptr;
            if (state == AnimState::Idle) mask = idleVentFrame >= 0 ? "overheat_idle_vent" : "overheat_idle";
            if (state == AnimState::Move) mask = "overheat_move";
            if (state == AnimState::Fly) mask = "overheat_fly";
            if (state == AnimState::Attack) mask = "overheat_attack";
            if (mask) {
                const Sheet heat = sprites.fxSheet(sp.key, mask);
                const float cooling = std::clamp(d.overheatResidual / kCoreOverheatResidual, 0.f, 1.f);
                const float charge = d.overheatSkill >= 0
                    ? 0.25f + 0.65f * std::clamp(1.f - d.overheatWindup / kCoreOverheatWindup, 0.f, 1.f) : 0.f;
                if (heat.frames == sh.frames && heat.frameW == sh.frameW && heat.frameH == sh.frameH)
                    drawSheetFrame(g, heat, frame, x, cyAdj, drawH, flip, 0.f, alpha * std::max(charge, cooling));
            }
        }
        if (steelMotion && effects) {
            if (state == AnimState::Fly && sh.frames == 24) {
                // V2 원본의 알파가 본체에 가려지는 영역을 반영한다. 연기 위에 추진 화염을 그린다.
                for (const char* layer : {"fly_vent", "fly_thrust"}) {
                    const Sheet fx = sprites.fxSheet(sp.key, layer);
                    if (fx.frames == sh.frames)
                        drawSheetFrame(g, fx, frame, x, cyAdj, drawH * (384.f / 256.f), flip, 0.f, alpha);
                }
            } else if (state == AnimState::Move && sh.frames == 16) {
                // WALK 본체와 같은 셀 좌표에 연기와 불씨를 순서대로 얹는다.
                for (const char* layer : {"walk_vent", "walk_ember"}) {
                    const Sheet fx = sprites.fxSheet(sp.key, layer);
                    if (fx.frames == sh.frames && fx.frameW == sh.frameW && fx.frameH == sh.frameH)
                        drawSheetFrame(g, fx, frame, x, cyAdj, drawH, flip, 0.f, alpha);
                }
            } else if (!gateCast && state == AnimState::Attack && sh.frames == 10) {
                const Sheet heat = sprites.fxSheet(sp.key, "basic_heat");
                if (heat.frames == sh.frames && heat.frameW == sh.frameW && heat.frameH == sh.frameH)
                    drawSheetFrame(g, heat, frame, x, cyAdj, drawH, flip, 0.f, alpha);
            } else if (idleVentFrame >= 0) {
                const Sheet fx = sprites.fxSheet(sp.key, "idle_vent");
                // 288px 셀을 256px 본체의 좌상단 (-16, -24)에 놓는다.
                drawSheetFrame(g, fx, idleVentFrame, x, cyAdj - drawH * (8.f / 256.f),
                               drawH * (288.f / 256.f), flip, 0.f, alpha);
            }
        }
        orbit(true);
        aura(true);
        if (effects && riftPose)
            drawSheetFrame(g, sprites.fxSheet(sp.key, "demon_rift_caster"), frame, x, cyAdj, drawH, flip, 0.f, alpha);
        flightLayer("demon_flight_smoke", 7, 1.15f, -.04f, .05f, .86f);
        flightLayer("demon_flight_lightning", 0, 1.20f, 0.f, 0.f, 1.f);
        flightLayer("demon_flight_lightning", 6, 1.08f, -.06f, .04f, .90f);
        if (cleave && effects) drawCleaveCast("_cast_front");
        if (soulfire && skillAnim && effects)
            drawSoulfireBodyVfx(g, d, sprites, sp.key, frame, {x, cyAdj}, drawH, flip, true);
        return;
    }

    if (!showBody) return;
    if (!preview) markRegion(RectF(x - height * 0.5f, y - height * 0.5f, height, height), 4.f);
    Bitmap* bmp = sprites.get(std::string("dragon_") + sp.key);
    if (bmp) {
        drawSprite(g, bmp, x, cy, height, flip, flash, alpha);
        return;
    }

    // 임시 도형 드래곤
    float s = flip ? -1.f : 1.f;
    float h = height;
    uint32_t body = flash > 0.f ? lighten(sp.color, 0.6f) : sp.color;
    Color bodyC = col(body, alpha);
    Color wingC = col(lighten(body, 0.35f), alpha * 0.95f);
    Color darkC = col(darken(body, 0.35f), alpha);
    float flap = std::sin(time * 8.f) * h * 0.08f;

    PointF tail[3] = {PointF(x - s * h * 0.30f, cy + h * 0.05f), PointF(x - s * h * 0.62f, cy - h * 0.05f),
                      PointF(x - s * h * 0.28f, cy + h * 0.20f)};
    SolidBrush darkB(darkC);
    g.FillPolygon(&darkB, tail, 3);

    PointF wingBack[3] = {PointF(x - s * h * 0.02f, cy - h * 0.06f), PointF(x - s * h * 0.30f, cy - h * 0.46f + flap),
                          PointF(x - s * h * 0.20f, cy + h * 0.04f)};
    SolidBrush wingB(wingC);
    g.FillPolygon(&wingB, wingBack, 3);

    SolidBrush bodyB(bodyC);
    g.FillEllipse(&bodyB, x - h * 0.36f, cy - h * 0.14f, h * 0.72f, h * 0.46f);
    // 다리
    g.FillEllipse(&darkB, x - h * 0.22f, cy + h * 0.22f, h * 0.14f, h * 0.16f);
    g.FillEllipse(&darkB, x + h * 0.08f, cy + h * 0.22f, h * 0.14f, h * 0.16f);
    // 목과 머리
    PointF neck[4] = {PointF(x + s * h * 0.12f, cy - h * 0.04f), PointF(x + s * h * 0.30f, cy - h * 0.26f),
                      PointF(x + s * h * 0.40f, cy - h * 0.18f), PointF(x + s * h * 0.26f, cy + h * 0.06f)};
    g.FillPolygon(&bodyB, neck, 4);
    float hx = x + s * h * 0.40f;
    float hy = cy - h * 0.26f;
    g.FillEllipse(&bodyB, hx - h * 0.15f, hy - h * 0.12f, h * 0.30f, h * 0.22f);
    PointF horn[3] = {PointF(hx - s * h * 0.06f, hy - h * 0.08f), PointF(hx - s * h * 0.16f, hy - h * 0.26f),
                      PointF(hx + s * h * 0.02f, hy - h * 0.10f)};
    SolidBrush hornB(col(0xFFF4E3C0, alpha));
    g.FillPolygon(&hornB, horn, 3);
    fillCircle(g, hx + s * h * 0.05f, hy - h * 0.02f, h * 0.045f, col(0xFFFFFFFF, alpha));
    fillCircle(g, hx + s * h * 0.065f, hy - h * 0.02f, h * 0.022f, col(0xFF101018, alpha));
    // 앞쪽 날개
    PointF wingFront[3] = {PointF(x + s * h * 0.02f, cy - h * 0.04f), PointF(x - s * h * 0.16f, cy - h * 0.52f - flap),
                           PointF(x - s * h * 0.10f, cy + h * 0.06f)};
    g.FillPolygon(&wingB, wingFront, 3);
    Pen outline(col(0xFF000000, 0.35f * alpha), 1.5f);
    g.DrawEllipse(&outline, x - h * 0.36f, cy - h * 0.14f, h * 0.72f, h * 0.46f);
}

void Renderer::drawEnemyHealth(Graphics& g, const EnemyHealthLabel& label) {
    const Enemy& e = *label.enemy;
    constexpr float width = 56.f;
    bar(g, RectF(e.pos.x - width * 0.5f, label.y, width, 7.f), e.hp / e.maxHp, 0xFFFF6B6B);
    text(g, "Lv." + std::to_string(e.level), e.pos.x, label.y - 18.f, 12.f, 0xFFE0D0FF, 1, false, true);
}

void Renderer::drawEnemy(Graphics& g, const Enemy& e, const Sprites& sprites, float time, float charScale,
                         const AnimState* forcedState, std::vector<EnemyHealthLabel>* deferredHealth,
                         float moltenRemaining, bool deferStatus) {
    const EnemyDef& edef = enemyDef(e.kind);
    // v1.5: 적 그림은 왼쪽을 보고 그려져 있다. 드래곤(오른쪽 기준)과 반대라 전에는 거꾸로 걸었다.
    bool flip = edef.artFacesRight ? (e.facing < 0.f) : (e.facing > 0.f);
    // v1.5: 맞았을 때 번쩍임이 너무 밝다는 이야기가 있어 낮췄다(0.7 -> 0.3).
    float flash = e.hitFlash > 0.f ? (e.riftboltFlash > 0.f ? .08f : .3f) : 0.f;
    float bob = std::sin(time * 6.f + e.id) * 2.f;
    // 2026-11-25 분열 연출: 분열체는 포물선으로 떠서 날아가고(그림만 위로), 본체는 움찔 부푼다.
    float hopLift = 0.f;
    if (e.hopping()) {
        const float p = 1.f - e.hopLeft / std::max(0.01f, e.hopTime);
        hopLift = std::sin(3.14159265f * p) * cfg::kSplitHopHeight * charScale;
        bob = 0.f;
    }
    // 분열 그림(split.png)이 있으면 그 동작을 재생하고, 없으면 크기만 움찔 키운다.
    const float splitAge = e.squashLeft > 0.f ? cfg::kSplitSquashTime - e.squashLeft : -1.f;
    const Sheet splitBody = splitAge >= 0.f ? sprites.skillSheet("enemy:" + edef.key, "split") : Sheet{};
    const bool splitArt = splitBody.bmp && splitAge < cfg::kSplitBodyTime;
    const float squash = (e.squashLeft > 0.f && !splitBody.bmp)
        ? 1.f + 0.18f * std::sin(3.14159265f * (1.f - e.squashLeft / cfg::kSplitSquashTime)) : 1.f;
    bob -= hopLift;
    float x = e.pos.x;
    float y = e.pos.y + bob;
    const EnemyDef& ed = edef;
    bool isBoss = ed.role == EnemyRole::Boss;
    float height = e.radius * 2.6f * charScale * squash;
    // #49: 그림(시트·한 장 그림)은 발을 판정 원의 아래 끝(pos.y + 반지름)에 맞춘다. 드래곤과 같은 까닭이다.
    const float artY = e.pos.y + e.radius + bob - (240.f / 256.f - 0.5f) * height;

    SolidBrush sh(Color(static_cast<BYTE>(hopLift > 0.f ? 40 : 70), 0, 0, 0));  // 떠 있으면 그림자가 옅다
    g.FillEllipse(&sh, x - e.radius, e.pos.y + e.radius * 0.9f, e.radius * 2.f, e.radius * 0.5f);

    if (isBoss && e.phase2) {
        float pulse = 0.5f + 0.5f * std::sin(time * 6.f);
        fillCircle(g, x, y, e.radius * 1.45f, Color(static_cast<BYTE>(40 + 40 * pulse), 255, 60, 40));
    }
    if (e.castTimer > 0.f) {
        strokeCircle(g, x, y, e.radius * 1.25f, Color(200, 255, 90, 60), 2.f);
    }

    // v0.4: 적도 시트 애니메이션을 쓴다. 상태는 움직임·예고·피격으로 정한다.
    AnimState st = AnimState::Idle;
    if (e.hitFlash > 0.f) st = AnimState::Hit;
    else if (e.castTimer > 0.f) st = AnimState::Attack;
    else if (e.stun <= 0.f && e.riftboltLock <= 0.f) st = AnimState::Move;
    if (forcedState) st = *forcedState;
    const Sheet sh2 = sprites.sheet("enemy:" + ed.key, st);
    const bool drawnBySheet = sh2.bmp != nullptr;
    const AnimDef& ad = ed.anims[static_cast<int>(st)];
    int frame = drawnBySheet ? animFrame(time, ad.fps, sh2.frames, ad.loop) : 0;
    // T8: hit_frame 을 적은 적은 예고가 끝나는 순간 그 칸이 보이도록 공격 시트를 맞춰 재생한다.
    // 예고가 짧아 앞 칸을 다 보여 줄 수 없으면 그만큼 앞 칸을 건너뛴다.
    if (drawnBySheet && st == AnimState::Attack && !forcedState && ed.attackHitFrame > 0 && e.castTimer > 0.f) {
        const float hitAt = static_cast<float>(ed.attackHitFrame - 1) / std::max(1.f, ad.fps);
        const float animT = std::max(0.f, hitAt - e.castTimer);
        frame = std::clamp(static_cast<int>(animT * ad.fps), 0, sh2.frames - 1);
    }
    Bitmap* bmp = drawnBySheet ? nullptr : sprites.get(isBoss ? "boss_guardian" : "enemy_imp");
    const float visibleHeight = drawnBySheet
        ? height * ad.renderScale * (sh2.visibleHeight ? sh2.visibleHeight[frame] : 1.f)
        : (bmp ? height : e.radius * 2.f);
    const SoulfireHit& fire = e.soulfireHit;
    float fireSize = 0.f, fireY = 0.f;
    int pixelW = 0, pixelH = 0;
    if (e.alive && fire.intensity > 0.f) {
        frameDeviceSize(g, visibleHeight, visibleHeight, pixelW, pixelH);
        const float release = std::clamp(fire.releaseAge / 0.10f, 0.f, 1.f);
        const float attackIntensity = fire.releaseAge > 0.f ? fire.releaseStart : fire.intensity;
        const float scale = std::clamp(0.60f + 0.40f * attackIntensity, 0.80f, 1.f) * (1.f - 0.14f * release);
        fireSize = visibleHeight * 0.92f * scale;
        const float foot = e.pos.y + e.radius + bob;
        fireY = foot - visibleHeight * 0.43f + fireSize * (0.5f - 104.f / 128.f);
    }
    const auto drawAttachedFire = [&](bool front) {
        if (fireSize <= 0.f || (front && pixelH < 40)) return;
        const float cy = fireY - (front ? 0.f : visibleHeight * 0.13f);
        if (!g.IsVisible(RectF(x - fireSize * 0.5f, cy - fireSize * 0.5f, fireSize, fireSize))) return;
        const Sheet fx = sprites.fxSheet("revenant", front ? "soulfire_hit_front" : "soulfire_hit_rear");
        if (!fx.bmp) return;
        const int fxFrame = animFrame(fire.loopAge + (e.id % 8) * 0.1f, 10.f, fx.frames, true);
        const FrameCache::Source cell{fx.bmp, fxFrame * fx.frameW, 0, fx.frameW, fx.frameH};
        drawFrameCached(g, cell, x, cy, fireSize, fireSize, e.facing < 0.f, 0.f, fire.intensity);
    };

    drawAttachedFire(false);
    // 착지 점액(분열체). 본체 폴더의 fx_split_land.png, 없으면 초록 고리.
    if (e.landLeft > 0.f) {
        const float lp = 1.f - e.landLeft / cfg::kSplitLandTime;
        const Sheet land = sprites.fxSheet("enemy:" + enemyDef(e.parentKind).key, "split_land");
        const float foot = e.pos.y + e.radius;
        if (land.bmp) {
            const int lf = std::clamp(static_cast<int>(lp * static_cast<float>(land.frames)), 0, land.frames - 1);
            const float lh = height * ad.renderScale;  // 착지점 (128, 200) 이 발에 오게
            drawSheetFrame(g, land, lf, x, foot - (200.f / 256.f - 0.5f) * lh, lh, false, 0.f, 1.f);
        } else {
            fillCircle(g, x, foot - e.radius * 0.5f, 36.f * (0.6f + 0.4f * lp), col(0xFF8CFF8C, 0.25f * (1.f - lp)));
        }
    }
    const auto drawRiftOutline = [&](const Sheet& sheet,int idx,float cy,float h) {
        if (!e.alive || e.riftboltFlash <= 0.f || !sheet.bmp || sheet.frames<=0 || sheet.frameH<=0) return;
        const float width=h*static_cast<float>(sheet.frameW)/sheet.frameH;
        if(!g.IsVisible(RectF(x-width*.5f,cy-h*.5f,width,h))) return;
        if (riftboltOutlineGeneration_ != sprites.generation()) {
            riftboltOutlines_.clear();
            riftboltOutlineGeneration_=sprites.generation();
        }
        const int columns=sheet.columns>0?sheet.columns:sheet.frames;
        const int i=std::clamp(idx,0,sheet.frames-1);
        const FrameCache::Source cell{sheet.bmp,(i%columns)*sheet.frameW,(i/columns)*sheet.frameH,
                                     sheet.frameW,sheet.frameH};
        const OutlineKey key{reinterpret_cast<std::uintptr_t>(cell.bmp),cell.x,cell.y,cell.w,cell.h};
        if (riftboltOutlines_.size()>=384 && riftboltOutlines_.find(key)==riftboltOutlines_.end())
            riftboltOutlines_.clear();
        auto entry=riftboltOutlines_.try_emplace(key);
        if(entry.second) {
            if(auto* tile=frameCache_.cell(cell))
                entry.first->second=riftboltArt::trace({tile,0,0,cell.w,cell.h});
            else entry.first->second=riftboltArt::trace(cell);
        }
        riftboltArt::draw(g,entry.first->second,x,cy,width,h,flip,e.riftboltFlash,e.id);
    };
    const bool burning = e.alive && (e.wingBurnLeft > 0. || e.wingBurnPulse > 0.f);
    const auto drawBurnBody = [&](const Sheet& sheet,int idx,float cy,float h) {
        if (!burning) { drawSheetFrame(g,sheet,idx,x,cy,h,flip,flash,1.f); return; }
        const float w=h*static_cast<float>(sheet.frameW)/sheet.frameH;
        const RectF rect(x-w*.5f,cy-h*.5f,w,h);
        if (!g.IsVisible(rect)) return;
        const int cols=sheet.columns>0 ? sheet.columns:sheet.frames;
        const FrameCache::Source cell{sheet.bmp,(idx%cols)*sheet.frameW,(idx/cols)*sheet.frameH,sheet.frameW,sheet.frameH};
        const float hold = std::clamp(static_cast<float>(e.wingBurnLeft)/.24f,0.f,1.f);
        const float pulse=std::clamp(e.wingBurnPulse/.125f,0.f,1.f);
        if (riftboltOutlineGeneration_ != sprites.generation()) {
            riftboltOutlines_.clear(); riftboltOutlineGeneration_=sprites.generation();
        }
        const OutlineKey key{reinterpret_cast<std::uintptr_t>(cell.bmp),cell.x,cell.y,cell.w,cell.h};
        if (riftboltOutlines_.size()>=384 && riftboltOutlines_.find(key)==riftboltOutlines_.end())
            riftboltOutlines_.clear();
        auto entry=riftboltOutlines_.try_emplace(key);
        if(entry.second) {
            if(auto* tile=frameCache_.cell(cell))
                entry.first->second=riftboltArt::trace({tile,0,0,cell.w,cell.h});
            else entry.first->second=riftboltArt::trace(cell);
        }
        if (wingBurnGeneration_!=sprites.generation()) {
            wingBurnCells_.clear(); wingBurnGeneration_=sprites.generation();
        }
        const int mood=pulse>.50f ? 2 : hold>.48f ? 1 : 0;
        const int phase=(static_cast<int>(time*12.f)+e.id)%3;
        const WingBurnKey pack{key,mood,phase};
        auto current=wingBurnCells_.find(pack);
        constexpr int pad=35;
        if (current==wingBurnCells_.end()) {
            if (wingBurnCells_.size()>=192) {
                const auto oldest=std::min_element(wingBurnCells_.begin(),wingBurnCells_.end(),
                    [](const auto& a,const auto& b) {return a.second.lastUse<b.second.lastUse;});
                wingBurnCells_.erase(oldest);
            }
            auto baked=std::make_unique<Bitmap>(cell.w+2*pad,cell.h+2*pad,PixelFormat32bppPARGB);
            {
                Graphics canvas(baked.get());
                canvas.Clear(Color(0,0,0,0));
                canvas.SetInterpolationMode(InterpolationModeBilinear);
                const auto& outline=entry.first->second;
                const Sheet flames=sprites.fxSheet("steel_dragon",steelWingGust::flames.key);
                static const Vec2 anchors[]={{.33f,.23f},{.61f,.27f},{.73f,.42f},{.35f,.52f},{.65f,.64f},{.46f,.75f}};
                for(int j=0;flames.bmp && j<6 && !outline.empty();++j) {
                    if(mood==0 && j%2==1) continue;
                    Vec2 rimPoint=outline.front();
                    float best=1e5f;
                    for(auto p:outline) {
                        const Vec2 delta=p-anchors[j];
                        const float score=delta.x*delta.x+delta.y*delta.y;
                        if(score<best) {best=score; rimPoint=p;}
                    }
                    const int f=(phase+j)%3+(mood==2?3:0);
                    const float s=cell.h*std::clamp(.132f-.006f*j,.082f,.132f)*
                        (mood==2?1.19f:mood==1?1.f:.67f)/24.f;
                    const float h=s*flames.frameH*(.80f+.095f*((phase+j*2)%3));
                    const float x=pad+rimPoint.x*cell.w, y=pad+rimPoint.y*cell.h+2.f;
                    const int columns=flames.columns>0?flames.columns:flames.frames;
                    const FrameCache::Source source{flames.bmp,(f%columns)*flames.frameW,(f/columns)*flames.frameH,
                        flames.frameW,flames.frameH};
                    auto* flame=frameCache_.cell(source);
                    canvas.DrawImage(flame?flame:flames.bmp,RectF(x-12.f*s,y-h*(25.f/28.f),s*24.f,h),
                                     flame?0.f:static_cast<REAL>(source.x),flame?0.f:static_cast<REAL>(source.y),
                                     static_cast<REAL>(flames.frameW),static_cast<REAL>(flames.frameH),UnitPixel);
                }
            }
            // Apply the original heat color matrix directly to this isolated premultiplied pose.
            // A cold cache no longer decodes/clones the sprite sheet or applies a GDI+ color pass.
            const float k=mood==2?1.f:mood==1?.72f:.24f;
            const auto mix=[&](Bitmap& pose) {
                const Rect src(0,0,cell.w,cell.h),dst(pad,pad,cell.w,cell.h);
                BitmapData from{},to{};
                if(pose.LockBits(&src,ImageLockModeRead,PixelFormat32bppPARGB,&from)!=Ok) return false;
                if(baked->LockBits(&dst,ImageLockModeRead|ImageLockModeWrite,PixelFormat32bppPARGB,&to)!=Ok) {
                    pose.UnlockBits(&from);return false;
                }
                for(int iy=0;iy<cell.h;++iy) {
                    const auto* in=static_cast<const BYTE*>(from.Scan0)+static_cast<ptrdiff_t>(iy)*from.Stride;
                    auto* out=static_cast<BYTE*>(to.Scan0)+static_cast<ptrdiff_t>(iy)*to.Stride;
                    for(int ix=0;ix<cell.w;++ix,in+=4,out+=4) {
                        const int a=in[3];
                        if(!a) continue;
                        const float b=in[0],g=in[1],r=in[2];
                        const int rest=255-a;
                        const auto over=[&](float component,int dest) {
                            return static_cast<BYTE>(std::clamp(static_cast<int>(component+.5f),0,a)+
                                (dest*rest+127)/255);
                        };
                        out[0]=over(b*(1.f-.56f*k),out[0]);
                        out[1]=over(g*(1.f-.25f*k)+r*.025f*k+a*.005f*k,out[1]);
                        out[2]=over(r*(1.f+.18f*k)+g*.12f*k+a*.055f*k,out[2]);
                        out[3]=static_cast<BYTE>(a+(out[3]*rest+127)/255);
                    }
                }
                baked->UnlockBits(&to);pose.UnlockBits(&from);
                return true;
            };
            auto* pose=frameCache_.cell(cell);
            if(!pose || !mix(*pose)) {
                Graphics canvas(baked.get());
                ColorMatrix heat={{{1.f+.18f*k,.025f*k,0,0,0},{.12f*k,1.f-.25f*k,0,0,0},
                    {0,0,1.f-.56f*k,0,0},{0,0,0,1,0},{.055f*k,.005f*k,0,0,1}}};
                ImageAttributes ia;ia.SetColorMatrix(&heat);
                canvas.DrawImage(pose?pose:cell.bmp,RectF(pad,pad,static_cast<REAL>(cell.w),static_cast<REAL>(cell.h)),
                    pose?0.f:static_cast<REAL>(cell.x),pose?0.f:static_cast<REAL>(cell.y),
                    static_cast<REAL>(cell.w),static_cast<REAL>(cell.h),UnitPixel,&ia);
            }
            current=wingBurnCells_.emplace(pack,WingBurnTile{std::move(baked),0}).first;
        }
        current->second.lastUse=++wingBurnDrawSerial_;
        // One premultiplied draw for each burning actor; horizontal mirroring keeps flames upright.
        drawFrameDirect(g,{current->second.bitmap.get(),0,0,cell.w+2*pad,cell.h+2*pad},x,cy,
                        w*(cell.w+2*pad)/cell.w,h*(cell.h+2*pad)/cell.h,flip,0.f,1.f);
    };
    if (drawnBySheet && splitArt) {
        const AnimDef& idleDef = ed.anims[static_cast<int>(AnimState::Idle)];
        const float bodyH = height * idleDef.renderScale;
        const int sf = std::clamp(static_cast<int>(splitAge / cfg::kSplitBodyTime * static_cast<float>(splitBody.frames)), 0,
                                  splitBody.frames - 1);
        const float cy=artY-(240.f/256.f-.5f)*height*(idleDef.renderScale-1.f);
        drawBurnBody(splitBody,sf,cy,bodyH);
        drawRiftOutline(splitBody,sf,cy,bodyH);
    } else if (drawnBySheet) {
        const float cyAdj = artY - (240.f / 256.f - 0.5f) * height * (ad.renderScale - 1.f);
        drawBurnBody(sh2,frame,cyAdj,height*ad.renderScale);
        drawRiftOutline(sh2,frame,cyAdj,height*ad.renderScale);
    } else if (bmp) {
        const Sheet still{bmp,1,static_cast<int>(bmp->GetWidth()),static_cast<int>(bmp->GetHeight()),1};
        if (burning) drawBurnBody(still,0,artY,height);
        else drawSprite(g,bmp,x,artY,height,flip,flash,1.f);
        drawRiftOutline(still,0,artY,height);
    } else if (!isBoss) {
        float r = e.radius;
        uint32_t c = flash > 0.f ? 0xFFF0E0FF : 0xFF8E5BD8;
        SolidBrush hornB(col(0xFF4A2B78));
        PointF h1[3] = {PointF(x - r * 0.7f, y - r * 0.5f), PointF(x - r * 0.9f, y - r * 1.35f), PointF(x - r * 0.25f, y - r * 0.8f)};
        PointF h2[3] = {PointF(x + r * 0.7f, y - r * 0.5f), PointF(x + r * 0.9f, y - r * 1.35f), PointF(x + r * 0.25f, y - r * 0.8f)};
        g.FillPolygon(&hornB, h1, 3);
        g.FillPolygon(&hornB, h2, 3);
        fillCircle(g, x, y, r, col(c));
        strokeCircle(g, x, y, r, Color(120, 0, 0, 0), 1.5f);
        float s = flip ? -1.f : 1.f;
        fillCircle(g, x + s * r * 0.15f - r * 0.3f, y - r * 0.15f, r * 0.17f, col(0xFFFFE34D));
        fillCircle(g, x + s * r * 0.15f + r * 0.3f, y - r * 0.15f, r * 0.17f, col(0xFFFFE34D));
        Pen mouth(Color(255, 40, 10, 60), 2.f);
        g.DrawArc(&mouth, x - r * 0.35f + s * r * 0.15f, y + r * 0.05f, r * 0.7f, r * 0.45f, 20.f, 140.f);
    } else {
        float r = e.radius;
        uint32_t c = flash > 0.f ? 0xFFFFD0D0 : 0xFF7A1F2B;
        fillRound(g, RectF(x - r, y - r * 0.9f, r * 2.f, r * 1.9f), r * 0.5f, col(c));
        strokeRound(g, RectF(x - r, y - r * 0.9f, r * 2.f, r * 1.9f), r * 0.5f, Color(160, 0, 0, 0), 2.f);
        SolidBrush gold(col(0xFFF2C14E));
        for (int i = 0; i < 5; ++i) {
            float bx = x - r * 0.8f + i * r * 0.4f;
            PointF spike[3] = {PointF(bx - r * 0.14f, y - r * 0.85f), PointF(bx, y - r * 1.35f), PointF(bx + r * 0.14f, y - r * 0.85f)};
            g.FillPolygon(&gold, spike, 3);
        }
        uint32_t eye = e.phase2 ? 0xFFFF4040 : 0xFFFFE070;
        fillCircle(g, x - r * 0.35f, y - r * 0.2f, r * 0.14f, col(eye));
        fillCircle(g, x + r * 0.35f, y - r * 0.2f, r * 0.14f, col(eye));
        SolidBrush armor(col(darken(c, 0.4f)));
        g.FillRectangle(&armor, x - r * 0.6f, y + r * 0.25f, r * 1.2f, r * 0.18f);
    }

    // 분열 점액 터짐(본체 몸 가운데, 0.40초). 칸 512 = 본체 칸 256 의 2배, Codex 미리보기 표시 배율 0.65.
    if (splitAge >= 0.f) {
        const Sheet burst = sprites.fxSheet("enemy:" + edef.key, "split");
        if (burst.bmp) {
            const AnimDef& idleDef = ed.anims[static_cast<int>(AnimState::Idle)];
            const float bodyH = height * idleDef.renderScale;
            const int bf = std::clamp(static_cast<int>(splitAge / cfg::kSplitSquashTime * static_cast<float>(burst.frames)), 0,
                                      burst.frames - 1);
            const float bodyCenterY = e.pos.y + e.radius + bob - bodyH * 0.40f;
            drawSheetFrame(g, burst, bf, x, bodyCenterY, bodyH * 2.f * 0.65f, flip, 0.f, 1.f);
        }
    }
    drawAttachedFire(true);

    if (e.stun > 0.f) {
        for (int i = 0; i < 3; ++i) {
            float a = time * 4.f + i * 2.094f;
            fillCircle(g, x + std::cos(a) * e.radius * 0.7f, y - e.radius * 1.2f + std::sin(a) * 5.f, 4.f,
                       Color(255, 255, 240, 120));
        }
    }

    // 그림이 있으면 그림 위에, 도형이면 예전 자리에
    const float barY = (drawnBySheet || bmp) ? std::min(e.pos.y - e.radius - 18.f, artY - height * 0.5f - 10.f)
                                            : e.pos.y - e.radius - 18.f;
    // Facing and actor geometry never rotate the displayed flame.
    if (e.alive && (e.wingBurnLeft > 0. || e.wingBurnPulse > 0.f)) {
        const float beat=std::clamp(e.wingBurnPulse/.125f,0.f,1.f);
        const float sc=(17.f+3.f*beat)/22.f;
        drawWingAtlas(g,sprites,steelWingGust::icon,beat>.4f?1:0,x,barY-27.f,sc,sc,false,
            std::max(beat,std::clamp(static_cast<float>(e.wingBurnLeft)/.20f,0.f,1.f)));
    }
    // 체력 바(보스는 탑 HUD에 크게 표시)
    if (!isBoss) {
        const EnemyHealthLabel label{&e, barY};
        if (deferredHealth) deferredHealth->push_back(label);
        else drawEnemyHealth(g, label);
    }
    const bool cursed = e.alive && e.curseStacks > 0 && e.curseRemaining > 0.0;
    if (cursed || moltenRemaining > 0.f) {
        const float spriteTop = drawnBySheet ? artY + height * (240.f / 256.f - 0.5f) -
            height * ed.anims[static_cast<int>(st)].renderScale * (240.f / 256.f) : barY;
        const EnemyStatusBadge badge{&e, x, std::min(barY - 40.f, spriteTop - 23.f), moltenRemaining, cursed};
        if (forcedState && !deferStatus) drawEnemyStatus(g, badge, time);
        else enemyStatusBadges_.push_back(badge);
    }
}

namespace {
constexpr float kEnemyBadgeWidth = 36.f;
constexpr float kEnemyBadgeHeight = 17.f;
}

void Renderer::drawEnemyStatus(Graphics& g, const EnemyStatusBadge& badge, float time) {
    const bool molten = badge.moltenRemaining > 0.f;
    constexpr float gap = 4.f;
    const float width = badge.cursed && molten ? kEnemyBadgeWidth * 2.f + gap : kEnemyBadgeWidth;
    const float center = width_ >= width ? std::clamp(badge.x, width * 0.5f, width_ - width * 0.5f) : badge.x;
    float x = center - width * 0.5f;
    const float y = std::max(3.f, badge.top);
    if (badge.cursed) {
        drawCurseBadge(g, *badge.enemy, x, y, time);
        x += kEnemyBadgeWidth + gap;
    }
    if (molten) drawMoltenBadge(g, x, y, badge.moltenRemaining);
}

void Renderer::drawCurseBadge(Graphics& g, const Enemy& e, float x, float y, float time) {
    auto& flash = curseFlashes_[e.id];
    const bool maxStacks = e.curseStacks == kCurseMaxStacks;
    const bool reappliedAfterExpiry = e.curseStacks == 1 && e.curseRemaining > flash.remainingAtLastDraw;
    if (e.curseStacks > flash.stackAtLastDraw || reappliedAfterExpiry)
        flash.started = time - static_cast<float>(std::max(0.0, kCurseDuration - e.curseRemaining));
    flash.stackAtLastDraw = e.curseStacks;
    flash.remainingAtLastDraw = e.curseRemaining;
    flash.seen = true;
    const float duration = maxStacks ? 0.25f : 0.16f;
    const float pulse = std::clamp(1.f - (time - flash.started) / duration, 0.f, 1.f);

    constexpr float width = kEnemyBadgeWidth, height = kEnemyBadgeHeight;
    fillRound(g, RectF(x, y, width, height), 4.f, Color(228, 24, 12, 34));

    const float iconX = x + 8.f, iconY = y + 7.f;
    const Color ink(255, static_cast<BYTE>(170 + 62 * pulse),
                    static_cast<BYTE>(100 + 90 * pulse), static_cast<BYTE>(220 + 35 * pulse));
    if (maxStacks && pulse > 0.f) {
        Pen halo(Color(static_cast<BYTE>(200 * pulse), 200, 125, 255), 1.f);
        const float radius = 5.8f + pulse;
        g.DrawEllipse(&halo, iconX - radius, iconY - radius, radius * 2.f, radius * 2.f);
    }
    const PointF rune[] = {{iconX, iconY - 4.4f}, {iconX + 4.3f, iconY},
                           {iconX, iconY + 4.4f}, {iconX - 4.3f, iconY}};
    Pen outline(ink, 1.3f);
    g.DrawPolygon(&outline, rune, 4);
    g.DrawLine(&outline, iconX, iconY - 2.f, iconX, iconY + 2.f);

    constexpr wchar_t counts[][3] = {L"", L"×1", L"×2", L"×3", L"×4", L"×5"};
    SolidBrush label(Color(255, 249, 235, 255));
    g.DrawString(counts[e.curseStacks], 2, font(11.f, true), PointF(x + 14.f, y - 0.5f), &label);

    const float fraction = static_cast<float>(std::clamp(e.curseRemaining / kCurseDuration, 0.0, 1.0));
    SolidBrush track(Color(255, 65, 43, 80));
    SolidBrush gauge(ink);
    g.FillRectangle(&track, x + 3.f, y + 13.f, width - 6.f, 2.f);
    g.FillRectangle(&gauge, x + 3.f, y + 13.f, (width - 6.f) * fraction, 2.f);
}

void Renderer::drawMoltenBadge(Graphics& g, float x, float y, float remaining) {
    constexpr float width = kEnemyBadgeWidth, height = kEnemyBadgeHeight;
    const RectF rect(x, y, width, height);
    fillRound(g, rect, 4.f, Color(242, 42, 22, 15));
    strokeRound(g, rect, 4.f, Color(255, 155, 73, 33), 1.f);

    // Molten droplet (damage) and double down chevron (slow), without a curse-style stack count.
    const PointF drop[] = {{x+11.f,y+2.f},{x+15.f,y+7.f},{x+14.f,y+10.f},
                          {x+11.f,y+11.f},{x+8.f,y+10.f},{x+7.f,y+7.f}};
    SolidBrush ember(Color(255, 255, 162, 68));
    g.FillPolygon(&ember, drop, 6);
    fillCircle(g, x + 11.f, y + 8.5f, 1.5f, Color(255, 255, 234, 157));
    Pen slow(Color(255, 255, 232, 176), 1.4f);
    for (float offset : {0.f, 3.f}) {
        const PointF v[] = {{x+21.f,y+4.f+offset},{x+25.f,y+7.f+offset},{x+29.f,y+4.f+offset}};
        g.DrawLines(&slow, v, 3);
    }

    SolidBrush track(Color(255, 100, 48, 32));
    const float fraction = std::clamp(remaining / kMoltenLinger, 0.f, 1.f);
    g.FillRectangle(&track, x + 3.f, y + 13.f, width - 6.f, 2.f);
    g.FillRectangle(&ember, x + 3.f, y + 13.f, (width - 6.f) * fraction, 2.f);
}

void Renderer::drawWorld(Graphics& g, const Game& game, const Sprites& sprites, const RenderContext& ctx) {
    const World& w = game.world();
    if (!w.twinShears().empty()) {
        if (!game.inTowerFlow())
            for (const auto& shear:w.twinShears()) twinShearArt::scenery(g,shear,false);
        twinShearArt::refract(g,ctx.refraction,w.twinShears());
    }
    float time = ctx.time;
    const SpeciesDef& dragonSp = speciesDef(w.dragon().species);
    uint32_t spColor = dragonSp.color;

    drawDotZones(g, w, sprites, time);
    drawSoulfire(g, w, sprites, SoulfirePass::Ground);

    // 적 공격 예고
    for (const AttackZone& z : w.zones()) {
        float p = std::clamp(z.t / std::max(0.01f, z.windup), 0.f, 1.f);
        BYTE fillA = static_cast<BYTE>(35 + 70 * p);
        if (z.shape == ZoneShape::Fan) {
            // T8 휘두르기: 부채꼴. 안쪽 채움이 꼭짓점에서 바깥으로 자란다
            const Vec2 axis = z.b - z.a;
            const float len = axis.length();
            const float mid = std::atan2(axis.y, axis.x) * 180.f / 3.14159265f;
            const float start = mid - z.arc * 0.5f;
            SolidBrush fb(Color(fillA, 255, 60, 40));
            g.FillPie(&fb, z.a.x - len, z.a.y - len, len * 2.f, len * 2.f, start, z.arc);
            const float r2 = len * p;
            if (r2 > 1.f) {
                SolidBrush ib(Color(80, 255, 40, 20));
                g.FillPie(&ib, z.a.x - r2, z.a.y - r2, r2 * 2.f, r2 * 2.f, start, z.arc);
            }
            Pen pen(Color(230, 255, 80, 60), 2.f);
            g.DrawPie(&pen, z.a.x - len, z.a.y - len, len * 2.f, len * 2.f, start, z.arc);
        } else if (z.shape == ZoneShape::Circle) {
            fillCircle(g, z.a.x, z.a.y, z.radius, Color(fillA, 255, 60, 40));
            fillCircle(g, z.a.x, z.a.y, z.radius * p, Color(80, 255, 40, 20));
            strokeCircle(g, z.a.x, z.a.y, z.radius, Color(230, 255, 80, 60), 2.f);
        } else {
            Vec2 dir = (z.b - z.a).normalized();
            Vec2 n{-dir.y * z.radius, dir.x * z.radius};
            PointF pts[4] = {PointF(z.a.x + n.x, z.a.y + n.y), PointF(z.b.x + n.x, z.b.y + n.y),
                             PointF(z.b.x - n.x, z.b.y - n.y), PointF(z.a.x - n.x, z.a.y - n.y)};
            SolidBrush b(Color(fillA, 255, 60, 40));
            g.FillPolygon(&b, pts, 4);
            Vec2 mid = z.a + (z.b - z.a) * p;
            PointF inner[4] = {PointF(z.a.x + n.x, z.a.y + n.y), PointF(mid.x + n.x, mid.y + n.y),
                               PointF(mid.x - n.x, mid.y - n.y), PointF(z.a.x - n.x, z.a.y - n.y)};
            SolidBrush ib(Color(80, 255, 40, 20));
            g.FillPolygon(&ib, inner, 4);
            Pen pen(Color(230, 255, 80, 60), 2.f);
            g.DrawPolygon(&pen, pts, 4);
        }
    }

    // T8 적 투사체. 적 폴더의 projectile.png(오른쪽으로 날아가는 그림)가 있으면 그것을, 없으면 빛나는 구슬을 그린다.
    for (const EnemyShot& shot : w.enemyShots()) {
        const EnemyDef& sd = enemyDef(shot.kind);
        const Sheet ps = sprites.fxSheet("enemy:" + sd.key, "projectile");
        if (ps.bmp) {
            const float size = std::max(32.f, shot.radius * 5.f);
            const int pf = animFrame(shot.t, 14.f, ps.frames, true);
            const FrameCache::Source cell{ps.bmp, pf * ps.frameW, 0, ps.frameW, ps.frameH};
            const float ang = std::atan2(shot.dir.y, shot.dir.x) * 180.f / 3.14159265f;
            const GraphicsState gs = g.Save();
            g.TranslateTransform(shot.pos.x, shot.pos.y);
            g.RotateTransform(ang);
            drawFrameCached(g, cell, 0.f, 0.f, size, size, false, 0.f, 1.f);
            g.Restore(gs);
        } else {
            const Vec2 tail = shot.pos - shot.dir * shot.radius * 3.f;
            Pen trail(Color(140, 255, 120, 70), shot.radius * 1.2f);
            trail.SetStartCap(LineCapRound);
            trail.SetEndCap(LineCapRound);
            g.DrawLine(&trail, tail.x, tail.y, shot.pos.x, shot.pos.y);
            fillCircle(g, shot.pos.x, shot.pos.y, shot.radius, Color(235, 255, 110, 60));
            fillCircle(g, shot.pos.x, shot.pos.y, shot.radius * 0.5f, Color(255, 255, 230, 180));
        }
    }

    // v0.8: 캐릭터 보기 크기. 그림만 커지고 충돌·사거리 판정은 그대로다.
    const float cs = game.charScale();
    enemyStatusBadges_.clear();
    for (auto& entry : curseFlashes_) entry.second.seen = false;
    const bool layeredFlames = std::any_of(w.dots().begin(), w.dots().end(),
                                         [](const DotZone& zone) { return !zone.flames.empty(); });
    drawWingWake(g, w, sprites);
    drawReforgeZones(g,w,sprites,false);
    std::vector<EnemyHealthLabel> health;
    const bool cleaveImpact = std::any_of(w.fx().begin(), w.fx().end(),
                                         [](const Fx& f) { return f.type == FxType::CleaveImpact; });
    const auto hasBlackwind = [](const DragonActor& actor) {
        return actor.skillCast && actor.skillCast->blackwind;
    };
    const bool blackwind = hasBlackwind(w.dragon()) ||
        std::any_of(w.party().begin(), w.party().end(), [&](const PartyMember& m) { return hasBlackwind(m.actor); });
    const bool bloodseal = std::any_of(w.dots().begin(), w.dots().end(),
                                      [](const DotZone& zone) { return zone.bloodseal.has_value(); });
    const bool redLaw = w.dragon().skillCast && w.dragon().skillCast->redLaw;
    const bool deferHealth = layeredFlames || cleaveImpact || blackwind || bloodseal || redLaw || !w.skyRifts().empty() ||
        !w.twinShears().empty();
    const bool hasSpire = w.dragon().demonSpire || std::any_of(w.party().begin(), w.party().end(),
        [](const PartyMember& member) { return member.actor.demonSpire.has_value(); });
    if (deferHealth || hasSpire) health.reserve(w.enemies().size());
    if (cleaveImpact) drawCleaveImpacts(g, w, sprites, false);
    drawShadowEcho(g,w,sprites,cs,false);
    drawBlackwind(g, w, sprites, cs, false);
    drawRiftLash(g, w, sprites, cs, false);
    for (const auto& zone : w.skyRifts()) {
        skyRiftArt::draw(g,zone,sprites,ctx.refraction.pixels,ctx.refraction.width,ctx.refraction.height);
        markRegion(skyRiftArt::bounds(zone));
    }
    for (const auto& shear : w.twinShears()) twinShearArt::draw(g, shear, sprites, false);
    spireArt::each(w, [&](const auto& spire) {
        const auto p = spire.foot;
        const float z = spire.scale;
        markRegion(RectF(p.x - 67.f*z, p.y - 95.f*z, 134.f*z, 122.f*z));
        for (const auto& link : spire.links) {
            const Vec2 from = spire.nozzle(), to = link.contact;
            const float pad = 24.f*z;
            markRegion(RectF(std::min(from.x,to.x)-pad, std::min(from.y,to.y)-pad,
                             std::fabs(to.x-from.x)+2.f*pad, std::fabs(to.y-from.y)+2.f*pad));
        }
        for (const auto& at : spire.impacts)
            markRegion(RectF(at.x-42.f*z, at.y-42.f*z, 84.f*z, 84.f*z));
        spireArt::structure(g, spire, sprites);
    });
    const Gdiplus::RectF redLawRear = redLawArt::draw(g, w.dragon(), sprites, false, ctx.refraction.pixels, ctx.refraction.width, ctx.refraction.height);
    if (!redLawRear.IsEmptyArea()) markRegion(redLawRear);
    if (layeredFlames) {
        drawSoulfire(g, w, sprites, SoulfirePass::Rear);
    }
    for (const Enemy& e : w.enemies()) {
        const bool towerBoss = game.screen() == Screen::Tower && enemyDef(e.kind).role == EnemyRole::Boss;
        drawEnemy(g, e, sprites, time, cs, nullptr, deferHealth || hasSpire ? &health : nullptr,
                  towerBoss ? 0.f : w.moltenStatusRemaining(e));
    }
    if (layeredFlames) drawSoulfire(g, w, sprites, SoulfirePass::Front);
    if (cleaveImpact) drawCleaveImpacts(g, w, sprites, true);
    drawShadowEcho(g,w,sprites,cs,true);
    drawBlackwind(g, w, sprites, cs, true);
    if (bloodseal) {
        for (const auto& z : w.dots()) if (z.bloodseal) bloodsealArt::foreground(g, z);
    }
    for (const auto& zone : w.skyRifts()) skyRiftArt::castTell(g,zone);
    for (const auto& shear : w.twinShears()) twinShearArt::draw(g, shear, sprites, true);
    spireArt::each(w, [&](const auto& spire) { spireArt::foreground(g, spire, sprites); });
    for (const EnemyHealthLabel& label : health) drawEnemyHealth(g, label);
    drawRiftLash(g, w, sprites, cs, true);

    // v1.6: 본체 뒤 효과(fx_front=0)를 드래곤보다 먼저 그린다.
    // 지금은 fx= 를 적은 스킬이 하나도 없어서 이 층에 걸리는 효과가 없다 — 화면은 그대로다.
    drawProcession(g, w.dragon(), sprites, cs, false);
    drawFx(g,w,sprites,dragonSp,cs,false,ctx.refraction);
    drawBreath(g, w.dragon(), sprites, cs);
    drawSoulfireBreath(g, w, sprites);
    drawSoulfireImpact(g, w, sprites);
    if (game.hasDragon()) warmBreathCache(g, w, sprites, cs);

    // T7: 필드 보스 파티 동료(자동). 조작 드래곤보다 먼저 그려 뒤에 선다.
    for (const PartyMember& m : w.party()) {
        const DragonActor& a = m.actor;
        if (!a.alive) continue;
        drawBreath(g, a, sprites, cs);
        const float ah = cfg::kDragonRadius * 3.f * cs;
        const float acy = a.pos.y + cfg::kDragonRadius - (240.f / 256.f - 0.5f) * ah;
        drawDragon(g, a, sprites, time, a.pos.x, acy, ah, false, true, true, ctx.effectTime);
        const float aTop = acy - ah * 0.5f - (a.carpetCast ? carpet::lift(a.carpetCast->time, cs) : 0.f);
        bar(g, RectF(a.pos.x - 30.f, aTop - 18.f, 60.f, 7.f), a.hp / std::max(1.f, a.stats.maxHp), kHpC);
        drawReforgeHeat(g,a,aTop-8.f);
        text(g, "Lv." + std::to_string(a.level) + " 자동", a.pos.x, aTop - 36.f, 12.f, 0xFFBFD4FF, 1, true, true);
    }

    const DragonActor& d = w.dragon();
    if (d.alive && game.hasDragon()) {
        if (d.shieldTime > 0.f) {
            float pulse = 0.5f + 0.5f * std::sin(time * 5.f);
            fillCircle(g, d.pos.x, d.pos.y, 58.f, Color(static_cast<BYTE>(40 + 30 * pulse), 140, 200, 255));
            strokeCircle(g, d.pos.x, d.pos.y, 58.f, Color(220, 160, 215, 255), 2.5f);
        }
        if (d.hasteTime > 0.f) {
            Pen streak(col(spColor, 0.6f), 2.f);
            for (int i = 0; i < 3; ++i) {
                float yy = d.pos.y - 14.f + i * 14.f;
                float sx = d.facing.x >= 0.f ? -1.f : 1.f;
                g.DrawLine(&streak, d.pos.x + sx * 40.f, yy, d.pos.x + sx * (70.f + 10.f * std::sin(time * 20.f + i)), yy);
            }
        }
        // #49: 시트의 발(240/256 줄)을 판정 원의 아래 끝(pos.y + 반지름)에 맞춘다. 전에는 그림 가운데를
        // pos 에 두어 발이 그보다 아래로 내려갔고(캐릭터를 키울수록 더), 맨 아래 띠에서는 작업 표시줄
        // 밑으로 잘렸다. 판정·이동은 그대로이고 그림만 발 기준으로 선다.
        const float dh = cfg::kDragonRadius * 3.f * cs;
        const float dcy = d.pos.y + cfg::kDragonRadius - (240.f / 256.f - 0.5f) * dh;
        drawDragon(g, d, sprites, time, d.pos.x, dcy, dh, false, true, true, ctx.effectTime);
        const Gdiplus::RectF redLawFront = redLawArt::draw(g,d,sprites,true,ctx.refraction.pixels,ctx.refraction.width,ctx.refraction.height);
        if (!redLawFront.IsEmptyArea()) markRegion(redLawFront);
        const float dTop = dcy - dh * 0.5f - (d.carpetCast ? carpet::lift(d.carpetCast->time, cs) : 0.f);
        float bw = 74.f;
        bar(g, RectF(d.pos.x - bw * 0.5f, dTop - 22.f, bw, 8.f), d.hp / d.stats.maxHp, kHpC);
        drawReforgeHeat(g,d,dTop-10.f);
        text(g, "Lv." + std::to_string(game.dragonRecord().level), d.pos.x, dTop - 42.f,
             13.f, 0xFFFFF3C4, 1, true, true);
    }

    drawReforgeZones(g,w,sprites,true);
    drawReforgeWeld(g,d,sprites,cs);
    for (const auto& member:w.party()) drawReforgeWeld(g,member.actor,sprites,cs);
    drawProjectiles(g, w, sprites, dragonSp, cs);

    drawFx(g,w,sprites,dragonSp,cs,true,ctx.refraction);
    drawProcession(g, d, sprites, cs, true);

    // FX 위에 배지를 그리고 피해 숫자는 기존처럼 가장 뒤에 올린다.
    for (const EnemyStatusBadge& badge : enemyStatusBadges_) drawEnemyStatus(g, badge, time);
    enemyStatusBadges_.clear();
    for (auto it = curseFlashes_.begin(); it != curseFlashes_.end();) {
        if (!it->second.seen) it = curseFlashes_.erase(it);
        else ++it;
    }

    const auto drawFloating=[&](const FloatText& t) {
        const float a=1.f-std::clamp((t.t-t.duration*.6f)/(t.duration*.4f),0.f,1.f);
        const uint32_t c=(t.color&0x00FFFFFF)|(static_cast<uint32_t>(255*a)<<24);
        drawCombatNumber(g,t,c);
    };
    const auto& floating=w.texts();
    if (w.party().size()<3 || floating.size()<36) {
        for (const auto& t:floating) drawFloating(t);
    } else {
        // Keep every distinct/heal/status message. Only mask repeated damage numerals
        // that overprint another identical, newer number at the same screen position.
        std::vector<unsigned char> suppressed(floating.size());
        using NumberBucket=std::tuple<int,int,std::string,uint32_t,int>;
        std::map<NumberBucket,bool> numbers;
        for (size_t i=floating.size();i-->0;) {
            const auto& t=floating[i];
            if (t.text.empty() || t.text.size()>8 || t.text.find_first_not_of("0123456789")!=std::string::npos)
                continue;
            NumberBucket key{static_cast<int>(std::floor(t.pos.x/16.f)),
                             static_cast<int>(std::floor(t.pos.y/14.f)), t.text,t.color,
                             static_cast<int>(t.size*10.f)};
            suppressed[i]=!numbers.try_emplace(std::move(key),true).second;
        }
        for (size_t i=0;i<floating.size();++i)
            if (!suppressed[i]) drawFloating(floating[i]);
    }
}

void Renderer::drawSoulfire(Graphics& g, const World& w, const Sprites& sprites, SoulfirePass pass) {
    const SpeciesDef& species = speciesDef(w.dragon().species);
    std::array<Sheet, kSoulfireFlameVariants> sheets{};
    bool loaded = false;
    const InterpolationMode normalInterpolation = g.GetInterpolationMode();
    // Flame growth changes the destination size each tick. Reuse source cells
    // rather than rebuilding and prefetching scaled bitmaps for each size.
    const auto drawFlameCell = [&](const FrameCache::Source& source, float x, float y,
                                   float width, float height, bool flip, float alpha) {
        if (alpha <= 0.004f || !g.IsVisible(RectF(x - width * 0.5f, y - height * 0.5f, width, height))) return;
        const FrameCache::Source frame = frameCache_.visibleCell(source);
        if (frame.w <= 0 || frame.h <= 0) return;
        // A cropped cell retains the full cell's scale and ground anchor.
        const bool original = frame.bmp == source.bmp;
        const float sx = width / source.w, sy = height / source.h;
        const float offsetX = original ? 0.f : (frame.x + frame.w * 0.5f - source.w * 0.5f) * sx;
        const float offsetY = original ? 0.f : (frame.y + frame.h * 0.5f - source.h * 0.5f) * sy;
        drawFrameDirect(g, frame, x + (flip ? -offsetX : offsetX), y + offsetY,
                        frame.w * sx, frame.h * sy, flip, 0.f, alpha);
    };
    for (const DotZone& zone : w.dots()) {
        if (zone.flames.empty()) continue;
        if (!loaded) {
            g.SetInterpolationMode(InterpolationModeBilinear);
            for (int variant = 0; variant < kSoulfireFlameVariants; ++variant)
                sheets[variant] = sprites.fxSheet(species.key, soulfireLayerKey(variant, pass));
            loaded = true;
        }
        const float age = zone.duration - zone.remaining;
        if (pass == SoulfirePass::Ground && age > 0.f && zone.remaining > 0.f) {
            // Stretch the low flame's ground texture across adjacent trail samples.
            // Keep the narrow painted band around its (64, 108) ground anchor.
            const Sheet& embers = sheets[3];
            if (embers.bmp && embers.frames > 0) {
                const int frame = animFrame(age, 12.f, embers.frames, true);
                const int columns = embers.columns > 0 ? embers.columns : embers.frames;
                const FrameCache::Source band{
                    embers.bmp, embers.frameW * (frame % columns) + 38,
                    embers.frameH * (frame / columns) + 102, 52, 12};
                const float width = zone.radius * 0.60f;
                const float height = zone.flameHeight * 0.22f;
                const float fade = std::min({age / 0.15f, zone.remaining / 0.54f, 1.f});
                drawFlameCell(band, zone.pos.x, zone.pos.y, width, height, false, 0.52f * fade);
            }
        }
        for (const SoulfireFlame& flame : zone.flames) {
            const float local = age - flame.delay;
            if (local < 0.f) continue;
            constexpr float eruptionDuration = 1.2f;
            const bool eruption = flame.variant == 4;
            if (eruption && local >= eruptionDuration) continue;
            const float progress = eruption ? local / eruptionDuration : std::fmod(local, flame.cycle) / flame.cycle;
            const float cycleEnvelope = std::min({progress / 0.18f, (1.f - progress) / 0.21f, 1.f});
            const float flicker = eruption ? cycleEnvelope : 0.40f + 0.60f * cycleEnvelope;
            const float envelope = flicker * std::min({local / 0.13f, zone.remaining / 0.44f, 1.f});
            if (envelope <= 0.f) continue;
            const Sheet& sheet = sheets[flame.variant];
            if (!sheet.bmp || sheet.frames <= 0 || sheet.frameH <= 0) continue;
            const int frame = std::min(sheet.frames - 1, static_cast<int>(progress * sheet.frames));
            const int columns = sheet.columns > 0 ? sheet.columns : sheet.frames;
            const FrameCache::Source source{sheet.bmp, sheet.frameW * (frame % columns),
                                            sheet.frameH * (frame / columns), sheet.frameW, sheet.frameH};
            const Vec2 anchor = zone.pos + flame.offset * zone.radius;
            const float height = zone.flameHeight * flame.size * (0.68f + 0.32f * envelope);
            const float opacity = pass == SoulfirePass::Front ? 0.62f : 0.79f;
            const float width = height * sheet.frameW / sheet.frameH;
            drawFlameCell(source, anchor.x, anchor.y + (0.5f - 108.f / 128.f) * height,
                          width, height, flame.flip, opacity * envelope);
        }
    }
    if (loaded) g.SetInterpolationMode(normalInterpolation);
}

void Renderer::drawSoulfireImpact(Graphics& g, const World& w, const Sprites& sprites) {
    const DragonActor& dragon = w.dragon();
    if (!dragon.skillCast || !dragon.skillCast->soulfireCastId) return;
    const SkillCast& cast = *dragon.skillCast;
    const float age = cast.elapsed - cast.fxTime;
    constexpr float impactTail = 0.18f;
    const float release = std::max(0.f, age - kSoulfireBreathDuration);
    if (release >= impactTail) return;
    const auto contact = w.soulfireBeam(true);
    if (!contact) return;

    const SpeciesDef& species = speciesDef(dragon.species);
    const Sheet impact = sprites.fxSheet(species.key, "soulfire_impact");
    // V5 starts with sparks and expands to a full plume in cell 6.
    // Oscillate only through the mature cells, keeping the same contact anchor.
    constexpr int firstFullFrame = 6;
    const int span = std::max(1, impact.frames - 1 - firstFullFrame);
    const float activeAge = std::min(age, kSoulfireBreathDuration);
    const int tick = static_cast<int>(activeAge * 20.f) % (2 * span);
    const int frame = firstFullFrame + std::min(tick, 2 * span - tick);
    const float life = 1.f - release / impactTail;
    const float alpha = life * life * (3.f - 2.f * life);
    const SkillDef& skill = species.skills[cast.skill];
    const float h = w.skillRadius(skill) * skill.soulfireImpactScale * (0.86f + 0.14f * life);
    const float sign = cast.facingLeft ? -1.f : 1.f;
    drawSheetFrame(g, impact, frame,
                   contact->ground.x + sign * (0.5f - 440.f / 1024.f) * h,
                   contact->ground.y + (0.5f - 700.f / 1024.f) * h, h, cast.facingLeft, 0.f, alpha);
}

void Renderer::drawSoulfireBreath(Graphics& g, const World& w, const Sprites& sprites,const DragonActor* actor) {
    const DragonActor& d = actor ? *actor : w.dragon();
    const auto beam = w.soulfireBeamFor(d);
    if (!beam) return;
    const SkillCast& cast = *d.skillCast;
    const SpeciesDef& species = speciesDef(d.species);
    const SkillDef& skill = species.skills[cast.skill];
    const Sheet sheet = sprites.fxSheet(species.key, "soulfire_beam");
    if (!sheet.bmp || sheet.frames <= 0) return;

    const float body = cfg::kDragonRadius * 3.f * w.sizeScale() * skill.motionAnim.renderScale;
    const float sign = cast.facingLeft ? -1.f : 1.f;
    // The attack cells share one jaw pose. Seat the bright core inside its opening.
    const Vec2 mouth = beam->mouth + Vec2{sign * body / 256.f, 3.f * body / 256.f};
    const Vec2 aim = beam->ground - mouth;
    const float angle = std::atan2(aim.y, aim.x) * 180.f / kPi;
    const float height = aim.length() / 0.75f;
    const bool left = cast.facingLeft;
    constexpr float centerOffset = 0.5f - 160.f / 1024.f;
    const GraphicsState state = g.Save();
    g.TranslateTransform(mouth.x, mouth.y);
    g.RotateTransform(angle);
    g.ScaleTransform(1.f, skill.soulfireWidth);
    g.RotateTransform(left ? -125.f : -55.f);
    const float age = cast.elapsed - cast.fxTime;
    drawSheetFrame(g, sheet, animFrame(age, 20.f, sheet.frames, true),
                   (left ? -1.f : 1.f) * centerOffset * height, centerOffset * height, height, left, 0.f, 0.83f);
    g.Restore(state);

    const Vec2 normal{-aim.y, aim.x};
    for (int i = 0; i < 12; ++i) {
        const float phase = std::fmod(age * (1.7f + 0.23f * (i % 4)) + i * 0.381966f, 1.f);
        const float length = 0.035f + 0.017f * (i % 3);
        const float spread = 0.045f * phase * skill.soulfireWidth;
        const float curl = std::sin(phase * 12.f + i * 2.4f);
        const Vec2 tip = mouth + aim * phase + normal * (spread * curl);
        const Vec2 tail = tip - aim * std::min(phase, length) - normal * (spread * 0.28f);
        const float fade = std::min({phase * 12.f, (1.f - phase) * 8.f, 1.f});
        Pen streak(Color(static_cast<BYTE>(165.f * fade), 159, 255, 230), std::max(0.65f, body * 0.012f));
        g.DrawLine(&streak, tail.x, tail.y, tip.x, tip.y);
    }

    const float ignition = std::clamp(age / .065f, 0.f, 1.f);
    const float fade = std::clamp((kSoulfireBreathDuration - age) / .17f, 0.f, 1.f);
    const float pulse = .5f + .5f * std::cos(age * 11.f);
    const float extent = body * (.34f + ignition * .31f);
    markRegion(RectF(mouth.x - extent, mouth.y - extent, extent * 2.f, extent * 2.f), 3.f);
    const auto emission = g.Save();
    g.TranslateTransform(mouth.x, mouth.y);
    g.RotateTransform(angle);
    g.ScaleTransform(1.f, sign);
    const Sheet crown = sprites.fxSheet(species.key, "soulfire_crown");
    if (crown.bmp)
        drawSheetFrame(g, crown, animFrame(age, 20.f, crown.frames, true),
                       -.06f * extent, 0.f, extent, false, 0.f, fade * (.76f + .24f * pulse));
    const Sheet fragments = sprites.fxSheet(species.key, "soulfire_fragments");
    if (fragments.bmp)
        drawSheetFrame(g, fragments, animFrame(age, 20.f, fragments.frames, true),
                       extent * (.18f + .12f * pulse), 0.f, extent * .93f, false, 0.f,
                       fade * ignition * (.48f + .34f * (1.f - pulse)));
    const Sheet core = sprites.fxSheet(species.key, "soulfire_core");
    if (core.bmp)
        drawSheetFrame(g, core, animFrame(age, 20.f, core.frames, true), 0.f, 0.f,
                       body * (.28f + .10f * pulse), false, 0.f, fade * (.60f + .40f * pulse));
    g.Restore(emission);
}

static void drawMoltenPool(Graphics& g, const MoltenPool& p) {
    const float age = static_cast<float>(p.age);
    const float growT = std::clamp((age + .02f) / .24f, 0.f, 1.f);
    const float grow = .22f + .78f * (1.f - (1.f - growT) * (1.f - growT));
    const float cool = p.cooling ? 1.f - p.coolingFor / kMoltenFade
        : std::clamp((age - kMoltenLifetime) / kMoltenFade, 0.f, 1.f);
    const float heat = 1.f - std::clamp(cool, 0.f, 1.f);
    const float seed = static_cast<float>(p.pattern) * 1.31f;
    const float rx = p.rx * grow, ry = p.ry * grow;
    if (heat <= 0.f) return;
    // 접지 판정의 타원 안에서 비대칭으로 퍼지는, 낮은 쇳물 껍질.
    constexpr float tau = 6.2831853f;
    std::array<PointF, 32> surface{};
    for (size_t i = 0; i < surface.size(); ++i) {
        const float a = tau * static_cast<float>(i) / static_cast<float>(surface.size());
        const float wav = .89f + .059f * std::sin(3.f * a + seed) + .044f * std::sin(7.f * a + seed * .73f);
        surface[i] = {p.foot.x + rx * wav * std::cos(a), p.foot.y + ry * wav * std::sin(a)};
    }
    SolidBrush slag(Color(static_cast<BYTE>(180.f * heat), 48, 32, 37));
    g.FillPolygon(&slag, surface.data(), static_cast<INT>(surface.size()));
    Pen crust(Color(static_cast<BYTE>(163.f * heat), 85, 48, 40), std::max(1.f, rx * .065f));
    g.DrawPolygon(&crust, surface.data(), static_cast<INT>(surface.size()));

    for (int seam = 0; seam < 5; ++seam) {
        const int start = (6 * seam + static_cast<int>(p.pattern % 5)) % static_cast<int>(surface.size());
        const float pulsing = .60f + .40f * std::sin(age * 2.45f + seam * 1.69f + seed);
        const float warm = heat * (.55f + .45f * pulsing);
        PointF strip[5];
        for (int i = 0; i < 5; ++i) {
            const auto pt = surface[static_cast<size_t>((start + i) % static_cast<int>(surface.size()))];
            const float margin = .88f + .033f * std::sin(age * 2.f + i + seam);
            strip[i] = {p.foot.x + (pt.X - p.foot.x) * margin, p.foot.y + (pt.Y - p.foot.y) * margin};
        }
        Pen lip(Color(static_cast<BYTE>(182.f * warm), 221, 67, 24), std::max(1.f, rx * .060f));
        g.DrawLines(&lip, strip, 5);
        Pen ember(Color(static_cast<BYTE>(235.f * warm), 255, 148, 57), std::max(1.f, rx * .027f));
        g.DrawLine(&ember, strip[1], strip[2]);
        if (pulsing > .68f) g.DrawLine(&ember, strip[2], strip[3]);
    }
    for (int vein = 0; vein < 4; ++vein) {
        const float x = p.foot.x + rx * (.18f * vein - .30f + .07f * std::sin(age * 1.9f + vein + seed));
        const float y = p.foot.y + ry * (-.23f + .15f * (vein % 3));
        const float warm = heat * (.66f + .34f * std::sin(age * 2.1f + vein + seed));
        Pen flow(Color(static_cast<BYTE>(151.f * warm), 232, 100, 34), std::max(1.f, rx * .035f));
        PointF path[]{{x - .13f * rx, y + .21f * ry}, {x, y + .10f * ry},
                      {x + .11f * rx, y + .19f * ry}, {x + .26f * rx, y + .05f * ry}};
        g.DrawLines(&flow, path, 4);
    }
    if (age < .34f && !p.cooling) {
        const float t = std::clamp(age / .34f, 0.f, 1.f);
        for (int i = 0; i < 3; ++i) {
            const float dx = (i - 1.f) * rx * t * .66f;
            const float lift = (10.f + 3.f * i) * 4.f * t * (1.f - t);
            fillCircle(g, p.foot.x + dx, p.foot.y - lift, (2.4f - .32f * i) * (1.f - .47f * t),
                       Color(static_cast<BYTE>(211.f * (1.f - t)), 255, 122, 39));
        }
    }
}

void Renderer::drawDotZones(Graphics& g, const World& w, const Sprites& sprites, float time) {
    const auto coolingAge = [](const MoltenPool& pool) {
        return pool.cooling ? std::max(0.0, static_cast<double>(kMoltenFade - pool.coolingFor))
             : pool.age - kMoltenLifetime;
    };
    struct PoolDraw { const MoltenPool* pool; const Sheet* sheet; };
    // 쌓인 동일 위치의 그림만 한 장으로 보여준다. 피해·둔화 판정은 독립적으로 유지된다.
    std::vector<PoolDraw> pools;
    std::vector<Sheet> loaded;
    loaded.reserve(w.party().size() + 1);
    const auto gather = [&](const DragonActor& d) {
        if (d.moltenPools.empty()) return;
        loaded.push_back(sprites.fxSheet(speciesDef(d.species).key, moltenArt::key));
        for (const MoltenPool& p : d.moltenPools) {
            const auto same = std::find_if(pools.begin(), pools.end(), [&](const PoolDraw& entry) {
                const auto& q = *entry.pool;
                return p.foot.x == q.foot.x && p.foot.y == q.foot.y && p.rx == q.rx && p.ry == q.ry;
            });
            if (same == pools.end()) pools.push_back({&p, &loaded.back()});
            else {
                const auto oldCool = coolingAge(*same->pool);
                const auto newCool = coolingAge(p);
                if ((newCool < 0.0 && (oldCool >= 0.0 || p.age < same->pool->age)) ||
                    (oldCool >= 0.0 && newCool >= 0.0 && newCool < oldCool))
                    *same = {&p, &loaded.back()};
            }
        }
    };
    gather(w.dragon());
    for (const auto& member : w.party()) gather(member.actor);
    for (const bool cold : {true, false}) for (const auto& entry : pools) {
        const auto& pool = *entry.pool;
        const double coolAge = coolingAge(pool);
        if ((coolAge >= 0.0) != cold) continue;
        if (!entry.sheet->bmp) {
            drawMoltenPool(g, pool);
            continue;
        }
        const auto pose = moltenArt::sample(pool.age, coolAge, kMoltenFade);
        const auto transform = g.Save();
        // 규격 시트의 접지 앵커를 판정 타원의 중심에 맞춘다.
        g.TranslateTransform(pool.foot.x, pool.foot.y);
        g.ScaleTransform(pool.rx / moltenArt::paintedRadiusX, pool.ry / moltenArt::paintedRadiusY);
        drawSheetFrame(g, *entry.sheet, pose.frame, moltenArt::width * .5f - moltenArt::anchorX,
                       moltenArt::height * .5f - moltenArt::anchorY + pose.drop, moltenArt::height,
                       false, 0.f, pose.opacity);
        g.Restore(transform);
    }
    const SpeciesDef& species = speciesDef(w.dragon().species);
    const uint32_t spColor = species.color;
    // 지속 피해 장판
    for (const DotZone& z : w.dots()) {
        if (z.bloodseal) {
            if (!bloodsealArt::drawFloor(g, z, sprites)) bloodsealArt::ground(g, z);
            continue;
        }
        if (z.soulfireCastId) continue;
        if(z.shadowSmoke) {drawShadowSmoke(g,z,sprites);continue;}
        if (z.spriteSkill >= 0 && z.spriteSkill < static_cast<int>(species.skills.size())) {
            const SkillDef& skill = species.skills[static_cast<size_t>(z.spriteSkill)];
            const Sheet sheet = sprites.fxSheet(species.key, skill.fx);
            if (sheet.bmp && sheet.frames > 0 && sheet.frameH > 0 && skill.radius > 0.f) {
                // Use the cast's stored radius so later changes to character size
                // cannot move the art away from the active damage zone.
                const float scale = z.radius / skill.radius;
                const float h = cfg::kDragonRadius * 3.f * scale * skill.fxScale * skill.fxAnim.renderScale;
                const float x = z.pos.x + skill.fxOffsetX * scale;
                const float y = z.pos.y + skill.fxOffsetY * scale;
                // 2026-11-20: 효과·장판·투사체·숨결은 누를 것이 없으므로 마우스를 받지 않는다(클릭 통과).
                drawSheetFrame(g, sheet, animFrame(z.duration - z.remaining, skill.fxAnim.fps, sheet.frames, false),
                               x, y, h, false, 0.f, skill.fxAlpha);
                continue;
            }
            if (skill.fxZoneSpriteOnly) continue;
        }
        float life = std::clamp(z.remaining / std::max(0.01f, z.duration), 0.f, 1.f);
        fillCircle(g, z.pos.x, z.pos.y, z.radius, col(spColor, 0.22f * (0.4f + 0.6f * life)));
        GraphicsState st = g.Save();
        g.TranslateTransform(z.pos.x, z.pos.y);
        g.RotateTransform(time * 220.f);
        Pen p(col(lighten(spColor, 0.3f), 0.8f * life + 0.2f), 3.f);
        p.SetStartCap(LineCapRound);
        p.SetEndCap(LineCapRound);
        for (int i = 0; i < 3; ++i) {
            g.DrawArc(&p, -z.radius * 0.8f, -z.radius * 0.8f, z.radius * 1.6f, z.radius * 1.6f, i * 120.f, 70.f);
            g.DrawArc(&p, -z.radius * 0.45f, -z.radius * 0.45f, z.radius * 0.9f, z.radius * 0.9f, i * 120.f + 60.f, 60.f);
        }
        g.Restore(st);
    }
}

void Renderer::drawProcession(Graphics& g, const DragonActor& dragon, const Sprites& sprites,
                              float scale, bool inFront) {
    if (!dragon.alive || !dragon.procession) return;
    const ProcessionCast& cast = *dragon.procession;
    const float body = cfg::kDragonRadius * 3.f * scale;
    const float direction = cast.facingLeft ? -1.f : 1.f;
    const auto drawLayer = [&](const char* key, float local, float duration, Vec2 at,
                               float height, float opacity, bool left, bool loop = false) {
        if (local < 0.f || local >= duration) return;
        const Sheet sheet = sprites.fxSheet("revenant", key);
        if (!sheet.bmp) return;
        const float fade = loop ? 1.f : std::min(1.f, (duration - local) / 0.10f);
        const int frame = animFrame(local, sheet.frames / (loop ? 0.48f : duration), sheet.frames, loop);
        drawSheetFrame(g, sheet, frame, at.x, at.y, height, left, 0.f, opacity * fade);
    };
    if (!inFront) {
        drawLayer("procession_ritual", cast.elapsed, 0.72f,
                  cast.origin + Vec2{0.f, body * 0.24f}, body * 1.55f, 0.72f, cast.facingLeft);
    } else {
        drawLayer("procession_soul_eruption", cast.elapsed - 0.48f, 0.52f,
                  cast.origin + Vec2{body * 0.12f * direction, -body * 0.24f}, body, 0.73f, cast.facingLeft);
        drawLayer("procession_spectral_crown", cast.elapsed - 0.70f, 0.80f,
                  cast.origin + Vec2{body * 0.26f * direction, -body * 0.57f}, body * 0.60f, 0.78f, cast.facingLeft);
    }
    for (const ProcessionWave& wave : cast.waves) {
        if (wave.impacted) {
            if (inFront)
                drawLayer("procession_final_impact", wave.age, 0.44f, wave.pos, body * 1.65f, 0.68f, wave.facingLeft);
            else
                drawLayer("procession_aftermath", wave.age, ProcessionCast::aftermath,
                          wave.pos, body * 1.55f, 0.52f, wave.facingLeft);
        } else if (inFront) {
            constexpr float emergenceLead = 0.12f;
            drawLayer("procession_spirit_charge", wave.age - emergenceLead,
                      cast.flightLimit,
                      wave.pos, body * 1.45f, 0.75f, wave.facingLeft, true);
        } else {
            drawLayer("procession_army_emergence", wave.age, 0.31f, wave.pos, body * 1.20f, 0.80f, wave.facingLeft);
        }
    }
}

void Renderer::drawProjectiles(Graphics& g, const World& w, const Sprites& sprites,
                               const SpeciesDef& dragonSp, float cs) {
    // 투사체
    for (const Projectile& p : w.projectiles()) {
        const auto& projectileSp=p.casterSpecies?speciesDef(*p.casterSpecies):dragonSp;
        const uint32_t spColor=projectileSp.color;
        if(projectileSp.key=="shadow") {drawShadowProjectile(g,p,w,sprites,cs);continue;}
        if (p.wingGust) {
            const auto& f=*p.wingGust;
            const float x=p.pos.x+f.direction*f.length*std::clamp(p.t/steelWingGust::travel,0.f,1.f);
            drawWingAtlas(g,sprites,steelWingGust::front,static_cast<int>(p.t*steelWingGust::fps),
                x,p.pos.y+cfg::kDragonRadius,f.length/545.f,.75f*f.scale,f.direction<0.f);
            continue;
        }
        if (p.shatterburst) {
            const auto& f = *p.shatterburst;
            const bool left = f.direction < 0.f;
            const Sheet sh = sprites.fxSheet("steel_dragon", f.impacted ? steelShatter::blastKey : steelShatter::orbKey);
            if (!sh.bmp) continue;
            if (!f.impacted) {
                const float size = 42.f * f.scale;
                const RectF rect(p.pos.x-size*.5f,p.pos.y-size*.5f,size,size);
                if (!g.IsVisible(rect)) continue;
                markRegion(rect, 3.f);
                // Keep the steel opaque while preserving the painted silhouette and sparks.
                const float core=size*(18.7f/steelShatter::orbCell);
                SolidBrush steelCore(Color(255,48,51,57));
                g.FillEllipse(&steelCore,p.pos.x-core,p.pos.y-core,2.f*core,2.f*core);
                drawSheetFrame(g, sh, 0, p.pos.x, p.pos.y, size, left, 0.f, 1.f);
            } else {
                const int frame = animFrame(f.age, steelShatter::fps, steelShatter::frames, false);
                const float sx = f.span / steelShatter::referenceLength;
                const float sy = f.halfHeight / 53.f;
                const float cx = p.pos.x + f.direction * (steelShatter::cw * .5f - steelShatter::pivotX) * sx;
                const float cy = p.pos.y + (steelShatter::ch * .5f - steelShatter::pivotY) * sy;
                const float width = steelShatter::cw * sx, height = steelShatter::ch * sy;
                const RectF rect(cx-width*.5f,cy-height*.5f,width,height);
                if (!g.IsVisible(rect)) continue;
                markRegion(rect, 3.f);
                // Texture is precomposited cloud, sparks, and residue; exactly one draw per plume.
                drawFrameCached(g, {sh.bmp, (frame % steelShatter::cols) * steelShatter::cw,
                    (frame / steelShatter::cols) * steelShatter::ch, steelShatter::cw, steelShatter::ch},
                    cx, cy, width, height, left, 0.f, 1.f);
            }
            continue;
        }
        if (p.carpetBomb) {
            const Vec2 aim = p.carpetBomb->aim;
            drawCarpetSprite(g, sprites, carpet::projectile, p.pos, p.t, p.carpetBomb->scale,
                             std::atan2(aim.y, aim.x) * 180.f / kPi);
            continue;
        }
        if (p.heatBlade) {
            const Vec2 aim = p.heatBlade->aim;
            const bool left = aim.x < 0.f;
            const auto& atlas = heatBlade::atlases[left ? heatBlade::flightLeft : heatBlade::flightRight];
            const Sheet sheet = sprites.fxSheet("steel_dragon", atlas.path);
            const float scale = atlas.scale * p.heatBlade->scale;
            const auto transform = g.Save();
            g.TranslateTransform(p.pos.x, p.pos.y);
            g.RotateTransform(std::atan2(aim.y, aim.x) * 180.f / kPi - (left ? 180.f : 0.f));
            drawSheetFrame(g, sheet, animFrame(p.t, static_cast<float>(atlas.fps), atlas.frames, true),
                           (atlas.width * .5f - atlas.anchorX) * scale,
                           (atlas.height * .5f - atlas.anchorY) * scale,
                           atlas.height * scale, false, 0.f, 1.f);
            g.Restore(transform);
            continue;
        }
        if (p.steelBasic) {
            const Sheet sheet = sprites.fxSheet(projectileSp.key, "basic_projectile");
            if (sheet.frames == 8) {
                const Vec2 aim = p.steelBasic->aim;
                const bool left = aim.x < 0.f;
                const float angle = std::atan2(aim.y, aim.x) * 180.f / kPi - (left ? 180.f : 0.f);
                const float height = 18.f * p.steelBasic->scale;
                // 원본의 탄두 끝 x=990, 중심선 y=144를 월드 투사체 위치에 고정한다.
                const float tip = (990.f - 512.f) / 288.f * height;
                const auto previous = g.Save();
                g.TranslateTransform(p.pos.x, p.pos.y);
                g.RotateTransform(angle);
                drawSheetFrame(g, sheet, animFrame(p.t, kSteelBasicFps, sheet.frames, true),
                               left ? tip : -tip, 0.f, height, left, 0.f, 1.f);
                g.Restore(previous);
                continue;
            }
        }
        // 2026-11-17: fx= 를 적은 스킬이 쏜 발사체는 그 시트를 **현재 위치에** 그린다.
        // Fx 를 쓰지 않는 이유는 Fx 의 시작점·끝점이 고정이라 날아가는 것을 못 따라가서다.
        // 시트가 없거나 스킬을 못 찾으면 전과 똑같이 동그라미로 그린다.
        const SkillDef* ps = (p.skill >= 0 && p.skill < static_cast<int>(projectileSp.skills.size()))
                                 ? &projectileSp.skills[static_cast<size_t>(p.skill)] : nullptr;
        if (p.boneShot && ps) {
            const Sheet sheet = sprites.fxSheet(projectileSp.key, ps->fx);
            if (sheet.bmp) {
                const Vec2 aim = p.boneShot->aim;
                const bool left = aim.x < 0.f;
                const float angle = std::atan2(aim.y, aim.x) * 180.f / kPi - (left ? 180.f : 0.f);
                const float height = cfg::kDragonRadius * 3.f * p.boneShot->scale;
                // 셀의 뼈 끝이 월드 접촉점과 일치하도록 회전 중심을 잡는다.
                const float tipX = 54.667f / 256.f * height * (left ? -1.f : 1.f);
                const float tipY = 5.167f / 256.f * height;
                const auto previous = g.Save();
                g.TranslateTransform(p.pos.x, p.pos.y);
                g.RotateTransform(angle);
                drawSheetFrame(g, sheet, animFrame(p.t, ps->fxAnim.fps, sheet.frames, true),
                               -tipX, -tipY, height, left, 0.f, 1.f);
                g.Restore(previous);
                continue;
            }
        }
        if (p.cleave && ps) {
            const float height = cfg::kDragonRadius * 3.f * p.cleave->scale * ps->fxScale;
            for (const char* layer : {"fragments", "membrane", "edge"}) {
                const bool fragments = std::string_view(layer) == "fragments";
                if (!fragments && p.t >= kCleaveFlight) continue;
                const Sheet sheet = sprites.fxSheet(projectileSp.key, ps->fx + "_" + layer);
                if (!sheet.bmp) continue;
                drawSheetFrame(g, sheet, animFrame(p.t, ps->fxAnim.fps, sheet.frames, false),
                               p.pos.x, p.pos.y, height, p.cleave->direction < 0.f, 0.f, 1.f);
            }
            continue;
        }
        if (ps && !ps->fx.empty()) {
            Sheet sh = sprites.fxSheet(projectileSp.key, ps->fx);
            if (sh.bmp && sh.frames > 0 && sh.frameH > 0) {
                float h = cfg::kDragonRadius * 3.f * cs * ps->fxScale * ps->fxAnim.renderScale;
                if (h > 0.5f) {
                    // 날아가는 쪽을 본다. 목표가 사라졌으면 그냥 오른쪽으로 둔다.
                    bool flip = false;
                    for (const Enemy& e : w.enemies())
                        if (e.id == p.targetId) { flip = e.pos.x < p.pos.x; break; }
                    // 날아가는 그림은 **반복 재생**한다(효과 시트의 1회 재생 규칙과 다르다).
                    drawSheetFrame(g, sh, animFrame(p.t, ps->fxAnim.fps, sh.frames, true), p.pos.x, p.pos.y,
                                   h, flip, 0.f, 1.f);
                    continue;
                }
            }
        }
        float r = p.big ? 11.f : 6.f;
        fillCircle(g, p.pos.x, p.pos.y, r * 2.f, col(spColor, 0.25f));
        fillCircle(g, p.pos.x, p.pos.y, r, col(lighten(spColor, 0.3f)));
        fillCircle(g, p.pos.x, p.pos.y, r * 0.45f, Color(255, 255, 255, 255));
    }
}

void Renderer::drawLegionBillboard(Graphics& g,Bitmap& tile,float left,float top,float w,float h) {
    const bool wasLane=laneRaster_;
    laneRaster_=true;
    drawFrameCached(g,{&tile,0,0,static_cast<int>(tile.GetWidth()),static_cast<int>(tile.GetHeight())},
                    left+w*.5f,top+h*.5f,w,h,false,0.f,1.f);
    laneRaster_=wasLane;
}

void Renderer::drawEnemyPreview(Graphics& g, const Enemy& enemy, const Sprites& sprites,
                                AnimState state, float time, float charScale) {
    frameCache_.beginFrame(sprites.generation());
    drawEnemy(g, enemy, sprites, time, charScale, &state);
}

void Renderer::drawCleaveImpacts(Graphics& g, const World& w, const Sprites& sprites, bool front) {
    const SpeciesDef& species = speciesDef(w.dragon().species);
    for (const Fx& f : w.fx()) {
        if (f.type != FxType::CleaveImpact || f.t < 0.f) continue;
        const Sheet sheet = sprites.fxSheet(species.key, f.key + (front ? "_hit_front" : "_hit_rear"));
        drawSheetFrame(g, sheet, animFrame(f.t, kCleaveImpactFps, sheet.frames, false),
                       f.a.x, f.a.y, f.radius * 1.55f, f.b.x < f.a.x, 0.f, 1.f);
    }
}

void Renderer::drawAnimationPreview(Graphics& g, const World& w, const Sprites& sprites,
                                    float time, bool body, bool effects, float charScale, bool cleaveTarget,
                                    bool statusReview, bool abyssPreview,
                                    twinShearArt::SurfaceView refraction, bool liveLane, PreviewTiming* timing) {
    using Clock=std::chrono::steady_clock;
    struct LaneScope {
        bool& flag;
        bool old;
        ~LaneScope() { flag=old; }
    } laneScope{laneRaster_,laneRaster_};
    laneRaster_=liveLane;
    const auto ms=[](Clock::time_point begin) {
        return std::chrono::duration<double,std::milli>(Clock::now()-begin).count();
    };
    frameCache_.beginFrame(sprites.generation());
    const DragonActor& d = w.dragon();
    const SpeciesDef& species = speciesDef(d.species);
    if (effects && !w.twinShears().empty()) {
        for (const auto& shear:w.twinShears()) twinShearArt::scenery(g,shear,refraction.pixels!=nullptr);
        twinShearArt::refract(g,refraction,w.twinShears());
    }
    if (effects) {
        drawDotZones(g, w, sprites, time);
        drawSoulfire(g, w, sprites, SoulfirePass::Ground);
        drawSoulfire(g, w, sprites, SoulfirePass::Rear);
        drawSoulfireBreath(g, w, sprites);
        drawProcession(g, d, sprites, charScale, false);
        drawFx(g, w, sprites, species, charScale, false);
        drawBreath(g, d, sprites, charScale);
        if (liveLane) for (const auto& member:w.party()) {
            drawBreath(g,member.actor,sprites,charScale);
            drawProcession(g,member.actor,sprites,charScale,false);
        }
    }
    if (effects) {
        drawShadowEcho(g,w,sprites,charScale,false);
        drawBlackwind(g, w, sprites, charScale, false);
        drawRiftLash(g, w, sprites, charScale, false);
        for (const auto& zone : w.skyRifts())
            skyRiftArt::draw(g,zone,sprites,refraction.pixels,refraction.width,refraction.height);
        for (const auto& shear : w.twinShears()) twinShearArt::draw(g, shear, sprites, false);
        redLawArt::draw(g, w.dragon(), sprites, false, refraction.pixels, refraction.width, refraction.height);
    }
    if (effects) spireArt::each(w, [&](const auto& spire) { spireArt::structure(g, spire, sprites); });
    if (effects) {
        drawWingWake(g, w, sprites);
        drawReforgeZones(g,w,sprites,false);
    }
    if(liveLane && !effects) drawShadowLite(g,w,sprites,charScale,false);
    std::vector<Enemy> statusTargets;
    std::vector<EnemyHealthLabel> previewHealth;
    if (statusReview) statusTargets.reserve(w.enemies().size());
    if (statusReview || liveLane) enemyStatusBadges_.clear();
    if (cleaveTarget) {
        if (effects) drawCleaveImpacts(g, w, sprites, false);
        if (body) {
            // Suppress the HUD in the capture while reusing the game's enemy renderer.
            const auto enemyStart=timing?Clock::now():Clock::time_point{};
            std::vector<EnemyHealthLabel> health;
            health.reserve(w.enemies().size());
            for (const Enemy& e : w.enemies()) {
                if (liveLane) {
                    if (e.alive) drawEnemy(g,e,sprites,time,charScale,nullptr,&health,w.moltenStatusRemaining(e));
                    continue;
                }
                Enemy target = e;
                target.stun = 0.f;
                const AnimState state = e.hitFlash > 0.f ? AnimState::Hit : AnimState::Idle;
                if (statusReview) {
                    statusTargets.push_back(target);
                    drawEnemy(g, statusTargets.back(), sprites, time, charScale, &state, &previewHealth,
                              w.moltenStatusRemaining(e), true);
                } else {
                    drawEnemy(g, target, sprites, time, charScale, &state, &health);
                }
            }
            if(timing) timing->enemies=ms(enemyStart);
        }
        if (effects) drawCleaveImpacts(g, w, sprites, true);
    }
    if (effects) {
        drawShadowEcho(g,w,sprites,charScale,true);
        drawBlackwind(g, w, sprites, charScale, true);
        for (const auto& z : w.dots()) if (z.bloodseal) bloodsealArt::foreground(g, z);
        drawRiftLash(g, w, sprites, charScale, true);
        for (const auto& zone : w.skyRifts()) skyRiftArt::castTell(g,zone);
        for (const auto& shear : w.twinShears()) twinShearArt::draw(g, shear, sprites, true);
    }
    if (effects) spireArt::each(w, [&](const auto& spire) { spireArt::foreground(g, spire, sprites); });
    const auto bodyStart=timing?Clock::now():Clock::time_point{};
    const bool steelMotionFx = species.key == "steel_dragon" &&
        (d.anim == AnimState::Idle || d.anim == AnimState::Move ||
         d.anim == AnimState::Fly || d.anim == AnimState::Attack);
    if (body || (effects && (steelMotionFx || species.demonAura || (d.skillCast && (d.skillCast->soulfireCastId ||
            species.skills[d.skillCast->skill].spectralCleave))))) {
        const float height = cfg::kDragonRadius * 3.f * charScale;
        const float cy = d.pos.y + cfg::kDragonRadius - (240.f / 256.f - 0.5f) * height;
        drawDragon(g, d, sprites, time, d.pos.x, cy, height, false, body, effects);
    }
    if (liveLane && body) for (const auto& member:w.party()) {
        const auto& ally=member.actor;
        const float h=cfg::kDragonRadius*3.f*charScale;
        const float y=ally.pos.y+cfg::kDragonRadius-(240.f/256.f-.5f)*h;
        drawDragon(g,ally,sprites,time,ally.pos.x,y,h,false,true,effects);
    }
    if(timing) timing->dragons=ms(bodyStart);
    if (effects) {
        redLawArt::draw(g,d,sprites,true,refraction.pixels,refraction.width,refraction.height);
        if (liveLane) for (const auto& member:w.party())
            redLawArt::draw(g,member.actor,sprites,true);
        drawSoulfire(g, w, sprites, SoulfirePass::Front);
        drawSoulfireImpact(g, w, sprites);
        drawReforgeZones(g,w,sprites,true);
        drawReforgeWeld(g,d,sprites,charScale);
        if (d.reforge) {
            const float y=d.pos.y+cfg::kDragonRadius-cfg::kDragonRadius*3.f*charScale*(240.f/256.f)-22.f;
            bar(g,RectF(d.pos.x-35.f,y,70.f,7.f),d.hp/std::max(1.f,d.stats.maxHp),kHpC);
            drawReforgeHeat(g,d,y+10.f);
        }
        drawProjectiles(g, w, sprites, species, charScale);
        drawFx(g, w, sprites, species, charScale, true);
        drawProcession(g, d, sprites, charScale, true);
        if (liveLane) for (const auto& member:w.party()) {
            drawProcession(g,member.actor,sprites,charScale,true);
            drawReforgeWeld(g,member.actor,sprites,charScale);
        }
    }
    if(liveLane && !effects) drawShadowLite(g,w,sprites,charScale,true);
    if (liveLane && effects) for (const auto& t:w.texts()) {
        const float a=1.f-std::clamp((t.t-t.duration*.6f)/(t.duration*.4f),0.f,1.f);
        drawCombatNumber(g,t,(t.color&0x00ffffff)|(static_cast<uint32_t>(a*255.f)<<24));
    }
    if (abyssPreview && effects) {
        const auto& ledger = d.abyssLedger;
        const float x = d.pos.x - 58.f;
        const float y = d.pos.y - 92.f;
        fillRound(g, RectF(x,y,116.f,39.f),5.f,Color(240,26,13,20));
        text(g, "심연각인 " + std::to_string(ledger.marks) + "/6", x+7.f,y+3.f,11.f,0xFFFF907C);
        text(g, std::to_string(ledger.basicChain)+"/3",x+110.f,y+3.f,10.f,0xFFA89B9D,2);
        for (int i=0;i<abyss::cap;++i) {
            fillRound(g, RectF(x+8.f+static_cast<float>(i)*17.f,y+23.f,13.f,6.f),2.f,
                      i<ledger.marks ? Color(255,249,45,36) : Color(229,82,34,41));
        }
    }
    if (statusReview) {
        for (const EnemyHealthLabel& label : previewHealth) drawEnemyHealth(g, label);
        for (const EnemyStatusBadge& badge : enemyStatusBadges_) drawEnemyStatus(g, badge, time);
    }
    if (statusReview || liveLane) enemyStatusBadges_.clear();
}

// Fx::key 와 같은 fx= 를 적은 스킬을 찾는다. 시트의 재생 설정(fxAnim)이 거기에 있다.
// 같은 fx 이름을 여러 스킬이 쓰면 먼저 적힌 쪽의 설정을 쓴다 — 시트도 한 장만 읽으므로 같다.
static const SkillDef* findSkillByFx(const SpeciesDef& sp, const std::string& fxKey) {
    for (const SkillDef& s : sp.skills) {
        if (s.fx == fxKey || s.fxImpact == fxKey) return &s;
    }
    return nullptr;
}

// v1.6 스프라이트 효과 한 장. 시트가 없으면 false 를 돌려주고, 부르는 쪽이 도형으로 그린다.
//
// 크기·위치 기준 (이 회차가 정했다 — PR 본문 참고)
//  - 기준 높이는 **드래곤 본체와 같다**: cfg::kDragonRadius * 3 * charScale.
//    거기에 fx_scale(본체 대비 배율) 과 [fx.anim] 의 render_scale 을 곱한다.
//    그래서 fx_scale=1 이면 효과가 본체와 같은 높이로 그려진다.
//  - 중심은 Fx::a (발동 지점)이고 fx_offset_y 만큼 세로로 옮긴다(위가 음수, px).
//  - 좌우 뒤집기는 하지 않는다. 효과는 본체 방향을 따르지 않는다(아래·좌우 대칭을 가정).
//
// 단계별 보이기 — 시간을 직접 나누지 않고 Fx::phase()/phaseProgress() 를 쓴다.
//  발동: 0.55 → 1.0 배로 커지며 옅은 데서 또렷해진다
//  지속: 1.0 배, 그대로
//  잔류: 1.0 → 1.18 배로 조금 더 퍼지며 사라진다
static void fxPhaseLook(const Fx& f, float& k, float& alpha) {
    const float q = f.phaseProgress();
    switch (f.phase()) {
        case FxPhase::Windup:
            k = 0.55f + 0.45f * q;
            alpha = 0.35f + 0.65f * q;
            break;
        case FxPhase::Hold:
            k = 1.f;
            alpha = 1.f;
            break;
        case FxPhase::Tail:
            k = 1.f + 0.18f * q;
            alpha = 1.f - q;
            break;
    }
}

bool Renderer::drawFxSheet(Graphics& g, const Fx& f, const Sprites& sprites, const SpeciesDef& sp, float charScale) {
    Sheet sh = sprites.fxSheet(sp.key, f.key);
    if (!sh.bmp || sh.frames <= 0 || sh.frameH <= 0) return false;  // 시트가 없다 — 도형으로 그린다

    const SkillDef* sk = findSkillByFx(sp, f.key);
    AnimDef ad;  // 스킬을 못 찾는 일은 없어야 하지만, 못 찾으면 AnimDef 기본값으로 그린다
    if (sk) {
        ad = sk->fxAnim;
        ad.fps = sk->fxPlaybackFps(f.key);
    }

    if (sk && (sk->coreOverheat || ((sk->boneShot || sk->furnaceBurst) && f.key == sk->fxImpact))) {
        drawSheetFrame(g, sh, animFrame(f.t, ad.fps, sh.frames, false),
                       f.a.x, f.a.y, f.radius, false, 0.f, 1.f);
        return true;
    }
    float k = 1.f, alpha = 1.f;
    fxPhaseLook(f, k, alpha);
    // 스킬마다 정한 투명도를 곱한다(#79). 단계 흐름은 그대로 두고 전체만 옅게 한다.
    if (sk) alpha *= std::clamp(sk->fxAlpha, 0.f, 1.f);
    if (alpha <= 0.004f) return true;  // 다 사라졌다. 그리지 않아도 이 층에서 처리한 것이다

    float base = cfg::kDragonRadius * 3.f * charScale;
    float h = base * f.scale * ad.renderScale * k;
    if (h <= 0.5f) return true;
    // 보정값은 "100% 기준 px"다 — 그려지는 본체 크기에 맞추려면 charScale 을 곱한다.
    // (안 곱하면 캐릭터 크기 10배에서 머리 위 보정이 몸통에 파묻힌다. cfg::kCharScaleMax = 10.0)
    // 뒤집기는 드래곤의 facing 을 끌어오지 않고 Fx 의 발동점 a → 끝점 b 방향으로 판정한다.
    // Burst 처럼 a == b 인 효과는 dirSign 이 +1 로 고정된다 — 방향 없는 원형이라 그게 맞다.
    float dirSign = (f.b.x < f.a.x) ? -1.f : 1.f;
    float cx = f.a.x + f.offsetX * charScale * dirSign;
    float cy = f.a.y + f.offsetY * charScale;
    drawSheetFrame(g, sh, animFrame(f.t, ad.fps, sh.frames, ad.loop), cx, cy, h, /*flip=*/dirSign < 0.f, 0.f,
                   alpha);
    return true;
}

static void drawLineBlast(Graphics& g, const Fx& f, float fade) {
    const float halfWidth = f.radius * (1.f - 0.3f * fade);
    Pen pen(col(f.color, 0.7f * fade), halfWidth * 2.f);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    g.DrawLine(&pen, f.a.x, f.a.y, f.b.x, f.b.y);
    Pen core(Color(static_cast<BYTE>(200 * fade), 255, 255, 255), f.radius * 0.5f);
    g.DrawLine(&core, f.a.x, f.a.y, f.b.x, f.b.y);
}

// 숨결 한 층의 원본 1px 이 논리 몇 px 로 그려지는가. drawBreath 와 캐시 미리 채우기가 같이 쓴다.
static float breathScale(const SpeciesDef& sp, const SkillDef& skill, float range, float charScale) {
    // Keep the visible stream at the configured reach from the mouth, even when
    // the enlarged sprite's muzzle is beyond the center-based hit segment.
    // At alpha 128 the firing body silhouette is 175px high and the core is 88px high.
    // Scale both axes from that thickness so the internal shapes keep their proportions.
    const AnimDef& pose = sp.anims[static_cast<int>(AnimState::Attack)];
    const float silhouetteScale = skill.usesFurnaceBreath() ? breathHit::furnaceFxReferenceScale : pose.renderScale;
    const float bodyHeight = cfg::kDragonRadius * 3.f * charScale * silhouetteScale;
    return breathHit::layeredScale(skill.usesUmbralBreath(), range, bodyHeight);
}

void Renderer::drawBreath(Graphics& g, const DragonActor& dragon, const Sprites& sprites, float charScale) {
    if (!dragon.alive || !dragon.breath) return;
    const BreathCast& cast = *dragon.breath;
    const SpeciesDef& sp = speciesDef(dragon.species);
    const SkillDef& skill = sp.skills[static_cast<size_t>(cast.skill)];
    if (cast.demonBackdraft) {
        using namespace backdraftAtlas;
        const PreparedFxTrack* combined = sprites.fxTrack("demon_backdraft_combined");
        std::array<Sheet, layers.size()> sheets{};
        if (!combined) {
            for (size_t i = 0; i < layers.size(); ++i)
                sheets[i] = sprites.fxSheet(sp.key, std::string("backdraft_") + layers[i]);
        }
        if (combined || std::all_of(sheets.begin(), sheets.end(), [](const Sheet& s) { return s.bmp != nullptr; })) {
            const int tick = blendTick(cast.elapsed);
            const Sample sampleFrame = sample(combined ? static_cast<float>(tick)/blendHz : cast.elapsed);
            // Match Steel Furnace Breath at the same character size, preserving the mouth pivot.
            const float length = steelLengthFit * charScale;
            const float thickness = steelCoreWidthFit * charScale;
            const bool left = cast.aim.x < 0.f;
            const Vec2 start = cast.origin - cast.aim * (anchorX*length);
            const Vec2 finish = start + cast.aim * (static_cast<float>(width)*length);
            const float pad = thickness * std::max(anchorY, static_cast<float>(height) - anchorY);
            markRegion(RectF(std::min(start.x, finish.x) - pad, std::min(start.y, finish.y) - pad,
                             std::fabs(finish.x - start.x) + 2.f * pad,
                             std::fabs(finish.y - start.y) + 2.f * pad), 3.f);
            const auto state = g.Save();
            g.TranslateTransform(cast.origin.x, cast.origin.y);
            g.RotateTransform(std::atan2(cast.aim.y, cast.aim.x) * 57.2957795f);
            if (left) g.ScaleTransform(1.f, -1.f);
            const auto pasteCell = [&](const PreparedFxFrame& tile, float alpha) {
                if (!tile.bitmap) return;
                const float x = (tile.x+tile.w*.5f-anchorX)*length;
                const float y = (tile.y+tile.h*.5f-anchorY)*thickness;
                const float w = tile.w*length, h = tile.h*thickness;
                if (!g.IsVisible(RectF(x-w*.5f,y-h*.5f,w,h))) return;
                // The combined frame is already cropped and premultiplied. Use the original
                // interpolation, including on the first frame and at a tilted aim.
                drawFrameDirect(g,{tile.bitmap.get(),0,0,tile.w,tile.h},x,y,w,h,false,0.f,alpha);
            };
            const auto pastePass = [&](int frame, float alpha) {
                if (alpha < .005f) return;
                frame = std::clamp(frame, 0, frames-1);
                for (const Sheet& sheet : sheets) {
                    const FrameCache::Source source{sheet.bmp, width*(frame % columns),
                                                    height*(frame / columns), width, height};
                    drawFrameDirect(g, source, (width*.5f-anchorX)*length, (height*.5f-anchorY)*thickness,
                                    length*width, thickness*height, false, 0.f, alpha);
                }
            };
            if (combined) {
                if (sampleFrame.fade < .005f || sampleFrame.fade >= .995f) {
                    const int f = sampleFrame.fade >= .995f ? sampleFrame.next : sampleFrame.current;
                    pasteCell((*combined)[f],1.f);
                } else if (const auto* blended = sprites.fxTrack("demon_backdraft_blended")) {
                    pasteCell((*blended)[tick],1.f);
                }
            } else {
                pastePass(sampleFrame.current, 1.f-sampleFrame.fade);
                pastePass(sampleFrame.next, sampleFrame.fade);
            }
            g.Restore(state);
            return;
        }

        const Vec2 tip = cast.origin + cast.aim * cast.range;
        const float radius = cast.radius + 9.f;
        markRegion(RectF(std::min(cast.origin.x, tip.x) - radius, std::min(cast.origin.y, tip.y) - radius,
                         std::fabs(tip.x - cast.origin.x) + 2.f * radius, std::fabs(tip.y - cast.origin.y) + 2.f * radius), 5.f);
        backdraftArt::draw(g, cast);
        return;
    }
    const BreathSheets* pack = sprites.breathSheets(sp.key, skill.layeredBreath);
    const Sheet body = sprites.breathBody(sp, skill);
    const bool furnace = skill.usesFurnaceBreath();
    if (!pack || (!furnace && !body.bmp)) {
        Fx legacy;
        legacy.a = cast.origin;
        legacy.b = cast.origin + cast.aim * cast.range;
        legacy.radius = cast.radius;
        legacy.color = sp.color;
        legacy.key = skill.fx;
        legacy.scale = skill.fxScale;
        legacy.offsetX = skill.fxOffsetX;
        legacy.offsetY = skill.fxOffsetY;
        legacy.windup = skill.fxWindup > 0.f ? skill.fxWindup : cfg::kFxWindup;
        legacy.hold = skill.fxHold > 0.f ? skill.fxHold : cfg::kFxHold;
        legacy.tail = skill.fxTail > 0.f ? skill.fxTail : cfg::kFxTail;
        legacy.duration = legacy.windup + legacy.hold + legacy.tail;
        legacy.t = cast.elapsed;
        if (legacy.t < legacy.duration && !drawFxSheet(g, legacy, sprites, sp, charScale))
            drawLineBlast(g, legacy, 1.f - legacy.t / legacy.duration);
        return;
    }
    const bool umbral = skill.usesUmbralBreath();
    const AnimState bodyState = furnace ? dragon.anim : AnimState::Attack;
    const AnimDef& pose = umbral ? skill.motionAnim : sp.anims[static_cast<int>(bodyState)];
    const float bodyHeight = cfg::kDragonRadius * 3.f * charScale * pose.renderScale;
    const bool left = sp.flipAllowed && (furnace ? dragon.facing.x < 0.f : cast.facingLeft);
    // Mouth landmarks in the right-facing 256px body cells, including the closing frames.
    Vec2 anchor = umbral ? breathHit::shadowMouth[cast.bodyFrame(skill)] : breathHit::revenantMouth;
    if (furnace) {
        const Sheet sheet = sprites.sheet(sp.key, bodyState);
        int index = animFrame(dragon.animTime, pose.fps, sheet.frames, pose.loop);
        bool vent = false;
        if (bodyState == AnimState::Idle && sheet.frames == steel::idleFrames &&
            sprites.fxSheet(sp.key, "idle_vent_body").frames == steel::ventBodyFrames &&
            sprites.fxSheet(sp.key, "idle_vent").frames == steel::ventFrames) {
            const int cycle = animFrame(dragon.animTime, pose.fps, steel::idleCycleFrames, true);
            const int ventEnd = steel::idleFrames + steel::ventFrames;
            vent = cycle >= steel::idleFrames && cycle < ventEnd;
            index = cycle < ventEnd ? cycle : cycle - ventEnd + 1;
        }
        anchor = furnaceBreathMouth(bodyState, index, vent);
    }
    const float bodyAspect = furnace ? 1.f : static_cast<float>(body.frameW) / body.frameH;
    const Vec2 mouth = breathHit::mouthPosition(dragon.pos, anchor, left, bodyHeight, cfg::kDragonRadius, bodyAspect);
    const float scale = breathScale(sp, skill, cast.range, charScale);
    if (scale <= 0.f) return;
    const float halfW = 512.f * scale, halfH = 256.f * scale;

    // 이번 프레임의 그림 key(0~3 시작, 4~11 반복, 12~15 끝).
    // 망령룡의 끝 첫 칸은 반복 그림에서 끝 그림으로 0.096초 동안 넘어간다(blendKey).
    constexpr float loopPhaseSeconds = BreathCast::frameSeconds / 2.5f;
    constexpr float endBlendSeconds = 0.096f;
    const auto loopPhase = [](float time) {
        return static_cast<int>((time + 1e-6f) / loopPhaseSeconds) % 8;
    };
    const int frame = cast.frame();
    int key = frame, blendKey = -1;
    float keyAlpha = 1.f;
    if (frame >= 4 && frame < 12) {
        key = 4 + (umbral ? frame - 4 : loopPhase(cast.elapsed - BreathCast::impactTime));
    } else if (frame == 12 && !umbral) {
        const float elapsed = std::max(0.f, cast.elapsed - cast.tailStart());
        keyAlpha = std::min(1.f, elapsed / endBlendSeconds);
        const float from = cast.tailStart() - BreathCast::impactTime - loopPhaseSeconds * 0.5f;
        blendKey = 4 + loopPhase(from + elapsed);
    }

    const float aimX = furnace ? (left ? -1.f : 1.f) * std::fabs(cast.aim.x) : cast.aim.x;
    if (furnace) {
        const Vec2 tip = mouth + Vec2{aimX, cast.aim.y} * (2.f * halfW - bonestorm::anchorX * scale);
        const float pad = halfH + bonestorm::anchorX * scale;
        markRegion(RectF(std::min(mouth.x, tip.x) - pad, std::min(mouth.y, tip.y) - pad,
                         std::fabs(tip.x - mouth.x) + 2.f * pad, std::fabs(tip.y - mouth.y) + 2.f * pad));
    }
    const GraphicsState state = g.Save();
    g.TranslateTransform(mouth.x, mouth.y);
    g.RotateTransform(std::atan2(cast.aim.y, aimX) * 57.2957795f);
    if (left) g.ScaleTransform(1.f, -1.f);
    const auto paste = [&](int k, float alpha) {
        const auto& tile=pack->frames[static_cast<size_t>(k)];
        if (!tile.bitmap || alpha <= .004f) return;
        const int width=static_cast<int>(tile.bitmap->GetWidth()), height=static_cast<int>(tile.bitmap->GetHeight());
        const float x=(tile.x+width*.5f-bonestorm::anchorX)*scale;
        const float y=(tile.y+height*.5f-256.f)*scale;
        const float w=width*scale, h=height*scale;
        if (!g.IsVisible(RectF(x-w*.5f,y-h*.5f,w,h))) return;
        drawFrameCached(g,{tile.bitmap.get(),0,0,width,height},x,y,w,h,false,0.f,alpha);
    };
    if (blendKey >= 0) paste(blendKey, 1.f - keyAlpha);
    paste(key, keyAlpha);
    if (furnace) {
        const auto overlay = [&](int phase, int frame, float opacity = 1.f) {
            const auto& cell = pack->overlay[phase][frame];
            if (!cell.bitmap || opacity <= 0.f) return;
            const int width = static_cast<int>(cell.bitmap->GetWidth());
            const int height = static_cast<int>(cell.bitmap->GetHeight());
            drawFrameCached(g, {cell.bitmap.get(), 0, 0, width, height},
                            (cell.x + width * .5f - bonestorm::anchorX) * scale,
                            (cell.y + height * .5f - 256.f) * scale,
                            width * scale, height * scale, false, 0.f, opacity);
        };
        constexpr float step = .04f;
        const auto overlayFrame = [](float local, int last) {
            return std::clamp(static_cast<int>((local + 1e-6f) / step), 0, last);
        };
        if (cast.elapsed < BreathCast::impactTime) {
            overlay(0, overlayFrame(cast.elapsed, 11));
        } else if (cast.elapsed < cast.tailStart()) {
            // Keep the final sustain frame for the last 100 ms instead of starting new flames.
            overlay(1, overlayFrame(cast.elapsed - BreathCast::impactTime, 59));
        } else {
            const float tail = cast.elapsed - cast.tailStart();
            const float blend = std::clamp(tail / .08f, 0.f, 1.f);
            overlay(1, 59, 1.f - blend);
            overlay(2, overlayFrame(tail, 11), blend);
        }
    }
    g.Restore(state);
}

void Renderer::warmBreathCache(Graphics& g, const World& w, const Sprites& sprites, float charScale) {
    const DragonActor& d = w.dragon();
    if (!cfg::kFrameCache || !d.alive || d.breath) return;
    const SpeciesDef& sp = speciesDef(d.species);
    for (int s : w.slots()) {
        if (s < 0 || s >= static_cast<int>(sp.skills.size())) continue;
        const SkillDef& skill = sp.skills[static_cast<size_t>(s)];
        if (skill.layeredBreath.empty()) continue;
        const BreathSheets* pack = sprites.breathSheets(sp.key, skill.layeredBreath);
        if (!pack || (!skill.usesFurnaceBreath() && !sprites.breathBody(sp, skill).bmp)) continue;
        const float scale = breathScale(sp, skill, skill.range, charScale);
        if (scale <= 0.f) return;
        int devW = 0, devH = 0;
        frameDeviceSize(g, BreathSheets::kWidth * scale, BreathSheets::kHeight * scale, devW, devH);
        // 크기를 끄는 동안은 맡기지 않는다 — 같은 크기가 몇 프레임 이어진 뒤에 16장을 맡긴다.
        const float devScale = static_cast<float>(devW) / BreathSheets::kWidth;
        if (std::fabs(devScale - breathWarmScale_) > 1e-4f) {
            breathWarmScale_ = devScale;
            breathWarmFrames_ = 0;
        }
        if (++breathWarmFrames_ < cfg::kBreathCacheSettleFrames) return;
        for (const auto& frame : pack->frames) {
            if (!frame.bitmap) continue;
            const int width=static_cast<int>(frame.bitmap->GetWidth()), height=static_cast<int>(frame.bitmap->GetHeight());
            int tileW=0,tileH=0;
            frameDeviceSize(g,width*scale,height*scale,tileW,tileH);
            frameCache_.prefetch({frame.bitmap.get(),0,0,width,height},tileW,tileH,false,0.f,g.GetInterpolationMode());
        }
        return;
    }
}

void Renderer::drawCarpetSprite(Graphics& g, const Sprites& sprites, int layer, Vec2 origin,
                                float time, float size, float degrees, bool flip) {
    const auto& atlas = carpet::atlases[layer];
    if (time < 0.f || (!atlas.loop && time >= atlas.duration())) return;
    const Sheet sheet = sprites.fxSheet("steel_dragon", atlas.key);
    if (!sheet.bmp) return;
    const float scale = atlas.scale * size;
    const float x = (atlas.width * .5f - atlas.anchorX) * scale * (flip ? -1.f : 1.f);
    const float y = (atlas.height * .5f - atlas.anchorY) * scale;
    const float width = atlas.width * scale, height = atlas.height * scale;
    const float angle = degrees * kPi / 180.f;
    const float cosine = std::cos(angle), sine = std::sin(angle);
    const float rx = std::fabs(cosine) * width * .5f + std::fabs(sine) * height * .5f;
    const float ry = std::fabs(sine) * width * .5f + std::fabs(cosine) * height * .5f;
    const Vec2 center = origin + Vec2{x * cosine - y * sine, x * sine + y * cosine};
    markRegion(RectF(center.x - rx, center.y - ry, 2.f * rx, 2.f * ry));
    const auto transform = g.Save();
    g.TranslateTransform(origin.x, origin.y);
    if (degrees != 0.f) g.RotateTransform(degrees);
    drawSheetFrame(g, sheet, animFrame(time, static_cast<float>(atlas.fps), atlas.frames, atlas.loop),
                   x, y, atlas.height * scale, flip, 0.f, 1.f);
    g.Restore(transform);
}

bool Renderer::drawBlackwindLayer(Graphics& g, const Sprites& sprites, int atlasIndex, int frame, Vec2 pivot,
                                  float scale, bool flip, float alpha, float flash) {
    const auto& a = demonBlackwind::atlases[static_cast<size_t>(atlasIndex)];
    const Sheet sheet = sprites.fxSheet("demon", std::string("blackwind_") + a.key);
    if (!sheet.bmp) return false;
    const float width = a.width * scale, height = a.height * scale;
    const float x = pivot.x + (flip ? -1.f : 1.f) * (a.width * .5f - a.anchorX) * scale;
    const float y = pivot.y + (a.height * .5f - a.anchorY) * scale;
    markRegion(RectF(x - width * .5f, y - height * .5f, width, height), 2.f);
    drawSheetFrame(g, sheet, frame, x, y, height, flip, flash, alpha);
    return true;
}

// Shadow uses one image per visible tell, contact or trail, even in the reduced-FX view.
void Renderer::drawShadowSmoke(Graphics& g,const DotZone& z,const Sprites& sprites) {
    const Sheet sh=sprites.fxSheet("shadow","smoke_trap");
    if(!sh.bmp || sh.frames<4) return;
    const float t=z.duration-z.remaining;
    const int frame=t<.18f?0:z.remaining<.24f?3:1+static_cast<int>(t*7.f)%2;
    const float opacity=.91f*std::clamp(z.remaining/.23f,0.f,1.f);
    drawSheetFrame(g,sh,frame,z.pos.x,z.pos.y-4.f,z.radius*2.22f,false,0.f,opacity);
}
void Renderer::drawShadowProjectile(Graphics& g,const Projectile& p,const World& w,const Sprites& sprites,float scale) {
    if(!p.alive) return;
    const Sheet sh=sprites.fxSheet("shadow","moon_spike");
    if(!sh.bmp || sh.frames<4) return;
    Vec2 aim{1.f,0.f};
    for(const auto& e:w.enemies()) if(e.id==p.targetId) {aim=(e.pos-p.pos).normalized();break;}
    const bool left=aim.x<0.f;
    const float angle=std::atan2(aim.y,aim.x)*180.f/kPi-(left?180.f:0.f);
    const int frame=p.t<.07f?0:1+static_cast<int>(p.t*15.f)%2;
    const float h=(p.big?71.f:40.f)*scale;
    drawSheetFrame(g,sh,frame,p.pos.x+(left?1.f:-1.f)*h*.12f,p.pos.y,h,left,angle,1.f);
}
void Renderer::drawShadowSprite(Graphics& g,const Fx& f,const Sprites& sprites,float scale) {
    if(f.key.empty()) return;
    if(f.key=="claw" || f.key=="barrier") {
        if(f.casterSpecies) drawFxSheet(g,f,sprites,speciesDef(*f.casterSpecies),scale);
        return;
    }
    const bool impact=f.key=="moon_spike_impact";
    const Sheet sh=sprites.fxSheet("shadow",impact?"moon_spike":f.key);
    if(!sh.bmp || sh.frames<4) return;
    const float p=std::clamp(f.t/std::max(.01f,f.duration),0.f,1.f);
    const bool left=f.b.x<f.a.x;
    const auto phase=[](float t,float a,float b,float c) {return t<a?0:t<b?1:t<c?2:3;};
    int frame=phase(p,.15f,.42f,.68f);
    float x=f.a.x,y=f.a.y,h=94.f*scale,a=std::min(1.f,(1.f-p)*3.f);
    if(f.key=="eclipse_wings") {
        frame=phase(f.t,.31f,.73f,.99f);
        h=2.22f*f.radius;y-=h*.15f;
        a*=f.t<.20f?.5f+f.t*2.5f:1.f;
    } else if(f.key=="three_umbrae") {
        x+=(left?-1.f:1.f)*203.f*scale;
        h=462.f*scale;
    } else if(f.key=="backlash") {
        h=2.16f*f.radius;
    } else if(f.key=="shade_mend") {
        h=104.f*scale;y-=16.f*scale;
    } else if(f.key=="wisp_haste") {
        x+=(left?1.f:-1.f)*25.f*scale;h=125.f*scale;
    } else if(impact) {
        frame=sh.frames-1;
        h=2.f*f.radius;
    }
    drawSheetFrame(g,sh,frame,x,y,h,left,0.f,a);
}
void Renderer::drawShadowLite(Graphics& g,const World& w,const Sprites& sprites,float scale,bool front) {
    if(!front) {
        for(const auto& z:w.dots()) if(z.shadowSmoke) drawShadowSmoke(g,z,sprites);
        const auto breath=[&](const DragonActor& d) {
            if(d.breath && speciesDef(d.species).key=="shadow") drawBreath(g,d,sprites,scale);
        };
        breath(w.dragon());
        for(const auto& m:w.party()) breath(m.actor);
    } else {
        for(const auto& p:w.projectiles()) if(p.casterSpecies && speciesDef(*p.casterSpecies).key=="shadow")
            drawShadowProjectile(g,p,w,sprites,scale);
    }
    drawShadowEcho(g,w,sprites,scale,front);
    for(const auto& f:w.fx()) if(f.t>=0.f && f.inFront==front && f.casterSpecies && speciesDef(*f.casterSpecies).key=="shadow")
        drawShadowSprite(g,f,sprites,scale);
}

void Renderer::drawShadowEcho(Graphics& g,const World& w,const Sprites& sprites,float scale,bool front) {
    const auto active=[](const DragonActor& d) {
        return d.alive && d.skillCast && d.skillCast->shadowEcho.has_value();
    };
    if (!active(w.dragon()) && std::none_of(w.party().begin(),w.party().end(),
         [&](const PartyMember& member) { return active(member.actor); })) return;
    const Sheet smoke=sprites.fxSheet("shadow","echo_dash");
    const Sheet snap=sprites.fxSheet("shadow","echo_snap");
    const Sheet body=sprites.skillSheet("shadow","echo_dash");
    const auto sat=[](float v){return std::clamp(v,0.f,1.f);};
    const auto draw=[&](const DragonActor& d) {
        if(!d.alive || !d.skillCast || !d.skillCast->shadowEcho)return;
        const auto& cast=*d.skillCast;
        const auto& route=*cast.shadowEcho;
        const Vec2 line=route.end-route.from;
        const Vec2 axis=line.normalized();
        const Vec2 side{-axis.y,axis.x};
        const float age=cast.elapsed, p=shadowEcho::progress(age);
        const float veil=1.f-sat((age-.66f)/.26f);
        const float baseline=cfg::kDragonRadius*3.f*scale;
        if(!front) {
            if(age<shadowEcho::depart && smoke.bmp) {
                drawSheetFrame(g,smoke,animFrame(age,25.f,smoke.frames,false),route.from.x,route.from.y+15.f*scale,
                               124.f*scale,cast.facingLeft,0.f,.82f*sat(age/.09f));
            }
            if(p>0.f) for(int i=0;i<4;++i) {
                const float q=p-(i+1)*.14f;
                if(q<0.f)continue;
                const Vec2 at=route.from+line*q+side*((i%2==0?1.f:-1.f)*scale*(3.f+4.f*i));
                const float local=age-(shadowEcho::depart+.045f*(3-i));
                if(smoke.bmp) drawSheetFrame(g,smoke,animFrame(local,25.f,smoke.frames,false),
                                              at.x,at.y+12.f*scale,(147.f-10.f*i)*scale,
                                              cast.facingLeft,0.f,veil*(.85f-.075f*i));
                if(body.bmp && i<2 && age<.65f) {
                    const float a=.30f*(1.f-sat((age-.45f)/.20f))*(1.f-.35f*i);
                    const float cy=at.y+cfg::kDragonRadius-(240.f/256.f-.5f)*baseline;
                    drawSheetFrame(g,body,6+i*2,at.x,cy,baseline,cast.facingLeft,0.f,a);
                }
            }
            return;
        }
        if(age<shadowEcho::hit || !cast.hitDone)return;
        const float phase=sat((age-shadowEcho::hit)/.27f);
        const Vec2 impact=route.end-line*phase;
        if(snap.bmp) drawSheetFrame(g,snap,animFrame(age-shadowEcho::hit,25.f,snap.frames,false),
                                  impact.x,impact.y,152.f*scale,!cast.facingLeft,0.f,1.f-.72f*phase);

    };
    draw(w.dragon());
    for(const auto& member:w.party())draw(member.actor);
}

void Renderer::drawBlackwind(Graphics& g, const World& w, const Sprites& sprites, float charScale, bool front) {
    const auto draw = [&](const DragonActor& caster) {
        if (!caster.alive || !caster.skillCast || !caster.skillCast->blackwind) return;
        const auto& cast = *caster.skillCast;
        const auto& zone = *cast.blackwind;
        const int frame = demonBlackwind::frame(cast.elapsed);
        const float px = zone.radius / demonBlackwind::radiusX;
        const auto layer = [&](int atlas) {
            return drawBlackwindLayer(g, sprites, atlas, frame, zone.center, px, cast.facingLeft);
        };
        if (front) {
            layer(3);
            layer(4);
            if (cast.hitDone && frame < 25) {
                for (Vec2 foot : zone.impacts)
                    drawBlackwindLayer(g, sprites, 5, frame, foot, .90f * charScale, false);
            }
        } else {
            layer(0);
            if (!layer(1) && !cast.hitDone) {
                const float ry = demonBlackwind::radiusY * px;
                Pen edge(Color(204, 212, 41, 29), 1.5f);
                g.DrawEllipse(&edge, zone.center.x - zone.radius, zone.center.y - ry, 2.f * zone.radius, 2.f * ry);
                markRegion(RectF(zone.center.x - zone.radius, zone.center.y - ry, 2.f * zone.radius, 2.f * ry), 2.f);
            }
            layer(2);
        }
    };
    draw(w.dragon());
    for (const auto& m : w.party()) draw(m.actor);
}

void Renderer::drawRiftLash(Graphics& g, const World& w, const Sprites& sprites, float charScale, bool front) {
    const auto render = [&](const DragonActor& caster) {
        if (!caster.riftLash) return;
        const RiftLashCast& cast = *caster.riftLash;
        const float size = std::clamp(cast.targetRadius * 3.9f, 78.f, 182.f) * charScale;
        const float side = cast.facingLeft ? -1.f : 1.f;
        const float x = cast.anchor.x + (128.f - demonRift::pivotX) * size / 256.f * side;
        const float y = cast.anchor.y + cast.targetRadius * .12f + (128.f - demonRift::pivotY) * size / 256.f;
        const int frame = demonRift::frame(cast.elapsed);
        if (frame >= 20 || (front && !cast.hit && frame >= 15)) return;
        // Mark the effect region independently: the target (or the entire enemy wave) may have died.
        markRegion(RectF(x - size * .5f, y - size * .5f, size, size), 2.f);
        const auto layer = [&](const char* key) {
            drawSheetFrame(g, sprites.fxSheet("demon", key), frame, x, y, size, cast.facingLeft, 0.f, 1.f);
        };
        if (front) {
            if (frame < 15) layer("demon_rift_lash");
            if (cast.hit) layer("demon_rift_hit");
        } else {
            layer("demon_rift_rift");
        }
    };
    render(w.dragon());
    for (const auto& member : w.party()) render(member.actor);
}

// Main link: charcoal key line and a narrow scarlet rim. Points remain in
// world-space at contact; as it fades, the tail collapses toward the hit.
static void drawRiftboltLink(Graphics& g, const Fx& f) {
    const float q = std::clamp(f.t / f.duration, 0.f, 1.f);
    const float fade = std::pow(1.f - q, 1.15f);
    const Vec2 delta = f.b - f.a;
    const float gap=delta.length();
    const float overlap=std::clamp(1.f-gap/(f.radius*12.f),0.f,1.f);
    const float lift=f.radius*(2.7f + overlap*(5.5f + 1.4f*std::fmod(f.scale,3.f)));
    const float spreadSign=(static_cast<int>(f.scale)%2==0)?1.f:-1.f;
    const int phase = static_cast<int>(f.t * 60.f) / 2;
    const float seed = std::sin(f.b.x * .15f + f.b.y * .25f);
    const auto opacity = [&](float a) { return static_cast<BYTE>(std::clamp(a * fade, 0.f, 255.f)); };
    const auto point = [&](float along, float lateral) {
        const float arch=std::sin(along*3.14159265f);
        const Vec2 p=f.a+delta*along+Vec2{overlap*spreadSign*arch*f.radius*2.1f+lateral*.38f,
                                         -arch*lift+lateral};
        return PointF(p.x, p.y);
    };
    PointF poly[9];
    for (int i = 0; i < 9; ++i) {
        const float a = q * q * .58f + (1.f - q * q * .58f) * i / 8.f;
        const float s = (i == 0 || i == 8) ? 0.f : std::sin(i * 7.1f + phase * 1.7f + seed) *
            f.radius * (1.65f - .5f * q);
        poly[i] = point(a, s);
    }
    Pen outer(Color(opacity(150.f), 65, 65, 73), f.radius * (1.85f - .45f * q));
    Pen rim(Color(opacity(245.f), 222, 41, 28), f.radius * (1.43f - .45f * q));
    Pen core(Color(opacity(255.f), 18, 18, 20), f.radius * (.91f - .25f * q));
    for (Pen* p : {&outer, &rim, &core}) {
        p->SetLineJoin(LineJoinBevel);
        g.DrawLines(p, poly, 9);
    }
    if (q < .65f && delta.length() > f.radius * 5.f) {
        Pen fork(Color(opacity(190.f), 240, 40, 28), f.radius * .19f);
        for (int i : {2, 5}) {
            const float sign = i == 2 ? 1.f : -1.f;
            const PointF branch[3] = {poly[i], point(i / 8.f + .11f, sign * f.radius * (2.3f + q)),
                point(i / 8.f + .24f, sign * f.radius * (.8f + q))};
            g.DrawLines(&fork, branch, 3);
        }
    }
    const float spread = f.radius * (1.1f + q * 3.4f);
    Pen strike(Color(opacity(210.f), 255, 99, 53), std::max(1.f, f.radius * .23f));
    for (int i = 0; i < 5; ++i) {
        const float a = i * 1.256637f + seed;
        const Vec2 ray{std::cos(a), std::sin(a)};
        const Vec2 start = f.b + ray * spread * .55f;
        const Vec2 end = f.b + ray * spread;
        g.DrawLine(&strike, start.x, start.y, end.x, end.y);
    }
    if (q < .36f)
        fillCircle(g, f.b.x, f.b.y, f.radius * (1.0f - q), Color(opacity(220.f * (1.f - 2.f * q)), 255, 109, 65));
}

static void drawRecallGate(Graphics& g, Vec2 center, float height, float open,
                           float opacity, float angle, bool active) {
    using Gdiplus::PointF;
    const float h = height * .49f;
    const float w = height * (.055f + .16f * open);
    const auto alpha = [&](float a) { return static_cast<BYTE>(std::clamp(a * opacity, 0.f, 255.f)); };
    const PointF rim[] = {
        {center.x + w * .10f, center.y - h}, {center.x + w * .76f, center.y - h * .68f},
        {center.x + w, center.y - h * .24f}, {center.x + w * .76f, center.y + h * .59f},
        {center.x, center.y + h}, {center.x - w * .74f, center.y + h * .66f},
        {center.x - w, center.y + h * .12f}, {center.x - w * .67f, center.y - h * .60f}
    };
    SolidBrush depth(Color(alpha(230.f), 90, 16, 14));
    g.FillPolygon(&depth, rim, 8);
    const PointF fold[] = {
        {center.x + w * .1f, center.y - h * .96f}, {center.x + w * .43f, center.y - h * .41f},
        {center.x + w * .20f, center.y + h * .56f}, {center.x, center.y + h * .96f},
        {center.x - w * .72f, center.y + h * .65f}, {center.x - w * .93f, center.y + h * .12f},
        {center.x - w * .63f, center.y - h * .58f}
    };
    SolidBrush abyss(Color(alpha(235.f), 19, 15, 19));
    g.FillPolygon(&abyss, fold, 7);
    Pen outline(Color(alpha(active ? 255.f : 213.f), 226, 41, 26), std::max(1.f, height * .027f));
    outline.SetLineJoin(LineJoinBevel);
    g.DrawPolygon(&outline, rim, 8);
    Pen stripe(Color(alpha(205.f), 247, 56, 31), std::max(1.f, height * .017f));
    for (int i = 0; i < 5; ++i) {
        const float phase = angle + static_cast<float>(i) * 1.256637f;
        const float x = center.x + std::cos(phase) * w * 1.38f;
        const float y = center.y + std::sin(phase) * h * .80f;
        const float d = (i % 2 == 0 ? 1.f : -1.f) * height * .067f;
        g.DrawLine(&stripe, x, y, x + d, y - d * .7f);
    }
}

static void drawRecallTransit(Graphics& g, const Fx& fx) {
    const float q = std::clamp(fx.t / fx.duration, 0.f, 1.f);
    const float open = std::clamp(q * 7.f + .2f, 0.f, 1.f) *
                       (1.f - std::clamp((q - .53f) / .47f, 0.f, 1.f));
    const float a = std::clamp(1.f - q * q, 0.f, 1.f);
    const Vec2 aPos = fx.a - Vec2{0.f, fx.radius * .14f};
    const Vec2 bPos = fx.b - Vec2{0.f, fx.radius * .14f};
    const Vec2 aim = (fx.b - fx.a).normalized();
    const Vec2 normal{-aim.y, aim.x};
    const float phase = q * 9.f;
    // Short tapering strokes indicate a route, not a hitbox or beam.
    for (int i = 0; i < 7; ++i) {
        const float u = .09f + i * .125f;
        const Vec2 base = aPos + (bPos - aPos) * u;
        const float decay = 1.f - std::clamp(q * 1.35f - u * .28f, 0.f, 1.f);
        const Vec2 o = normal * (std::sin(i * 1.8f + phase) * fx.radius * .054f);
        const Vec2 wing = aim * (fx.radius * (.045f + .065f * decay));
        Pen mist(Color(static_cast<BYTE>(150.f * decay), 67, 55, 59), std::max(1.f, fx.radius * .033f));
        Pen trace(Color(static_cast<BYTE>(216.f * decay), 208, 31, 21), std::max(1.f, fx.radius * .015f));
        g.DrawLine(&mist, base.x + o.x - wing.x, base.y + o.y - wing.y,
                   base.x + o.x + wing.x, base.y + o.y + wing.y);
        g.DrawLine(&trace, base.x - wing.x, base.y - wing.y, base.x + wing.x, base.y + wing.y);
    }
    drawRecallGate(g, aPos, fx.radius, open, a * .83f, phase, false);
    drawRecallGate(g, bPos, fx.radius, open, a, -phase, true);
}

void Renderer::drawFx(Graphics& g, const World& w, const Sprites& sprites, const SpeciesDef& sp, float charScale,
                      bool inFront,twinShearArt::SurfaceView raster) {
    if (!w.manifestations().empty()) {
        const auto body=sprites.fxSheet("revenant","manifestation_body");
        const auto aura=sprites.fxSheet("revenant","manifestation_aura");
        const auto vanish=sprites.fxSheet("revenant","manifestation_vanish");
        const auto eased=[](float f){f=std::clamp(f,0.f,1.f);return f*f*(3.f-2.f*f);};
        for (const auto& m:w.manifestations()) {
            const auto& a=m.proxy;
            if (!inFront) {
                if (a.breath) drawBreath(g,a,sprites,charScale);
                if (a.skillCast && a.skillCast->soulfireCastId) drawSoulfireBreath(g,w,sprites,&a);
                continue;
            }
            const bool left=a.facing.x<0.f;
            const float h=130.f*charScale;
            const float lift=a.skillCast && a.skillCast->soulfireCastId
                ? std::sin(std::clamp(a.skillCast->elapsed/a.skillCast->lockTime,0.f,1.f)*kPi)*34.f*charScale:0.f;
            const float foot=a.pos.y+cfg::kDragonRadius-lift;
            const float phase=m.age;
            const float alpha=eased((phase-.17f)/.60f)*(1.f-eased((phase-2.0f)/.47f));
            if (body.bmp && alpha>.002f) {
                const int pose=std::clamp(static_cast<int>((phase-.86f)*25.f),0,body.frames-1);
                drawSheetFrame(g,body,pose,a.pos.x,foot-h*(128.f/144.f-.5f),h,left,0.f,.97f*alpha);
            }
            const float veil=eased((phase-.20f)/.59f)*(1.f-eased((phase-2.03f)/.84f));
            if(aura.bmp && veil>.002f) drawSheetFrame(g,aura,static_cast<int>(phase*50.f)%aura.frames,
                a.pos.x,foot-h*(244.f/272.f-.5f),h,left,0.f,veil);
            const int endFrame=static_cast<int>((phase-1.64f)*50.f);
            if(vanish.bmp && phase>=1.64f && endFrame>=0 && endFrame<vanish.frames)
                drawSheetFrame(g,vanish,endFrame,a.pos.x,foot-h*(244.f/272.f-.5f),h,left,0.f,1.f);
        }
    }
    const auto drawEmber = [&](const DragonActor& caster) {
        if (!caster.alive || !caster.emberSweep) return;
        using namespace emberSweep;
        const auto& c=*caster.emberSweep;
        const float t=c.elapsed;
        const auto blit=[&](Bitmap* bmp,const RectF& dst,const RectF& src,bool flip,float alpha) {
            if (!g.IsVisible(dst)) return;
            markRegion(dst,2.f);
            ImageAttributes fade;
            const bool faded=alpha<.996f;
            if (faded) {
                ColorMatrix cm={{{1,0,0,0,0},{0,1,0,0,0},{0,0,1,0,0},{0,0,0,alpha,0},{0,0,0,0,1}}};
                fade.SetColorMatrix(&cm);
            }
            if (!flip) {
                g.DrawImage(bmp,dst,src.X,src.Y,src.Width,src.Height,UnitPixel,faded?&fade:nullptr);
            } else {
                const PointF out[]{{dst.GetRight(),dst.Y},{dst.X,dst.Y},{dst.GetRight(),dst.GetBottom()}};
                g.DrawImage(bmp,out,3,src.X,src.Y,src.Width,src.Height,UnitPixel,faded?&fade:nullptr);
            }
        };
        std::array<const PreparedFxTrack*,atlases.size()> tracks{};
        std::array<bool,atlases.size()> looked{};
        const auto cropped=[&](const PreparedFxTrack* track,int frame,Vec2 p,float size,bool flip,float alpha) {
            if (!track) return false;
            if (frame<0 || frame>=static_cast<int>(track->size()) || alpha<=.009f) return true;
            const auto& cell=(*track)[static_cast<size_t>(frame)];
            if (!cell.bitmap) return true;  // authored blank frame
            const float px=artScale*c.scale*size;
            const float ox=flip ? pivotX-cell.x-cell.w : cell.x-pivotX;
            const RectF dst(p.x+ox*px,p.y+(cell.y-pivotY)*px,cell.w*px,cell.h*px);
            // Frames are already trimmed and premultiplied; avoid one cached resize per size variant.
            blit(cell.bitmap.get(),dst,RectF(0,0,static_cast<float>(cell.w),static_cast<float>(cell.h)),flip,alpha);
            return true;
        };
        const auto tile=[&](int layer,int frame,Vec2 p,float size,bool flip,float alpha=1.f) {
            const auto& a=atlases[layer];
            if (frame<0 || frame>=a.frames || alpha<=.009f) return;
            if (!looked[layer]) {
                tracks[layer]=sprites.fxTrack(a.key);
                looked[layer]=true;
            }
            if (cropped(tracks[layer],frame,p,size,flip,alpha)) return;
            const Sheet sh=sprites.fxSheet("steel_dragon",a.key);
            if (!sh.bmp) return;
            const float px=artScale*c.scale*size;
            const RectF dst(p.x-pivotX*px,p.y-pivotY*px,cellW*px,cellH*px);
            const RectF src(static_cast<float>(cellW*(frame%cols)),static_cast<float>(cellH*(frame/cols)),
                            static_cast<float>(cellW),static_cast<float>(cellH));
            blit(sh.bmp,dst,src,flip,alpha);
        };
        if (t>=begin && t<finish+.28f) {
            const auto edge=c.endpoint(t);
            const float fade=1.f-ease((t-first)/.98f);
            if (!inFront && fade>.01f) {
                const float unitX=traceStep*c.scale, sign=c.left?-1.f:1.f;
                const float length=std::fabs(edge.x-c.nearPoint.x);
                const int marks=static_cast<int>(length/unitX);
                if (const auto* track=sprites.fxTrack("ember_trace_strip");
                    track && !track->empty() && track->front().bitmap) {
                    const auto& strip=track->front();
                    const float scale=unitX/tracePixelsPerMark;
                    for (int start=0;start<marks;start+=traceMarks) {
                        const int n=std::min(traceMarks,marks-start);
                        const float x=c.nearPoint.x+sign*start*unitX;
                        const float w=n*unitX, h=traceHeight*scale;
                        const RectF dst(c.left?x-w:x,edge.y-.5f*h,w,h);
                        blit(strip.bitmap.get(),dst,RectF(0,0,static_cast<float>(n*tracePixelsPerMark),
                             static_cast<float>(traceHeight)),c.left,fade);
                    }
                }
            }
            const float power=ease((t-begin)/.040f)*ease((end-t)/.064f);
            if (!inFront && power>.009f) {
                // Reuse the ground art under the ray; it is separate from stationary heat patches.
                const int key=8+static_cast<int>((t-begin)*34.f)%3;
                const float flicker=.5f+.5f*std::sin((t-begin)*48.f);
                tile(0,key,edge+Vec2{(c.left?1.f:-1.f)*2.f*c.scale,0.f},
                     1.42f+.23f*flicker,c.left,.88f*power);
                const auto glow=[&](float x,float y,float rx,float ry,const Color& color) {
                    SolidBrush brush(color);
                    g.FillEllipse(&brush,x-rx*c.scale,y-ry*c.scale,2.f*rx*c.scale,2.f*ry*c.scale);
                };
                glow(edge.x,edge.y+.3f*c.scale,20.f,3.1f,Color(static_cast<BYTE>(72.f*power),255,77,21));
                glow(edge.x,edge.y+.7f*c.scale,11.f,1.7f,Color(static_cast<BYTE>(145.f*power),255,118,35));
                markRegion(RectF(edge.x-22.f*c.scale,edge.y-5.f*c.scale,44.f*c.scale,10.f*c.scale),2.f);
            }
            if (inFront && power>.009f) {
                const auto ray=[&](int a,int r,int green,int b,float thickness) {
                    Pen ink(Color(static_cast<BYTE>(a*power),r,green,b),thickness*c.scale);
                    g.DrawLine(&ink,c.mouth.x,c.mouth.y,edge.x,edge.y);
                };
                ray(45,255,74,14,9.f);
                ray(100,255,99,31,5.5f);
                ray(235,244,118,40,3.5f);
                ray(255,255,247,199,1.35f);
                // Flatten the contact into the surface instead of leaving a round bead at the beam tip.
                const float sign=c.left?-1.f:1.f;
                Pen footGlow(Color(static_cast<BYTE>(202.f*power),255,145,47),1.6f*c.scale);
                g.DrawLine(&footGlow,edge.x-11.f*c.scale,edge.y,edge.x+12.f*c.scale,edge.y);
                Pen footCore(Color(static_cast<BYTE>(245.f*power),255,239,178),1.15f*c.scale);
                g.DrawLine(&footCore,edge.x-4.f*c.scale,edge.y,edge.x+5.f*c.scale,edge.y);
                markRegion(RectF(edge.x-13.f*c.scale,edge.y-3.f*c.scale,26.f*c.scale,6.f*c.scale),2.f);
                // Stagger short low embers. Each leaves the beam's actual past point, not its current tip.
                constexpr float periods[]{.117f,.151f,.129f,.178f,.149f,.137f,.167f};
                for (int j=0;j<7;++j) {
                    const float period=periods[j];
                    const float age=std::fmod(t-begin+period*(.13f*j),period);
                    const float born=t-age;
                    if (born<begin) continue;
                    const float a=age/period;
                    const float opacity=power*ease(a/.18f)*(1.f-ease((a-.29f)/.71f));
                    if (opacity<.01f) continue;
                    const Vec2 root=c.endpoint(born);
                    const float way=(j==1 || j==5) ? sign : -sign;
                    const float slide=way*(4.f+static_cast<float>((j*7)%15))*a;
                    const float lift=(3.5f+static_cast<float>((j*5)%9)*.83f)*4.f*a*(1.f-a);
                    const Vec2 p=root+Vec2{slide,-lift}*c.scale;
                    const Vec2 streak{way*(.9f+.2f*(j%3))*c.scale,-.78f*c.scale};
                    Pen ember(Color(static_cast<BYTE>(233.f*opacity),255,155+(j%3)*32,67+(j%3)*36),
                              std::max(.9f,1.18f*c.scale));
                    g.DrawLine(&ember,p.x-streak.x,p.y-streak.y,p.x+streak.x,p.y+streak.y);
                    markRegion(RectF(p.x-3.f*c.scale,p.y-3.f*c.scale,6.f*c.scale,6.f*c.scale),2.f);
                }
                for (int j=0;j<5;++j) {
                    const float k=std::fmod(t*6.f+j*.238f,1.f);
                    const Vec2 p=c.mouth+(edge-c.mouth)*k;
                    Pen fleck(Color(static_cast<BYTE>(power*180.f),255,212,114),1.f);
                    g.DrawLine(&fleck,p.x-2.f*c.scale,p.y-1.f,p.x+2.f*c.scale,p.y);
                }
                markRegion(RectF(std::min(c.mouth.x,edge.x),c.mouth.y,
                                 std::fabs(edge.x-c.mouth.x),edge.y-c.mouth.y),7.f*c.scale);
            }
        }
        static const auto birthTimes=[] {
            std::array<float,spots.size()> time{};
            for (size_t i=0;i<time.size();++i) time[i]=heatBirth(static_cast<int>(i));
            return time;
        }();
        const auto* composed=inFront?sprites.fxTrack("ember_burst_composed"):nullptr;
        for (int i=0;i<static_cast<int>(spots.size());++i) {
            const float birth=birthTimes[i], age=t-blastTime(i);
            const Vec2 p=c.point(i);
            const float s=variation[i];
            const bool flip=(i==1 || i==3 || i==6 || i==8) != c.left;
            if (!inFront) {
                if (t>=birth && age<0.f) {
                    const int key=age<-.40f?std::min(3,static_cast<int>((t-birth)*50.f)):
                        std::min(10,static_cast<int>(unit((age+.40f)/.40f)*10.f));
                    tile(0,key,p,s,flip,unit((t-birth)/.045f));
                } else if (age>=0.f && age<.74f) {
                    tile(0,11,p,s,flip,1.f-ease((age-.14f)/.60f));
                }
                const float drift=age-(.012f*(i%4));
                if (drift>=0.f)
                    tile(4,static_cast<int>(drift*fps),p,s*(1.f+.025f*(i%3)),flip);
            } else if (age>=0.f) {
                if (age>.09f && t<finish+.32f) {
                    const float envelope=ease((age-.09f)/.14f)*(1.f-.56f*ease((age-.19f)/.58f))*
                        (1.f-ease((t-finish-.045f)/.275f));
                    tile(3,0,p,s,flip,envelope);
                }
                const int frame=static_cast<int>(age*fps);
                if (!cropped(composed,frame,p,s,flip,1.f)) {
                    tile(1,frame,p,s,flip);
                    tile(2,frame,p,s,flip);
                }
                tile(5,static_cast<int>(age*fps*(1.f-.045f*(i%3))),p,s,flip);
            }
        }
    };
    drawEmber(w.dragon());
    for (const auto& member : w.party()) drawEmber(member.actor);
    // 용광 개문은 원본 프레임의 바닥 앵커로 재생하고 클릭 영역은 만들지 않는다.
    if (!inFront) {
        const auto drawAnchor = [&](const DragonActor& caster) {
            if (!caster.alive) return;
            using namespace recallArt;
            const auto gate = [&](const Atlas& a, Vec2 pos, float local, float scale, float opacity, bool loop) {
                if (opacity <= .005f) return;
                if (!drawRecallLayer(g,sprites,a.key,frame(a,local,loop),pos,{a.pivotX,a.pivotY},scale,scale,false,opacity))
                    drawRecallGate(g,pos-Vec2{0.f,85.f*scale},170.f*scale,.86f,opacity,local*3.3f,true);
            };
            if (caster.recallFlight) {
                const auto& cast = *caster.recallFlight;
                const auto route = recallDrawRoute(cast);
                const float t = cast.elapsed;
                const float originFade = 1.f - std::clamp((t-demonRecall::flightStart)/.28f,0.f,1.f);
                gate(portal,route.origin,t,route.sy,originFade,false);
                if (cast.manual && !cast.returning) {
                    const float grow = std::clamp((t-demonRecall::flightStart-.15f)/.36f,0.f,1.f);
                    gate(mark,cast.from+Vec2{0.f,cfg::kDragonRadius},t,route.sy,grow*.82f,true);
                }
                const float age = t-demonRecall::flightStart;
                const Vec2 delta = route.landing-route.origin;
                if (age >= 0.f && age < float(wind.frames)/demonRecall::artFps && delta.length() > 1.f) {
                    const float pad = 230.f*route.sy;
                    markRegion(RectF(std::min(route.origin.x,route.landing.x)-pad,
                        std::min(route.origin.y,route.landing.y)-pad,std::fabs(delta.x)+2.f*pad,
                        std::fabs(delta.y)+2.f*pad),4.f);
                    const auto state = g.Save();
                    g.TranslateTransform(route.origin.x,route.origin.y);
                    g.RotateTransform(std::atan2(delta.y,delta.x)*57.2957795f);
                    if (delta.x < 0.f) g.ScaleTransform(1.f,-1.f);
                    drawRecallLayer(g,sprites,wind.key,frame(wind,age),{}, {wind.pivotX,wind.pivotY},
                                    delta.length()/windReferenceDistance,route.sy,false,1.f,0.f,false);
                    g.Restore(state);
                }
                if (cast.gateChecked) {
                    const float close = 1.f-std::clamp((t-demonRecall::emerge-.25f)/.24f,0.f,1.f);
                    gate(portal,route.landing,t-demonRecall::gateArrival,route.sy,close,false);
                }
            }
            if (!caster.recallAnchor || !caster.recallAnchor->manual) return;
            const auto& portal = *caster.recallAnchor;
            const float progress = std::clamp(portal.elapsed / portal.duration, 0.f, 1.f);
            const float grow = 1.f;
            const float shrink = std::clamp((portal.duration - portal.elapsed) * 3.f, 0.f, 1.f);
            if (grow <= 0.f || shrink <= 0.f) return;
            gate(mark,portal.origin+Vec2{0.f,cfg::kDragonRadius},portal.elapsed,artToWorld*portal.scale,
                 grow*shrink*(.85f-.27f*progress),true);
        };
        drawAnchor(w.dragon());
        for (const auto& member : w.party()) drawAnchor(member.actor);
    }
    const auto drawGate = [&](const DragonActor& dragon) {
        if (!dragon.alive || !dragon.furnaceGate) return;
        const auto& cast = *dragon.furnaceGate;
        const int frame = static_cast<int>(cast.elapsed * furnaceGate::fps + 1e-5f);
        std::array<const PreparedFxTrack*, furnaceGate::variants> packed{};
        for (int v = 0; v < furnaceGate::variants; ++v)
            packed[v] = sprites.fxTrack(std::string(inFront ? "steel_gate_front_" : "steel_gate_rear_") +
                                      std::to_string(v));
        bool surfaceSynced=false;
        const bool crowded=w.party().size()>=3 && raster.pixels;
        const auto drawPacked = [&](const PreparedFxTrack& track, int local, Vec2 foot) {
            if (local < 0 || static_cast<size_t>(local) >= track.size()) return;
            const auto& tile = track[local];
            if (!tile.bitmap) return;
            const auto& anchor = furnaceGate::atlases[inFront ? 3 : 1];
            const float flip = cast.facingLeft ? -1.f : 1.f;
            const float x = foot.x + (tile.x+tile.w*.5f-anchor.anchorX)*cast.scale*flip;
            const float y = foot.y + (tile.y+tile.h*.5f-anchor.anchorY)*cast.scale;
            const float w = tile.w*cast.scale, h = tile.h*cast.scale;
            const RectF bounds(x-w*.5f,y-h*.5f,w,h);
            if (!g.IsVisible(bounds)) return;
            if (crowded && redLawArt::fastDraw(g,bounds,tile,raster.pixels,raster.width,raster.height,
                                                cast.facingLeft,&surfaceSynced)) {
                markRegion(bounds,2.f);
                return;
            }
            surfaceSynced=false;
            drawFrameCached(g,{tile.bitmap.get(),0,0,tile.w,tile.h},x,y,w,h,cast.facingLeft,0.f,1.f);
        };
        const auto draw = [&](int atlasIndex, int local, Vec2 foot) {
            const auto& atlas = furnaceGate::atlases[atlasIndex];
            if (local < 0 || local >= atlas.frames) return;
            const Sheet sheet = sprites.fxSheet("steel_dragon", std::string("gate_") + atlas.key);
            const float x = (atlas.width * .5f - atlas.anchorX) * cast.scale * (cast.facingLeft ? -1.f : 1.f);
            const float y = (atlas.height * .5f - atlas.anchorY) * cast.scale;
            drawSheetFrame(g, sheet, local, foot.x + x, foot.y + y,
                           atlas.height * cast.scale, cast.facingLeft, 0.f, 1.f);
        };
        // 다음 점화가 가장 가까운 표식만 같은 위치에 한 번 그린다.
        struct Warning { Vec2 foot; int targetId, local; };
        std::vector<Warning> warnings;
        for (size_t i = 0; i < cast.pillars.size(); ++i) {
            const auto& p = cast.pillars[i];
            const int local = frame - furnaceGate::ignitionFrame(static_cast<int>(i % furnaceGate::variants));
            if (p.ignited || local < -furnaceGate::windupFrames || local >= 0) continue;
            auto existing = std::find_if(warnings.begin(), warnings.end(), [&](const Warning& a) {
                return a.foot.x == p.foot.x && a.foot.y == p.foot.y;
            });
            if (existing == warnings.end()) warnings.push_back({p.foot, p.targetId, local});
            else if (existing->local < local) *existing = {p.foot, p.targetId, local};
        }
        for (const auto& warning : warnings) {
            const auto target = std::find_if(w.enemies().begin(), w.enemies().end(), [&](const Enemy& e) {
                return e.alive && e.id == warning.targetId;
            });
            const float s = target == w.enemies().end() ? 23.f : std::clamp(target->radius * charScale, 14.f, 75.f);
            const Vec2 center{warning.foot.x, warning.foot.y - s * .86f};
            const float charge = (warning.local + furnaceGate::windupFrames + 1.f) / furnaceGate::windupFrames;
            gateOrbit(g, center, s * 1.38f, s * .53f, std::clamp(s * .43f, 7.f, 22.f),
                      cast.elapsed * furnaceGate::fps, charge, inFront);
        }
        // 같은 파동의 같은 위치에는 동일한 불기둥을 여러 번 칠하지 않는다. 피해는 각각 계산한다.
        std::array<std::vector<Vec2>, furnaceGate::variants> drawn;
        for (size_t i = 0; i < cast.pillars.size(); ++i) {
            const int variant = static_cast<int>(i % furnaceGate::variants);
            const int t = frame - furnaceGate::ignitionFrame(variant);
            const Vec2 foot = cast.pillars[i].foot;
            auto& feet = drawn[variant];
            if (std::any_of(feet.begin(), feet.end(), [&](Vec2 seen) { return seen.x == foot.x && seen.y == foot.y; }))
                continue;
            feet.push_back(foot);
            if (packed[variant]) {
                drawPacked(*packed[variant],t,foot);
            } else if (inFront) {
                draw(3 + variant * 3, t, foot);
                draw(4 + variant * 3, t, foot);
            } else {
                if (t >= 0) draw(0, t + furnaceGate::windupFrames, foot);
                draw(1, t, foot);
                draw(2 + variant * 3, t, foot);
            }
        }
    };
    drawGate(w.dragon());
    for (const auto& member : w.party()) drawGate(member.actor);
    if(!inFront && !w.soulShackles().empty()) {
        const auto veil=sprites.fxSheet("revenant","shackles_veil");
        for(const auto& s:w.soulShackles()) {
            if(!veil.bmp || s.opening<SoulShackle::windup || s.opening>=.88f) continue;
            const float age=s.opening-SoulShackle::windup;
            const float q=std::clamp(age/SoulShackle::reveal,0.f,1.f);
            const float tail=std::clamp((.76f-age)/.32f,0.f,1.f);
            for(int pass=0;pass<2;++pass) {
                const float p=std::clamp((age-pass*.07f)/SoulShackle::reveal,0.f,1.f);
                if(p<=0.f) continue;
                const float half=s.range*p*(pass==0?1.f:.87f);
                const float height=(15.f+78.f*q)*(pass==0?1.f:.65f);
                const RectF dst(s.origin.x-half,s.origin.y+10.f-height,half*2,height);
                if(!g.IsVisible(dst)) continue;
                const float a=(pass==0?.56f:.30f)*tail*std::min(1.f,p*7.f);
                ImageAttributes fade;
                ColorMatrix cm={{{1,0,0,0,0},{0,1,0,0,0},{0,0,1,0,0},{0,0,0,a,0},{0,0,0,0,1}}};
                fade.SetColorMatrix(&cm);
                g.DrawImage(veil.bmp,dst,0.f,0.f,static_cast<float>(veil.frameW),
                            static_cast<float>(veil.frameH),UnitPixel,&fade);
            }
        }
    }
    if (inFront && !w.soulShackles().empty()) {
        const auto chain=sprites.fxSheet("revenant","shackles_chain");
        const auto pulse=sprites.fxSheet("revenant","shackles_pulse");
        const auto stamp=[&](const Sheet& sheet,Vec2 p,Vec2 u,float length,float height,float opacity) {
            if(!sheet.bmp || length<.5f || opacity<=.008f) return;
            const Vec2 n={-u.y*height*.5f,u.x*height*.5f};
            const Vec2 q=p+u*length;
            const PointF out[]{{p.x-n.x,p.y-n.y},{q.x-n.x,q.y-n.y},{p.x+n.x,p.y+n.y}};
            const float x=std::min(p.x,q.x)-height,y=std::min(p.y,q.y)-height;
            const RectF visible(x,y,std::fabs(p.x-q.x)+height*2,std::fabs(p.y-q.y)+height*2);
            if(!g.IsVisible(visible)) return;
            ImageAttributes attr;
            ColorMatrix cm={{{1,0,0,0,0},{0,1,0,0,0},{0,0,1,0,0},
                             {0,0,0,std::clamp(opacity,0.f,1.f),0},{0,0,0,0,1}}};
            attr.SetColorMatrix(&cm);
            g.DrawImage(sheet.bmp,out,3,0.f,0.f,static_cast<float>(sheet.frameW),
                       static_cast<float>(sheet.frameH),UnitPixel,&attr);
        };
        for(const auto& s:w.soulShackles()) {
            const float fade=s.fired?std::clamp((s.finish()-s.age)/.20f,0.f,1.f):
                std::min(std::clamp((s.opening-SoulShackle::windup)/.16f,0.f,1.f),std::clamp((s.duration-s.age)/.38f,0.f,1.f));
            const float sc=std::clamp(charScale,.66f,2.f);
            const SoulShackleNode* previous=nullptr;
            for(size_t k=0;k<s.nodes.size();++k) {
                const auto& n=s.nodes[k];
                if (!s.fired && (!n.live || (s.opening<SoulShackle::windup+SoulShackle::reveal &&
                    distance(n.anchor,s.origin)>s.reach()))) continue;
                if (!previous) {previous=&n;continue;}
                const Vec2 a=previous->anchor,b=n.anchor;
                previous=&n;
                const Vec2 d=b-a;
                const float len=d.length();
                if(len<2.f) continue;
                const Vec2 u=d*(1.f/len);
                const int pieces=std::clamp(static_cast<int>(std::ceil(len/(98.f*sc))),1,12);
                const float step=len/pieces;
                for(int i=0;i<pieces;++i)
                    stamp(chain,a+u*(step*i),u,step+1.f,8.5f*sc,fade*(s.fired?.83f:.60f));
                if(s.fired) {
                    const float phase=(s.age-static_cast<float>(k-1)*s.step)/s.step;
                    if(phase>=0.f && phase<1.f) {
                        const float plen=std::min(51.f*sc,len);
                        const float head=std::max(plen,len*phase);
                        stamp(pulse,a+u*(head-plen),u,plen,16.f*sc,.97f);
                    }
                }
            }
        }
    }
    if (!inFront) {
        for (int layer = carpet::smoke; layer <= carpet::explosion; ++layer) {
            for (const Fx& f : w.fx()) {
                if (f.key == carpet::atlases[layer].key)
                    drawCarpetSprite(g, sprites, layer, f.a, f.t, f.radius);
            }
        }
    }
    if (inFront) {
        const auto drawCharge = [&](const DragonActor& caster) {
            if (!caster.alive || !caster.skillCast || !caster.skillCast->riftbolt ||
                caster.skillCast->riftbolt->stopped || caster.skillCast->hitDone) return;
            const auto& cast = *caster.skillCast;
            const auto& origin = cast.riftbolt->from;
            const float scale = std::max(.1f, charScale);
            const float q = std::clamp(cast.elapsed / demonRiftbolt::release, 0.f, 1.f);
            const float r = (20.f - 8.f * q) * scale;
            const auto a = static_cast<BYTE>(std::clamp(25.f + q * 190.f, 0.f, 255.f));
            Pen line(Color(a, 224, 39, 28), 1.8f * scale);
            for (int i = 0; i < 3; ++i) {
                const float start = 100.f * i - 130.f * q;
                g.DrawArc(&line, origin.x - r, origin.y - r, 2.f * r, 2.f * r, start, 22.f + 50.f * q);
            }
            fillCircle(g, origin.x, origin.y, (2.f + q * 4.f) * scale, Color(a, 147, 23, 18));
        };
        drawCharge(w.dragon());
        for (const auto& member : w.party()) drawCharge(member.actor);
    }
    for (const Fx& f : w.fx()) {
        if (f.key == "shadow_echo_tactical" || f.key.rfind("carpet_", 0) == 0) continue;
        if (f.t < 0.f || f.type == FxType::CleaveImpact) continue;
        if(f.type==FxType::SoulTear) {
            if(!inFront || !f.soulTear) continue;
            const auto& pose=*f.soulTear;
            const auto& def=enemyDef(pose.kind);
            const std::string key="enemy:"+def.key;
            auto sh=sprites.sheet(key,AnimState::Hit);
            if(!sh.bmp) sh=sprites.sheet(key,AnimState::Idle);
            if(!sh.bmp || sh.frameH<=0 || sh.frameW<=0) continue;
            const float ht=f.radius*2.6f*charScale;
            const float w=ht*sh.frameW/sh.frameH;
            if(w<2.f || ht<2.f) continue;
            const bool flip=def.artFacesRight ? pose.facing<0.f : pose.facing>0.f;
            const float x=f.a.x,y=f.a.y+f.radius-(240.f/256.f-.5f)*ht;
            if(!g.IsVisible(RectF(x-w,y-ht,w*2,ht*2))) continue;
            const float u=std::clamp((f.t-.045f)/(f.duration-.045f),0.f,1.f);
            const float alpha=std::min(1.f,f.t/.035f)*std::pow(1.f-u,1.25f)*(pose.primary?.93f:.79f);
            const float spread=std::pow(u,.65f)*ht*.41f;
            // Jagged clip wedges move outward, but only draw actual opaque monster pixels.
            const PointF rim[]{{-.62f,-.65f},{.03f,-.65f},{.66f,-.60f},{.67f,.03f},
                {.66f,.65f},{-.08f,.66f},{-.65f,.64f},{-.66f,-.08f}};
            const auto piece=[&](int k) {
                const float dx=k<0?0.f:(rim[k].X+rim[(k+1)%8].X)*spread*(.62f+.08f*(k%3));
                const float dy=k<0?0.f:(rim[k].Y+rim[(k+1)%8].Y)*spread*(.52f+.11f*(k%4));
                const auto state=g.Save();
                if(k>=0) {
                    const auto a=rim[k],b=rim[(k+1)%8];
                    const PointF tear[]{{x+dx,y+dy},{x+dx+w*a.X*.40f+w*b.X*.09f,y+dy+ht*a.Y*.47f},
                        {x+dx+w*a.X,y+dy+ht*a.Y},{x+dx+w*b.X,y+dy+ht*b.Y},
                        {x+dx+w*b.X*.40f+w*a.X*.09f,y+dy+ht*b.Y*.47f}};
                    GraphicsPath clip;clip.AddPolygon(tear,5);g.SetClip(&clip,CombineModeIntersect);
                }
                const float a=alpha*(k<0?1.f:1.f-.07f*(k%3));
                ColorMatrix color={{{.08f,.10f,.10f,0,0},{.03f,.25f,.21f,0,0},{.02f,.18f,.16f,0,0},
                                    {0,0,0,a,0},{.09f,.55f,.50f,0,1}}};
                ImageAttributes tint;tint.SetColorMatrix(&color);
                const float l=x+dx-w*.5f,r=l+w,t=y+dy-ht*.5f,b=t+ht;
                const PointF out[]{{flip?r:l,t},{flip?l:r,t},{flip?r:l,b}};
                g.DrawImage(sh.bmp,out,3,0.f,0.f,static_cast<float>(sh.frameW),static_cast<float>(sh.frameH),UnitPixel,&tint);
                g.Restore(state);
            };
            if(f.t<.045f) piece(-1);
            else for(int k=0;k<8;++k) piece(k);
            continue;
        }
        if (f.inFront != inFront) continue;  // 이 층이 아니다
        if (f.key == "molten_tick") {
            const float q = std::clamp(f.t / f.duration, 0.f, 1.f);
            for (int i = 0; i < 3; ++i) {
                const float x = f.a.x + (i - 1.f) * (3.f + q * f.radius * .44f);
                const float y = f.a.y - 4.f - std::sin(q * 3.14159f) * (8.f + 4.f * i);
                fillCircle(g, x, y, 2.6f - 1.4f * q, Color(static_cast<BYTE>(225.f * (1.f - q)), 255, 166, 69));
            }
            continue;
        }
        if (f.key == furnaceGate::hitFxKey) {
            gateSilhouette(g, sprites, frameCache_, f, charScale);
            const float pad = 4.f * std::clamp(f.radius,13.f,48.f) * charScale;
            if (g.IsVisible(RectF(f.a.x-pad,f.a.y-pad,2.f*pad,2.f*pad))) gateImpact(g, f, charScale);
            continue;
        }
        if (f.key.rfind("heat_blade_", 0) == 0) {
            const int index = f.key == "heat_blade_launch" ? heatBlade::launch :
                f.key == "heat_blade_contact" ? heatBlade::contact : heatBlade::disappear;
            const auto& atlas = heatBlade::atlases[index];
            const Sheet sheet = sprites.fxSheet("steel_dragon", atlas.path);
            drawSheetFrame(g, sheet, animFrame(f.t, static_cast<float>(atlas.fps), atlas.frames, false),
                           f.a.x, f.a.y, f.radius, false, 0.f, 1.f);
            continue;
        }
        const auto& fxSpecies=f.casterSpecies?speciesDef(*f.casterSpecies):sp;
        if(f.casterSpecies && fxSpecies.key=="shadow") {drawShadowSprite(g,f,sprites,charScale);continue;}
        if (f.type == FxType::Hit && f.key == "basic_hit") {
            const Sheet sheet = sprites.fxSheet(fxSpecies.key, f.key);
            if (sheet.frames == 8) {
                drawSheetFrame(g, sheet, animFrame(f.t, kSteelBasicFps, sheet.frames, false),
                               f.a.x, f.a.y, f.radius, f.b.x < f.a.x, 0.f, 1.f);
                continue;
            }
        }
        // v1.6: 시트가 있으면 스프라이트로 그리고, 없으면 아래 도형 분기로 내려간다.
        if (!f.key.empty() && drawFxSheet(g, f, sprites, fxSpecies, charScale)) continue;
        float p = std::clamp(f.t / std::max(0.01f, f.duration), 0.f, 1.f);
        float fade = 1.f - p;
        switch (f.type) {
            case FxType::Ring: {
                float r = f.radius * (0.6f + 0.4f * p);
                fillCircle(g, f.a.x, f.a.y, r, col(f.color, 0.25f * fade));
                strokeCircle(g, f.a.x, f.a.y, r, col(f.color, fade), 4.f * fade + 1.f);
                break;
            }
            case FxType::RecallTransit:
                drawRecallTransit(g, f);
                break;
            case FxType::RiftboltLink:
                drawRiftboltLink(g, f);
                break;
            case FxType::LineBlast: {
                Pen pen(col(f.color, 0.7f * fade), f.radius * 2.f * (0.7f + 0.3f * fade));
                pen.SetStartCap(LineCapRound);
                pen.SetEndCap(LineCapRound);
                g.DrawLine(&pen, f.a.x, f.a.y, f.b.x, f.b.y);
                Pen core(Color(static_cast<BYTE>(200 * fade), 255, 255, 255), f.radius * 0.5f);
                g.DrawLine(&core, f.a.x, f.a.y, f.b.x, f.b.y);
                break;
            }
            case FxType::Dash: {
                Pen pen(col(f.color, 0.5f * fade), f.radius * 1.2f * fade + 2.f);
                pen.SetStartCap(LineCapRound);
                pen.SetEndCap(LineCapRound);
                g.DrawLine(&pen, f.a.x, f.a.y, f.b.x, f.b.y);
                break;
            }
            case FxType::Heal: {
                for (int i = 0; i < 4; ++i) {
                    float ox = std::cos(i * 1.57f + 0.4f) * f.radius * 0.6f;
                    float oy = -p * 50.f - i * 6.f;
                    SolidBrush b(col(f.color, fade));
                    g.FillRectangle(&b, f.a.x + ox - 2.f, f.a.y + oy - 8.f, 4.f, 16.f);
                    g.FillRectangle(&b, f.a.x + ox - 8.f, f.a.y + oy - 2.f, 16.f, 4.f);
                }
                strokeCircle(g, f.a.x, f.a.y, f.radius * (0.7f + 0.3f * p), col(f.color, 0.6f * fade), 3.f);
                break;
            }
            case FxType::Dodge: {
                Pen pen(col(f.color, fade), 3.f);
                float r = f.radius * (0.8f + 0.5f * p);
                g.DrawArc(&pen, f.a.x - r, f.a.y - r, r * 2.f, r * 2.f, 200.f, 140.f);
                g.DrawArc(&pen, f.a.x - r * 0.8f, f.a.y - r * 0.8f, r * 1.6f, r * 1.6f, 20.f, 140.f);
                break;
            }
            case FxType::Hit: {
                Pen pen(col(f.color, fade), 3.f);
                for (int i = 0; i < 6; ++i) {
                    float a = i * 1.047f + 0.3f;
                    float r1 = f.radius * 0.3f + f.radius * 0.4f * p;
                    float r2 = r1 + f.radius * 0.35f;
                    g.DrawLine(&pen, f.a.x + std::cos(a) * r1, f.a.y + std::sin(a) * r1, f.a.x + std::cos(a) * r2,
                               f.a.y + std::sin(a) * r2);
                }
                break;
            }
            case FxType::Poof: {
                fillCircle(g, f.a.x, f.a.y, f.radius * (0.5f + 0.6f * p), col(f.color, 0.35f * fade));
                break;
            }
            case FxType::Death: {
                fillCircle(g, f.a.x, f.a.y, f.radius * (0.4f + 0.8f * p), col(f.color, 0.4f * fade));
                strokeCircle(g, f.a.x, f.a.y, f.radius * (0.4f + 0.8f * p), col(0xFFFFFFFF, fade), 2.f);
                break;
            }
            case FxType::LevelUp: {
                for (int i = 0; i < 3; ++i) {
                    float q = std::clamp(p * 1.3f - i * 0.15f, 0.f, 1.f);
                    strokeCircle(g, f.a.x, f.a.y, f.radius * (0.3f + q), col(f.color, (1.f - q)), 3.f);
                }
                break;
            }
            case FxType::Shield: {
                strokeCircle(g, f.a.x, f.a.y, f.radius * (1.4f - 0.4f * p), col(f.color, fade), 4.f);
                break;
            }
        }
    }
}

// ---------------------------------------------------------------------------
// HUD
// ---------------------------------------------------------------------------

void Renderer::toggle(Graphics& g, std::vector<UiButton>& out, const RenderContext& ctx, const RectF& r,
                      const std::string& label, bool on, UiAction action, int arg, bool enabled) {
    bool hover = enabled && r.Contains(PointF(ctx.mouseX, ctx.mouseY));
    // 글자 + 스위치. 스위치는 오른쪽 끝에 둔다.
    float sw = 42.f, sh = 22.f;
    RectF knobArea(r.GetRight() - sw, r.Y + (r.Height - sh) * 0.5f, sw, sh);
    // 그림이 있으면 켜짐/꺼짐 그림을 통째로 쓴다(손잡이까지 그려져 있다).
    const char* art = !enabled ? "toggle_disabled" : on ? "toggle_on" : "toggle_off";
    if (!piece(g, art, knobArea, hover ? 1.f : 0.92f)) {
        Color track = !enabled ? Color(200, 48, 50, 60)
                               : on ? Color(255, 70, 190, 120) : Color(235, 60, 64, 80);
        auto lift = [](BYTE v) { return static_cast<BYTE>(v > 230 ? 255 : v + 25); };
        if (hover) track = Color(255, lift(track.GetR()), lift(track.GetG()), lift(track.GetB()));
        fillRound(g, knobArea, sh * 0.5f, track);
        strokeRound(g, knobArea, sh * 0.5f, Color(255, 20, 22, 30), 1.f);
        float kr = sh * 0.5f - 3.f;
        float kx = on ? knobArea.GetRight() - kr - 3.f : knobArea.X + kr + 3.f;
        fillCircle(g, kx, knobArea.Y + sh * 0.5f, kr, Color(255, 245, 248, 255));
    }
    text(g, label, r.X, r.Y + (r.Height - 16.f) * 0.5f, 14.f, enabled ? kText : 0xFF7C8090, 0, true);
    text(g, on ? "ON" : "OFF", knobArea.X - 8.f, r.Y + (r.Height - 14.f) * 0.5f + 1.f, 12.f,
         on ? 0xFF8CFFA0 : 0xFF9AA2B4, 2);
    if (enabled) out.push_back({r, action, arg, true});
    markRegion(r);
}

// 스킬 한 칸. 상태창(장착 4칸)과 스킬 관리창(목록)이 함께 쓴다.
// skillIndex < 0 이면 빈 칸, 해제 전이면 필요한 레벨을 보여 준다.
void Renderer::drawSkillBox(Graphics& g, const Sprites& sprites, const SpeciesDef& sp,
                            const DragonActor& d, int skillIndex,
                            const RectF& b, int level, const std::string& cornerLabel) {
    const bool empty = skillIndex < 0 || skillIndex >= static_cast<int>(sp.skills.size());
    if (empty) {
        fillRound(g, b, 6.f, Color(150, 30, 32, 40));
        strokeRound(g, b, 6.f, Color(120, 90, 96, 120), 1.f);
        // 폰트에 없는 글자를 쓰면 깨져 보인다(v1.4에서 겪음). 평범한 더하기 기호를 쓴다.
        text(g, "+", b.X + b.Width * 0.5f, b.Y + b.Height * 0.5f - 11.f, 17.f, 0xFF6E7380, 1, true);
        if (!cornerLabel.empty())
            text(g, cornerLabel, b.X + 3.f, b.Y + b.Height - 15.f, 11.f, 0xFF8A8FA0, 0, true, true);
        return;
    }
    const SkillDef& s = sp.skills[static_cast<size_t>(skillIndex)];
    const bool unlocked = level >= s.unlockLevel;
    const bool passive = skillIsPassive(s.kind);
    fillRound(g, b, 6.f, unlocked ? col(darken(sp.color, passive ? 0.60f : 0.45f)) : Color(255, 40, 42, 52));
    if (unlocked) {
        // v1.5: 종 폴더의 icon_<번호>.png 가 있으면 그림으로, 없으면 이름 첫 글자로 그린다.
        Bitmap* icon = sprites.get("skillicon_" + sp.key + "_" + std::to_string(skillIndex + 1));
        if (icon) {
            // 비율을 지켜 칸 안에 넣는다(아이콘은 정사각이지만 늘리지 않는다).
            // 대기시간·테두리·번호는 아래에서 이 위에 덧그려진다.
            const float iw = static_cast<float>(icon->GetWidth());
            const float ih = static_cast<float>(icon->GetHeight());
            const float fit = std::min((b.Width - 4.f) / iw, (b.Height - 4.f) / ih);
            const float w = iw * fit, h = ih * fit;
            g.DrawImage(icon, RectF(b.X + (b.Width - w) * 0.5f, b.Y + (b.Height - h) * 0.5f, w, h));
        } else {
            std::string first = s.name;
            size_t len = 1;
            if (!first.empty()) {
                unsigned char c0 = static_cast<unsigned char>(first[0]);
                if (c0 >= 0xF0) len = 4; else if (c0 >= 0xE0) len = 3; else if (c0 >= 0xC0) len = 2;
            }
            text(g, first.substr(0, len), b.X + b.Width * 0.5f, b.Y + b.Height * 0.5f - 12.f, 17.f, kText, 1, true);
        }
    } else {
        text(g, "Lv." + std::to_string(s.unlockLevel), b.X + b.Width * 0.5f, b.Y + b.Height * 0.5f - 8.f, 12.f,
             0xFF8A8FA0, 1, true);
    }
    // 패시브는 대기시간이 없다. 액티브만 남은 시간을 덮어 그린다.
    const bool canRecall = d.recallAnchor && d.recallAnchor->skill == skillIndex && d.recallAnchor->manual &&
                           d.recallAnchor->elapsed >= demonRecall::armTime;
    if (canRecall) {
        const float remain = (d.recallAnchor->duration - d.recallAnchor->elapsed) / d.recallAnchor->duration;
        fillRound(g, RectF(b.X + 3.f, b.Y + b.Height - 5.f, (b.Width - 6.f) * remain, 3.f),
                  1.f, Color(255, 235, 49, 28));
        text(g, "귀환", b.X + b.Width * .5f, b.Y + 1.f, 10.f, 0xFFFF7C62, 1, true, true);
    }
    if (!canRecall && unlocked && !passive && skillIndex < static_cast<int>(d.skillCd.size())) {
        float cd = d.skillCd[static_cast<size_t>(skillIndex)];
        if (cd > 0.f && s.cooldown > 0.f) {
            float ratio = std::min(1.f, cd / s.cooldown);
            fillRound(g, RectF(b.X, b.Y + b.Height * (1.f - ratio), b.Width, b.Height * ratio), 6.f,
                      Color(170, 0, 0, 0));
            text(g, fmtInt(cd), b.X + b.Width * 0.5f, b.Y + b.Height * 0.5f - 9.f, 14.f, kText, 1, true, true);
        }
    }
    strokeRound(g, b, 6.f, Color(200, 120, 130, 170), 1.f);
    if (passive) text(g, "P", b.GetRight() - 11.f, b.Y + 2.f, 11.f, 0xFF9CE8C0, 0, true, true);
    if (!cornerLabel.empty())
        text(g, cornerLabel, b.X + 3.f, b.Y + b.Height - 15.f, 11.f, 0xFFFFE9A8, 0, true, true);
}

void Renderer::drawSkillTooltip(Graphics& g, const SpeciesDef& species, const DragonActor& actor,
                                int skillIndex, int level, const RectF& icon) {
    if (skillIndex < 0 || skillIndex >= static_cast<int>(species.skills.size())) return;
    const auto& skill = species.skills[static_cast<size_t>(skillIndex)];
    const bool locked = level < skill.unlockLevel;
    const bool passive = skillIsPassive(skill.kind);
    constexpr float margin = 8.f, inset = 12.f, gap = 8.f;
    const float width = std::min(352.f, width_ - margin * 2.f);
    if (width < 120.f || height_ < 76.f) return;
    const float contentW = width - 2.f * inset;

    const auto seconds = [](float value) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.1f", std::max(0.f, value));
        std::string result(buf);
        if (result.size() >= 2 && result.compare(result.size()-2, 2, ".0") == 0)
            result.resize(result.size()-2);
        return result + "초";
    };
    std::string detail = passive ? "패시브" : skill.ultimate ? "궁극기" : "액티브";
    if (locked) detail += "  ·  Lv." + std::to_string(skill.unlockLevel) + "에 해금";
    else if (passive) detail += "  ·  항상 적용";
    if (!passive && skill.cooldown > 0.f) {
        detail += "  ·  재사용 " + seconds(skill.cooldown);
        const float remaining = skillIndex < static_cast<int>(actor.skillCd.size())
            ? actor.skillCd[static_cast<size_t>(skillIndex)] : 0.f;
        if (!locked && remaining > 0.f) detail += "\n남은 재사용 시간 " + seconds(remaining);
    }
    if (!locked && skill.ultimateUsesSouls)
        detail += "\n영혼 " + std::to_string(kUltimateSoulCost) + "개 필요";
    if (!locked && skill.demonRedLaw)
        detail += "\n심연각인 " + std::to_string(abyss::cap) + "개 필요";
    if (!locked && skill.ancestralManifestation) {
        const auto& known=speciesDef(actor.species).skills;
        const int recorded=actor.lastManifestationSkill;
        detail += recorded>=0 && recorded<static_cast<int>(known.size())
            ? "\n복제 예정: " + known[static_cast<size_t>(recorded)].name : "\n복제 기록 없음";
    }
    std::string desc = skill.desc.empty() ? "등록된 효과 설명이 없어." : skill.desc;
    if (passive && skill.kind == SkillKind::PassiveStat && !skill.demonAbyssLedger) {
        const bool additive = skill.stat == StatKind::Dodge || skill.stat == StatKind::Regen;
        const std::string amount = !additive ? fmtPct(skill.power) :
            skill.stat == StatKind::Dodge ? fmtPct(skill.power) + "p" : fmtInt(skill.power);
        desc += "\n" + std::string(statKindLabel(skill.stat)) + " +" + amount;
    }
    const auto measure = [&](const std::string& line, float size, bool bold) {
        const auto w = widen(line);
        RectF measured;
        StringFormat format;
        g.MeasureString(w.c_str(), static_cast<INT>(w.size()), font(size, bold),
                        RectF(0.f, 0.f, contentW, 1000.f), &format, &measured);
        return std::max(size + 4.f, std::ceil(measured.Height) + 3.f);
    };
    const float nameH = measure(skill.name, 16.f, true);
    const float detailH = measure(detail, 12.f, false);
    const float descH = measure(desc, 13.f, false);
    const float height = std::min(height_ - 2.f * margin, 2.f * inset + nameH + detailH + descH + 10.f);
    const float iconCenter = icon.X + icon.Width * .5f;
    const float x = std::clamp(iconCenter - width * .5f, margin, width_ - margin - width);
    const bool above = icon.GetBottom() + gap + height > height_ - margin;
    const float y = std::clamp(above ? icon.Y - gap - height : icon.GetBottom() + gap,
                               margin, height_ - margin - height);
    const RectF card(x, y, width, height);
    const Color ink(250, 23, 26, 40);
    const Color edge(255, 131, 145, 183);
    const float arrowX = std::clamp(iconCenter, x + 14.f, card.GetRight() - 14.f);
    const float seam = above ? card.GetBottom() : card.Y;
    const float tip = above ? icon.Y - 1.f : icon.GetBottom() + 1.f;
    if ((above && tip > seam) || (!above && tip < seam)) {
        PointF tail[]{{arrowX - 7.f, seam}, {arrowX, tip}, {arrowX + 7.f, seam}};
        SolidBrush triangle(ink);
        Pen rail(edge, 1.f);
        g.FillPolygon(&triangle, tail, 3);
        g.DrawLines(&rail, tail, 3);
    }
    fillRound(g, card, 9.f, ink);
    strokeRound(g, card, 9.f, edge, 1.f);
    strokeRound(g, icon, 6.f, Color(245, 227, 212, 167), 1.7f);
    const float tx = x + inset;
    const float ty = y + inset - 3.f;
    paragraph(g, skill.name, RectF(tx, ty, contentW, nameH), 16.f, kText, 0, true);
    paragraph(g, detail, RectF(tx, ty + nameH + 2.f, contentW, detailH),
              12.f, locked ? kWarnC : passive ? 0xFF9CE8C0 : 0xFFFFD998);
    const float descY = ty + nameH + detailH + 10.f;
    if (const float room = card.GetBottom() - inset + 3.f - descY; room > 12.f) {
        Pen divider(Color(110, 127, 139, 173), 1.f);
        g.DrawLine(&divider, tx, descY - 3.f, card.GetRight() - inset, descY - 3.f);
        paragraph(g, desc, RectF(tx, descY, contentW, room), 13.f, 0xFFE1E5F1);
    }
    // Visual-only: the bubble does not participate in click hit-testing.
}

void Renderer::drawStatusCard(Graphics& g, const Game& game, const Sprites& sprites, const RenderContext& ctx,
                              std::vector<UiButton>& out) {
    const DragonRecord& rec = game.dragonRecord();
    const DragonActor& d = game.world().dragon();
    const SpeciesDef& sp = speciesDef(rec.species);
    const float cardW = 270.f;
    // 2026-11-20: 궁극기 줄. 궁극기가 있거나 영혼을 모으는 종이면 보인다. 영혼을 쓰는 궁극기는 영혼 게이지,
    // 자원이 없는 궁극기는 재사용 대기 게이지를 보여 주고, 오른쪽에 궁극기 아이콘(클릭·키 5)을 둔다.
    const World& world = game.world();
    const int ultimateIndex = world.ultimateSkill();
    const SkillDef* ultimate = ultimateIndex >= 0 ? &sp.skills[static_cast<size_t>(ultimateIndex)] : nullptr;
    const bool soulSpecies = std::any_of(sp.skills.begin(), sp.skills.end(),
                                         [](const SkillDef& skill) { return skill.grantsSoul; });
    const bool showSouls = soulSpecies || (ultimate && ultimate->ultimateUsesSouls);
    const bool showMarks = std::any_of(sp.skills.begin(), sp.skills.end(),
        [](const SkillDef& skill) { return skill.demonAbyssLedger; });
    const bool showUltimateRow = showSouls || showMarks || ultimate != nullptr;
    // 탑 도전 버튼은 스킬 칸 아래 줄이다(접으면 숨긴다).
    const float expandedHeight = 292.f + (showUltimateRow ? 48.f : 0.f) + 30.f;
    const float cardH = game.panelCollapsed() ? 44.f : expandedHeight;
    Vec2 saved = game.panelPos();
    float rx = saved.x >= 0.f ? saved.x : width_ - 96.f - cardW;
    float ry = saved.y >= 0.f ? saved.y : height_ - 16.f - expandedHeight;
    // 화면 밖으로 나가지 않게 맞춘다(해상도가 바뀌어도 사라지지 않게)
    rx = std::clamp(rx, 0.f, std::max(0.f, width_ - cardW));
    ry = std::clamp(ry, 0.f, std::max(0.f, height_ - cardH));
    RectF r(rx, ry, cardW, cardH);
    lastCardRect_ = r;  // v1.9: App 이 끌기 범위를 자를 때 쓴다
    panel(g, r, 224);

    // 제목 줄은 끌기 손잡이다. 2026-11-20: 접기 버튼을 맨 왼쪽으로 옮겼다(사용자 요청). 그 옆이 손잡이 줄무늬다.
    // 탑 도전 버튼은 제목 줄에서 빼서 스킬 칸 아래로 옮겼다.
    // v1.4: 전에는 ▦·≡ 같은 글자를 썼는데 폰트에 없어 깨져 보였다. 한글로 적는다.
    button(g, out, ctx, RectF(r.X + 4.f, r.Y + 4.f, 26.f, 22.f), game.panelCollapsed() ? "▴" : "▾",
           UiAction::TogglePanel);
    RectF handle(r.X + 32.f, r.Y, r.Width - 32.f - 124.f, 30.f);
    out.push_back({handle, UiAction::DragPanel, 0, true});
    markRegion(handle);
    button(g, out, ctx, RectF(r.GetRight() - 120.f, r.Y + 4.f, 56.f, 22.f), "관리", UiAction::OpenStable);
    button(g, out, ctx, RectF(r.GetRight() - 60.f, r.Y + 4.f, 56.f, 22.f), "메뉴", UiAction::ToggleMenu, 0, true,
           game.menuOpen());
    {
        bool hov = handle.Contains(PointF(ctx.mouseX, ctx.mouseY));
        for (int i = 0; i < 3; ++i)
            fillRound(g, RectF(r.X + 36.f, r.Y + 9.f + i * 4.f, 14.f, 2.f), 1.f,
                      Color(hov ? 220 : 120, 180, 190, 220));
    }
    if (game.panelCollapsed()) {
        const auto clip = g.Save();
        g.SetClip(RectF(r.X + 54.f, r.Y + 5.f, handle.GetRight() - r.X - 56.f, 24.f), CombineModeIntersect);
        text(g, dragonName(rec) + "  Lv." + std::to_string(rec.level), r.X + 56.f, r.Y + 8.f, 11.f, kText, 0,
             true);
        g.Restore(clip);
        const float soulWidth = showUltimateRow ? 75.f : 0.f;
        bar(g, RectF(r.X + 14.f, r.Y + 32.f, r.Width - 28.f - soulWidth, 8.f),
            d.hp / std::max(1.f, d.stats.maxHp), kHpC);
        const float right = r.GetRight() - 14.f;
        if (showMarks) {
            const bool full = d.abyssLedger.full();
            text(g, "각인 " + std::to_string(d.abyssLedger.marks) + "/6", right, r.Y + 28.f,
                 11.f, full ? 0xFFFF7760 : 0xFFE66054, 2, full);
        } else if (showSouls) {
            const UltimateCharge charge = world.ultimateCharge();
            if (charge.full())
                fillRound(g, RectF(right - 64.f, r.Y + 28.f, 67.f, 14.f), 4.f, Color(65, 75, 255, 222));
            text(g, "영혼 " + std::to_string(charge.souls) + "/" + std::to_string(kUltimateSoulCost),
                 right, r.Y + 28.f, 11.f, charge.full() ? 0xFFA6FFF0 : 0xFF72D8CD, 2, charge.full());
        } else if (ultimate) {
            const float cd = ultimateIndex < static_cast<int>(d.skillCd.size())
                                 ? d.skillCd[static_cast<size_t>(ultimateIndex)] : 0.f;
            const bool ready = rec.level >= ultimate->unlockLevel && cd <= 0.f;
            text(g, ready ? "궁극 준비" : (rec.level < ultimate->unlockLevel ? "궁극 Lv." +
                     std::to_string(ultimate->unlockLevel) : "궁극 " + fmtInt(cd) + "초"),
                 right, r.Y + 28.f, 11.f, ready ? 0xFFA6FFF0 : 0xFF72D8CD, 2, ready);
        }
        return;
    }
    float x = r.X + 14.f;
    float y = r.Y + 32.f;  // 제목 줄(끌기 손잡이) 아래부터
    float w = r.Width - 28.f;

    fillCircle(g, x + 6.f, y + 10.f, 6.f, col(sp.color));
    text(g, dragonName(rec), x + 18.f, y, 15.f, kText, 0, true);
    text(g, "Lv." + std::to_string(rec.level), r.GetRight() - 14.f, y, 15.f, 0xFFFFE9A8, 2, true);
    y += 26.f;
    bar(g, RectF(x, y, w, 14.f), d.hp / std::max(1.f, d.stats.maxHp), kHpC,
        "체력 " + fmtInt(d.hp) + " / " + fmtInt(d.stats.maxHp));
    y += 19.f;
    if (rec.level >= cfg::kMaxLevel) {
        bar(g, RectF(x, y, w, 12.f), 1.f, kExpC, "최고 레벨");
    } else {
        bar(g, RectF(x, y, w, 12.f), rec.exp / static_cast<float>(expToNext(rec.level)), kExpC,
            "EXP " + std::to_string(rec.exp) + " / " + std::to_string(expToNext(rec.level)));
    }
    y += 17.f;
    if (cfg::kAutoExpCapEnabled) {
        int cap = autoExpCap();
        bar(g, RectF(x, y, w, 12.f), rec.autoExp / static_cast<float>(cap), kAutoC,
            rec.autoExp >= cap ? "자동 경험치 상한 도달" : "자동 경험치 " + std::to_string(rec.autoExp) + " / " + std::to_string(cap));
        y += 20.f;
    } else {
        y += 3.f;
    }

    int hoveredSkill = -1;
    RectF hoveredIcon{};
    const bool hoverVisible = !game.motionMenuOpen() &&
        (game.screen() == Screen::Tower || (game.screen() == Screen::Desktop && !game.menuOpen()));
    const auto offerTooltip = [&](int index, const RectF& icon) {
        if (hoverVisible && index >= 0 && icon.Contains(PointF(ctx.mouseX, ctx.mouseY))) {
            hoveredSkill = index;
            hoveredIcon = icon;
        }
    };
    if (showUltimateRow) {
        const bool inTower = game.screen() == Screen::Tower;
        const bool inCombat = inTower || (game.screen() == Screen::Desktop && game.hunting() &&
                                          game.waveActive() && !game.combatPaused());
        // 오른쪽 아이콘 칸(40px)만큼 게이지를 줄인다.
        const float icon = 40.f;
        const float gw = ultimate ? w - icon - 8.f : w;
        const char* status = ultimate ? world.ultimateBlockedReason(inCombat) : nullptr;
        bool ready = false;
        if (showMarks) {
            const auto& ledger = d.abyssLedger;
            const bool full = ledger.full();
            ready = full;
            text(g, "심연각인 " + std::to_string(ledger.marks) + "/6", x, y, 13.f, 0xFFFF907C, 0, full);
            text(g, "평타 " + std::to_string(ledger.basicChain) + "/3", x + gw, y, 11.f, kSub, 2);
            const float pad = 3.f;
            const float wMark = (gw - (abyss::cap - 1) * pad) / abyss::cap;
            for (int mark = 0; mark < abyss::cap; ++mark) {
                const RectF notch(x + mark * (wMark + pad), y + 18.f, wMark, 7.f);
                fillRound(g, notch, 2.f, mark < ledger.marks ? Color(255,252,55,40) : Color(220,65,27,33));
            }
            if (!world.abyssLedgerUnlocked()) status = "심연의 공명 미해금";
        } else if (showSouls) {
            const UltimateCharge charge = world.ultimateCharge();
            const bool full = charge.full();
            ready = full;
            text(g, "영혼 " + std::to_string(charge.souls) + " / " + std::to_string(kUltimateSoulCost),
                 x, y, 13.f, 0xFFA6FFF0);
            text(g, std::to_string(charge.percent()) + "%", x + gw, y, 12.f, full ? 0xFFA6FFF0 : kSub, 2, full);
            const RectF gauge(x, y + 18.f, gw, 7.f);
            if (full)
                fillRound(g, RectF(gauge.X - 1.f, gauge.Y - 2.f, gauge.Width + 2.f, gauge.Height + 4.f),
                          4.f, Color(65, 75, 255, 222));
            bar(g, gauge, static_cast<float>(charge.percent()) / 100.f, full ? 0xFF78FCE5 : 0xFF36C9B4);
            if (!charge.soulHarvestUnlocked) status = "영혼 수확 미해제";
            else if (!ultimate) status = full ? "충전 완료 · 궁극기 없음" : "영혼 10개 필요";
        } else {
            // 자원이 없는 궁극기: 영혼 대신 재사용 대기 게이지.
            const float cd = ultimateIndex < static_cast<int>(d.skillCd.size())
                                 ? d.skillCd[static_cast<size_t>(ultimateIndex)] : 0.f;
            const float total = std::max(0.01f, ultimate->cooldown);
            const float charge = std::clamp(1.f - cd / total, 0.f, 1.f);
            ready = charge >= 1.f && rec.level >= ultimate->unlockLevel;
            text(g, ultimate->name, x, y, 13.f, 0xFFA6FFF0);
            text(g, cd > 0.f ? fmtInt(cd) + "초" : "준비", x + gw, y, 12.f, ready ? 0xFFA6FFF0 : kSub, 2, ready);
            const RectF gauge(x, y + 18.f, gw, 7.f);
            if (ready)
                fillRound(g, RectF(gauge.X - 1.f, gauge.Y - 2.f, gauge.Width + 2.f, gauge.Height + 4.f),
                          4.f, Color(65, 75, 255, 222));
            bar(g, gauge, charge, ready ? 0xFF78FCE5 : 0xFF36C9B4);
        }
        const bool usable = ultimate && !status;
        text(g, status ? status : "궁극기 사용 가능", x, y + 27.f, 12.f, usable || ready ? 0xFFA6FFF0 : kSub, 0,
             usable);
        if (ultimate) {
            // 궁극기 아이콘. 누르면 쓴다(자동 모드에서도). 키 5와 짝이다.
            const RectF b(x + w - icon, y, icon, icon);
            if (usable)
                fillRound(g, RectF(b.X - 2.f, b.Y - 2.f, b.Width + 4.f, b.Height + 4.f), 8.f,
                          Color(110, 120, 255, 230));
            drawSkillBox(g, sprites, sp, d, ultimateIndex, b, rec.level, "5");
            offerTooltip(ultimateIndex, b);
            if (b.Contains(PointF(ctx.mouseX, ctx.mouseY)))
                strokeRound(g, b, 6.f, Color(255, 166, 255, 240), 2.f);
            out.push_back({b, UiAction::UseUltimate, 0, rec.level >= ultimate->unlockLevel});
            markRegion(b);
        }
        y += 48.f;
    }

    std::string state;
    if (game.screen() == Screen::Tower || game.screen() == Screen::FloorClear) {
        state = std::string("탑 ") + std::to_string(game.towerFloor()) + "층 · " + combatModeName(game.towerMode());
    } else if (game.hunting()) {
        state = std::string(combatModeName(game.huntMode())) + " · ";
        if (game.combatPaused()) state += "일시정지";
        else if (game.waveActive()) state += "전투 중";
        else state += "다음 무리 " + fmtInt(game.waveBreakLeft()) + "초";
    } else {
        state = std::string("대기 중 · 모드: ") + combatModeName(game.huntMode());
    }
    text(g, state, x, y, 13.f, kSub);
    y += 20.f;

    // 바탕화면 전투 토글과 모드 선택 (v0.5)
    bool inTower = game.screen() == Screen::Tower || game.screen() == Screen::FloorClear;
    bool on = game.hunting();
    toggle(g, out, ctx, RectF(x, y, w, 26.f), "바탕화면 전투", on,
           on ? UiAction::StopHunt : UiAction::StartHunt, 0, !inTower);
    y += 30.f;

    // 모드는 무리와 무리 사이에만 바꿀 수 있다(전투 도중 교체 방지)
    const CombatMode modes[3] = {CombatMode::Direct, CombatMode::SkillManual, CombatMode::Auto};
    const char* shortName[3] = {"직접", "스킬", "자동"};
    float bw = (w - 8.f) / 3.f;
    for (int i = 0; i < 3; ++i) {
        button(g, out, ctx, RectF(x + i * (bw + 4.f), y, bw, 24.f), shortName[i], UiAction::SetMode,
               static_cast<int>(modes[i]), game.canChangeMode(), game.huntMode() == modes[i]);
    }
    y += 28.f;

    // 드래곤을 화면 아래쪽 띠에만 둘지 (v0.6)
    toggle(g, out, ctx, RectF(x, y, w, 24.f), "아래쪽에만", game.confineToBand(), UiAction::ToggleConfine, 0, true);
    y += 28.f;

    // 스킬 칸 (v1.4: 장착한 4칸. 키 1~4와 짝이다)
    const float box = 40.f;
    for (int slot = 0; slot < kSkillSlots; ++slot) {
        RectF b(x + slot * (box + 6.f), y, box, box);
        const int index = game.skillSlots()[static_cast<size_t>(slot)];
        drawSkillBox(g, sprites, sp, d, index, b, rec.level, std::to_string(slot + 1));
        offerTooltip(index, b);
    }
    // 관리창 열기. 쓰지 않고 남은 스킬이 있으면 눈에 띄게 한다.
    // v1.4: 전에는 "스킬 ●" 였는데 ● 가 폰트에 없어 깨져 보였다(토글 스위치처럼 보인다는 제보).
    float hx = x + kSkillSlots * (box + 6.f) + 2.f;
    float hw = r.GetRight() - hx - 8.f;
    if (hw > 40.f) {
        // 탑에서는 열 수 없다(Game::openSkills 참고). 눌리지 않는다는 것을 보이게 둔다.
        button(g, out, ctx, RectF(hx, y, hw, 20.f), game.hasUnequippedSkill() ? "스킬 새것" : "스킬",
               UiAction::OpenSkills, 0, game.screen() == Screen::Desktop);
        const char* hint = nullptr;
        if (!ctx.inputEnabled) hint = "싸우기 시작하면 키보드를 받습니다";
        else if ((game.screen() == Screen::Tower ? game.towerMode() : game.huntMode()) == CombatMode::Direct)
            hint = "WASD 이동\n1~5 스킬";  // 칸이 좁다(약 60px) — 두 줄에 맞춘다
        else if ((game.screen() == Screen::Tower ? game.towerMode() : game.huntMode()) == CombatMode::SkillManual)
            hint = "1~4 스킬\n5 궁극기";
        if (hint) paragraph(g, hint, RectF(hx, y + 21.f, hw, box - 15.f), 9.f, kSub);
    }
    // 2026-11-20: 탑 도전 버튼은 스킬 칸 아래 줄이다(제목 줄에서 옮김). 바탕화면에서 무리 사이에만 누를 수 있다.
    y += box + 6.f;
    button(g, out, ctx, RectF(x, y, w, 24.f), "탑 도전", UiAction::OpenTower, 0,
           game.screen() == Screen::Desktop && !game.waveActive());
    if (hoveredSkill >= 0) drawSkillTooltip(g, sp, d, hoveredSkill, rec.level, hoveredIcon);
}

// 값을 끌어서 고르는 가로 막대. 오른쪽에 지금 값을 글자로 보여 준다.
// rect 에는 막대의 자리를, action 에는 끌기 동작을 담아 보낸다(App 이 rect 로 비율을 계산한다).
void Renderer::slider(Graphics& g, std::vector<UiButton>& out, const RenderContext& ctx, const RectF& r,
                      float value, float lo, float hi, UiAction action) {
    float ratio = std::clamp((value - lo) / std::max(0.0001f, hi - lo), 0.f, 1.f);
    float h = 6.f;
    RectF track(r.X, r.Y + (r.Height - h) * 0.5f, r.Width, h);
    fillRound(g, track, h * 0.5f, Color(255, 28, 30, 42));
    fillRound(g, RectF(track.X, track.Y, track.Width * ratio, h), h * 0.5f, Color(255, 96, 170, 240));
    float kx = track.X + track.Width * ratio;
    bool hover = r.Contains(PointF(ctx.mouseX, ctx.mouseY));
    fillCircle(g, kx, r.Y + r.Height * 0.5f, hover ? 9.f : 8.f, Color(255, 240, 246, 255));
    strokeRound(g, RectF(kx - 9.f, r.Y + r.Height * 0.5f - 9.f, 18.f, 18.f), 9.f, Color(160, 20, 24, 34), 1.f);
    out.push_back({r, action, 0, true});
    markRegion(r);
}

// 드래곤을 오른쪽 클릭하면 뜨는 모션 목록. 그림이 있는 모션만 보여 준다.
void Renderer::drawMotionMenu(Graphics& g, const Game& game, const Sprites& sprites, const RenderContext& ctx,
                              std::vector<UiButton>& out) {
    if (!game.motionMenuOpen() || !game.hasDragon()) return;
    const SpeciesDef& sp = speciesDef(game.dragonRecord().species);
    struct Row { AnimState st; const char* label; };
    const Row rows[] = {{AnimState::Idle, "대기"},   {AnimState::Move, "걷기"},  {AnimState::Fly, "날기"},
                        {AnimState::Rest, "엎드리기"}, {AnimState::Attack, "공격"}};
    // 시트가 있는 것만 고를 수 있게 한다(없으면 대체 그림이 나와 헷갈린다)
    std::vector<Row> avail;
    for (const Row& rw : rows) {
        Sheet sh = sprites.sheet(sp.key, rw.st);
        if (sh.bmp && sh.frames > 0) avail.push_back(rw);
    }
    if (avail.empty()) return;

    const float rowH = 30.f, wdt = 150.f;
    float hcount = static_cast<float>(avail.size()) + (game.motionForced() ? 1.f : 0.f);
    RectF r(game.motionMenuAt().x, game.motionMenuAt().y, wdt, 34.f + rowH * hcount + 8.f);
    r.X = std::clamp(r.X, 0.f, std::max(0.f, width_ - r.Width));
    r.Y = std::clamp(r.Y, 0.f, std::max(0.f, height_ - r.Height));
    panel(g, r, 242);
    text(g, "모션 고르기", r.X + 12.f, r.Y + 9.f, 13.f, kSub, 0, true);
    float y = r.Y + 30.f;
    for (const Row& rw : avail) {
        bool on = game.motionForced() && game.forcedMotion() == rw.st;
        button(g, out, ctx, RectF(r.X + 8.f, y, r.Width - 16.f, rowH - 4.f), rw.label, UiAction::SetMotion,
               static_cast<int>(rw.st), true, on);
        y += rowH;
    }
    if (game.motionForced()) {
        button(g, out, ctx, RectF(r.X + 8.f, y, r.Width - 16.f, rowH - 4.f), "자동으로 되돌리기",
               UiAction::ClearMotion);
    }
}

void Renderer::drawMenu(Graphics& g, const Game& game, const RenderContext& ctx, std::vector<UiButton>& out) {
    // 위치와 크기는 저장해 둔 값으로 그린다. 글자·버튼·여백을 모두 같은 배수로 키운다.
    const float s = game.menuScale();
    const float mw = 340.f * s;
    const float mh = 510.f * s;
    Vec2 saved = game.menuPos();
    float mx = saved.x >= 0.f ? saved.x : width_ - 96.f - mw;
    float my = saved.y >= 0.f ? saved.y : height_ - 16.f - 186.f - 12.f - mh;
    // 화면 밖으로 나가지 않게 맞춘다(크기를 키우거나 해상도가 바뀌어도 사라지지 않게)
    mx = std::clamp(mx, 0.f, std::max(0.f, width_ - mw));
    my = std::clamp(my, 0.f, std::max(0.f, height_ - mh));
    RectF r(mx, my, mw, mh);
    lastMenuRect_ = r;  // v1.9: App 이 끌기 범위를 자를 때 쓴다
    panel(g, r, 236);
    float x = r.X + 16.f * s;
    float w = r.Width - 32.f * s;
    float y = r.Y + 12.f * s;

    // 제목 줄: 끌어서 옮기고, 오른쪽 끝은 닫기
    {
        float btn = 26.f * s;
        RectF handle(r.X, r.Y, r.Width - (btn + 14.f * s), 30.f * s);
        out.push_back({handle, UiAction::DragMenu, 0, true});
        markRegion(handle);
        bool hov = handle.Contains(PointF(ctx.mouseX, ctx.mouseY));
        for (int i = 0; i < 3; ++i)
            fillRound(g, RectF(r.X + 10.f * s, r.Y + 9.f * s + i * 4.f * s, 14.f * s, 2.f * s), 1.f,
                      Color(hov ? 220 : 120, 180, 190, 220));
        text(g, "메뉴", x + 22.f * s, y, 17.f * s, kText, 0, true);
        button(g, out, ctx, RectF(r.GetRight() - btn - 8.f * s, r.Y + 4.f * s, btn, 22.f * s), "닫기",
               UiAction::CloseMenu);
    }
    y += 34.f * s;

    // 탭: 전투 설정 / 환경 설정
    int tab = game.menuTab();
    {
        float tw = (w - 6.f * s) * 0.5f;
        button(g, out, ctx, RectF(x, y, tw, 30.f * s), "전투 설정", UiAction::SetMenuTab, 0, true, tab == 0);
        button(g, out, ctx, RectF(x + tw + 6.f * s, y, tw, 30.f * s), "환경 설정", UiAction::SetMenuTab, 1, true,
               tab == 1);
    }
    y += 40.f * s;

    if (tab == 0) {
        // ---------------- 전투 설정 ----------------
        if (game.hunting())
            button(g, out, ctx, RectF(x, y, w, 42.f * s), "사냥 중단", UiAction::StopHunt, 0, true, false, true);
        else
            button(g, out, ctx, RectF(x, y, w, 42.f * s), "사냥 시작", UiAction::StartHunt);
        y += 52.f * s;

        text(g, "사냥 모드", x, y, 13.f * s, kSub, 0, true);
        if (!game.canChangeMode()) text(g, "전투 중에는 바꿀 수 없음", r.GetRight() - 16.f * s, y, 12.f * s, kWarnC, 2);
        y += 22.f * s;
        float bw = (w - 16.f * s) / 3.f;
        const CombatMode modes[3] = {CombatMode::Direct, CombatMode::SkillManual, CombatMode::Auto};
        bool autoAvailable = autoExpRemaining(game.dragonRecord()) > 0;
        for (int i = 0; i < 3; ++i) {
            bool en = game.canChangeMode() &&
                      (modes[i] != CombatMode::Auto || autoAvailable || game.huntMode() == CombatMode::Auto);
            button(g, out, ctx, RectF(x + i * (bw + 8.f * s), y, bw, 38.f * s), combatModeName(modes[i]),
                   UiAction::SetMode, static_cast<int>(modes[i]), en, game.huntMode() == modes[i]);
        }
        y += 44.f * s;
        if (!autoAvailable) text(g, "이 드래곤은 자동 사냥 상한에 도달했습니다.", x, y, 12.f * s, kAutoC);
        y += 20.f * s;

        text(g, "싸울 때 유지할 간격", x, y, 13.f * s, kSub, 0, true);
        y += 22.f * s;
        const char* keepName[cfg::kKeepRangeCount] = {"근접", "중간", "바깥"};
        float kw = (w - 16.f * s) / 3.f;
        for (int i = 0; i < cfg::kKeepRangeCount; ++i) {
            button(g, out, ctx, RectF(x + i * (kw + 8.f * s), y, kw, 34.f * s), keepName[i], UiAction::SetKeepRange, i,
                   true, game.keepRange() == i);
        }
        y += 42.f * s;
        paragraph(g, "스킬 수동에서는 방향키를 누르는 동안 직접 밀 수 있습니다. 키보드는 싸우는 중에만 받습니다.",
                  RectF(x, y, w, 40.f * s), 11.f * s, kSub);
        y += 44.f * s;

        float hw = (w - 8.f * s) * 0.5f;
        bool towerOk = !game.waveActive();
        // 스킬 관리는 전투에 속하므로 이 탭에 둔다. 남은 스킬이 있으면 글자로 알린다
        // (전에는 ● 를 찍었는데 폰트에 없어 깨져 보였다).
        button(g, out, ctx, RectF(x, y, hw, 38.f * s), game.hasUnequippedSkill() ? "스킬 관리 (새것)" : "스킬 관리",
               UiAction::OpenSkills, 0, game.hasDragon() && game.screen() == Screen::Desktop);
        button(g, out, ctx, RectF(x + hw + 8.f * s, y, hw, 38.f * s), "탑 도전", UiAction::OpenTower, 0, towerOk);
        y += 46.f * s;
        button(g, out, ctx, RectF(x, y, hw, 38.f * s), "기록·도감", UiAction::OpenCodex);
        button(g, out, ctx, RectF(x+hw+8.f*s,y,hw,38.f*s), "용군단 방어전", UiAction::OpenLegionDefense,0,game.hasDragon());
    } else {
        // ---------------- 환경 설정 ----------------
        text(g, "캐릭터 크기", x, y, 13.f * s, kSub, 0, true);
        int pct = static_cast<int>(game.charScale() * 100.f + 0.5f);
        text(g, std::to_string(pct) + "%", r.GetRight() - 16.f * s, y, 13.f * s, kText, 2, true);
        y += 20.f * s;
        slider(g, out, ctx, RectF(x, y, w, 24.f * s), game.charScale(), cfg::kCharScaleMin, cfg::kCharScaleMax,
               UiAction::DragCharSlider);
        y += 32.f * s;
        text(g, "그림만 커지고 맞는 거리·공격 범위는 그대로입니다.", x, y, 11.f * s, kSub);
        y += 26.f * s;

        toggle(g, out, ctx, RectF(x, y, w, 26.f * s), "드래곤을 아래쪽에만 두기", game.confineToBand(),
               UiAction::ToggleConfine, 0, true);
        y += 34.f * s;
        toggle(g, out, ctx, RectF(x, y, w, 26.f * s), "절전(조용할 때 프레임 줄이기)", game.powerSave(),
               UiAction::TogglePowerSave, 0, true);
        y += 32.f * s;
        paragraph(g, "노트북에서 배터리가 걱정되면 켜세요. 드래곤이 움직이는 동안에는 줄이지 않습니다.",
                  RectF(x, y, w, 34.f * s), 11.f * s, kSub);
        y += 40.f * s;

        // v1.9: 작업표시줄 꾸미기. 스킨에 taskbar.png 가 있는 드래곤에서만 효과가 있다.
        toggle(g, out, ctx, RectF(x, y, w, 26.f * s), "작업표시줄 꾸미기", game.taskbarSkin(),
               UiAction::ToggleTaskbarSkin, 0, true);
        y += 32.f * s;
        paragraph(g, "선택한 드래곤에 맞춰 작업표시줄에 띠를 덮습니다. 클릭은 그대로 통과하지만 "
                     "시작 단추와 아이콘이 가려 보일 수 있습니다.",
                  RectF(x, y, w, 46.f * s), 11.f * s, kSub);
        y += 52.f * s;

        button(g, out, ctx, RectF(x, y, w, 38.f * s),
               "드래곤 관리 (" + std::to_string(game.stable().size()) + "/" + std::to_string(cfg::kMaxStable) + ")",
               UiAction::OpenStable);
        y += 46.f * s;
        button(g, out, ctx, RectF(x, y, w, 36.f * s), "저장하고 게임 종료", UiAction::ExitGame);
    }

    // 오른쪽 아래 모서리: 끌어서 창 크기 바꾸기
    {
        float gsz = 16.f * s;
        RectF grip(r.GetRight() - gsz - 4.f, r.GetBottom() - gsz - 4.f, gsz, gsz);
        bool hov = grip.Contains(PointF(ctx.mouseX, ctx.mouseY));
        for (int i = 0; i < 3; ++i) {
            float o = i * 5.f * s;
            Pen pen(Color(hov ? 230 : 130, 180, 190, 220), 1.5f);
            g.DrawLine(&pen, grip.GetRight() - o, grip.GetBottom(), grip.GetRight(), grip.GetBottom() - o);
        }
        out.push_back({grip, UiAction::DragMenuSize, 0, true});
        markRegion(grip);
    }
}

void Renderer::drawNotices(Graphics& g, const Game& game) {
    float y = 18.f;
    for (const Notice& n : game.notices()) {
        float a = 1.f - std::clamp((n.t - (n.duration - 0.6f)) / 0.6f, 0.f, 1.f);
        a *= std::clamp(n.t / 0.2f, 0.f, 1.f);
        RectF r(width_ * 0.5f - 330.f, y, 660.f, 36.f);
        fillRound(g, r, 10.f, Color(static_cast<BYTE>(215 * a), 20, 22, 32));
        strokeRound(g, r, 10.f, col(n.color, 0.6f * a), 1.5f);
        uint32_t c = (n.color & 0x00FFFFFF) | (static_cast<uint32_t>(255 * a) << 24);
        text(g, n.text, r.X + r.Width * 0.5f, r.Y + 8.f, 15.f, c, 1, true);
        y += 42.f;
    }
}

void Renderer::drawTowerSelection(Graphics& g, const Game& game, const Sprites& sprites,
                                  const RenderContext& ctx, std::vector<UiButton>& out, FrameRegions* regions) {
    constexpr float designW = 1120.f, designH = 620.f;
    constexpr uint32_t gold = 0xFFFFCF82;
    const float ratio = std::min({1.25f, width_ / (designW + 24.f), height_ / (designH + 24.f)});
    if (ratio <= 0.f) return;
    const float ox = (width_ - designW * ratio) * 0.5f;
    const float oy = (height_ - designH * ratio) * 0.5f;
    const auto placed = [&](RectF r) {
        return RectF(ox + r.X * ratio, oy + r.Y * ratio, r.Width * ratio, r.Height * ratio);
    };
    const RectF window(0.f, 0.f, designW, designH);
    const RectF list(226.f, 82.f, 555.f, 371.f);
    const RectF track(765.f, 93.f, 14.f, 348.f);
    towerListRect_ = placed(list);
    if (regions) regions->add(placed(window));
    const auto state = g.Save();
    g.TranslateTransform(ox, oy);
    g.ScaleTransform(ratio, ratio);
    g.SetClip(window, CombineModeIntersect);
    const RenderContext local{ctx.inputEnabled, ctx.time, (ctx.mouseX - ox) / ratio,
                              (ctx.mouseY - oy) / ratio, ctx.scale * ratio};
    std::vector<UiButton> controls;
    const auto box = [&](const RectF& r, uint32_t fill, uint32_t outline) {
        fillRound(g, r, 9.f, col(fill));
        strokeRound(g, r, 9.f, col(outline), 1.4f);
    };
    const auto art = [&](const std::string& key, const RectF& r) {
        const UiPiece image = sprites.ui(game.uiSkin(), key);
        if (!image.valid()) return false;
        const float w = static_cast<float>(image.bmp->GetWidth()), h = static_cast<float>(image.bmp->GetHeight());
        if (w <= 0.f || h <= 0.f) return false;
        const float scale = std::max(r.Width / w, r.Height / h);
        const float sw = r.Width / scale, sh = r.Height / scale;
        g.DrawImage(image.bmp, r, (w - sw) * 0.5f, (h - sh) * 0.5f, sw, sh, UnitPixel);
        return true;
    };
    const auto kindLabel = [](FloorType kind) -> const char* {
        if (kind == FloorType::FieldBoss) return "필드 보스";
        if (kind == FloorType::MidBoss) return "중간 보스";
        return "일반";
    };
    const auto label = [](int floor) {
        const auto n = std::to_string(floor);
        return std::string(n.size() < 3 ? 3 - n.size() : 0, '0') + n + "층";
    };
    const auto highlight = [](FloorType kind) -> uint32_t {
        if (kind == FloorType::FieldBoss) return 0xFFFFAD7C;
        if (kind == FloorType::MidBoss) return 0xFFFF9BA8;
        return 0xFFB5C8FF;
    };
    const auto enemyKind = [](const TowerSpawn& spawn, bool boss) {
        EnemyKind kind{};
        return enemyFromKey(spawn.key, kind) ? kind : boss ? defaultBoss() : defaultMelee();
    };
    const auto portrait = [&](const TowerFloorDef& floor, RectF area, uint32_t color) {
        const auto clip = g.Save();
        g.SetClip(area, CombineModeIntersect);
        if (!floor.spawns.empty()) {
            const auto& enemy = enemyDef(enemyKind(floor.spawns.front(), floor.boss));
            const auto sprite = sprites.sheet("enemy:" + enemy.key, AnimState::Idle);
            if (sprite.bmp) {
                drawSheetFrame(g, sprite, 0, area.X + area.Width * 0.56f, area.Y + area.Height * 0.50f,
                               area.Height * (area.Height < 100.f ? 1.75f : 1.18f), enemy.artFacesRight, 0.f, 1.f);
            } else {
                fillCircle(g, area.X + area.Width * 0.56f, area.Y + area.Height * 0.55f,
                           area.Height * 0.23f, col(color, 0.55f));
            }
        }
        g.Restore(clip);
    };

    box(window, 0xFF100D20, 0xFF715B90);
    const auto mapped = [](const RectF& panel, float sourceWidth, float x, float y, float w, float h) {
        const float scale = panel.Width / sourceWidth;
        return RectF(panel.X + x * scale, panel.Y + y * scale, w * scale, h * scale);
    };
    const RectF header(12.f, 8.f, 1096.f, 1096.f * 82.f / 1380.f);
    const bool headerV2 = art("tower_header_v2", header);
    const RectF close = headerV2 ? mapped(header, 1380.f, 1281.f, 16.f, 79.f, 49.f)
                                 : RectF(1030.f, 24.f, 63.f, 34.f);
    const bool closeHover = close.Contains(PointF(local.mouseX, local.mouseY));
    if (!headerV2) {
        box(RectF(12.f, 12.f, 1096.f, 58.f), 0xFF221731, 0xFF9271A9);
        text(g, "탑 도전", 33.f, 19.f, 31.f, gold, 0, true);
        box(close, closeHover ? 0xFF573860 : 0xFF32213D, 0xFF906AA9);
        text(g, "닫기", 1061.5f, 31.f, 15.f, kText, 1, true);
    } else if (closeHover) {
        strokeRound(g, close, 6.f, col(gold), 1.f);
    }
    controls.push_back({close, UiAction::CloseModal, 0, true});

    const RectF tower(12.f, 82.f, 199.f, 371.f);
    box(tower, 0xFF211936, 0xFF6D517B);
    const int first = game.firstVisibleTowerFloor();
    const int scrollRange = std::max(0, game.towerFloorCount() - Game::visibleTowerFloors);
    const float target = scrollRange > 0 ? static_cast<float>(first - 1) / scrollRange : 0.f;
    if (towerArtTime_ < 0.f || ctx.time < towerArtTime_) {
        towerArtProgress_ = target;
    } else {
        const float elapsed = std::min(0.1f, ctx.time - towerArtTime_);
        towerArtProgress_ += (target - towerArtProgress_) * (1.f - std::exp(-12.f * elapsed));
    }
    towerArtTime_ = ctx.time;

    // 목록을 올라가면 같은 창을 통해 석탑의 더 높은 부분을 본다.
    constexpr float travel = 140.f;
    const float shift = travel * (towerArtProgress_ - 1.f);
    const auto towerClip = g.Save();
    g.SetClip(tower, CombineModeIntersect);
    const RectF tallArt(tower.X, tower.Y + shift, tower.Width, tower.Height + travel);
    if (!art("tower_illustration", tallArt)) {
        fillCircle(g, 66.f, 149.f + shift * 0.35f, 36.f, Color(105, 168, 128, 233));
        for (int tier = 0; tier < 10; ++tier) {
            const float width = std::min(174.f, 45.f + tier * 12.f);
            const float y = 119.f + tier * 48.f + shift;
            box(RectF(103.f - width * 0.5f, y, width, 55.f), 0xFF322543, 0xFF674E7B);
            box(RectF(98.f, y + 11.f, 10.f, 23.f), 0xFFB16F56, 0xFFE7A765);
        }
    }
    g.Restore(towerClip);
    strokeRound(g, tower, 9.f, col(0xFF6D517B), 1.4f);
    Pen route(col(0xFFBF936C), 2.f);
    g.DrawLine(&route, 162.f, 119.f, 162.f, 411.f);
    const auto& dragon = game.dragonRecord();
    const int selected = game.selectedTowerFloor();
    const int topFloor = game.topVisibleTowerFloor();
    for (int floor = topFloor; floor >= first; --floor) {
        const int row = topFloor - floor;
        const auto kind = floorType(floor);
        const auto& def = game.towerFloorDef(floor);
        const bool active = floor == selected;
        const float y = 88.f + row * 72.f;
        const RectF card(226.f, y, 525.f, 64.f);
        const uint32_t accent = highlight(kind);
        const char* key = kind == FloorType::FieldBoss ? "tower_card_field" :
                          kind == FloorType::MidBoss ? "tower_card_mid" : "tower_card_normal";
        if (!art(key, card)) {
            box(card, kind == FloorType::Normal ? 0xFF242943 : 0xFF3B2238, accent);
            portrait(def, RectF(card.X + 104.f, y + 2.f, 281.f, 60.f), accent);
        }
        if (active) {
            if (!art("tower_selection", card)) strokeRound(g, card, 8.f, col(gold), 3.f);
        } else if (card.Contains(PointF(local.mouseX, local.mouseY))) {
            strokeRound(g, card, 8.f, col(gold), 1.5f);
        }
        text(g, label(floor), 243.f, y + 6.f, 22.f, active ? gold : kText, 0, true, true);
        text(g, "권장 Lv." + std::to_string(game.towerRecommendedLevel(floor)), 244.f, y + 35.f, 14.f, kText, 0, false, true);
        text(g, kindLabel(kind), 730.f, y + 9.f, 16.f, accent, 2, true, true);
        if (dragon.clearedFloors.count(floor)) text(g, "돌파 완료", 730.f, y + 35.f, 13.f, gold, 2, false, true);
        controls.push_back({card, UiAction::SelectTowerFloor, floor, true});
        fillCircle(g, 162.f, y + 32.f, active ? 9.f : 6.f, col(active ? gold : accent));
        if (active) g.DrawLine(&route, 171.f, y + 32.f, 215.f, y + 32.f);
    }
    box(track, 0xFF211B33, 0xFF6D517B);
    if (scrollRange > 0) {
        constexpr float thumb = 42.f;
        const float top = track.Y + (track.Height - thumb) * (scrollRange - (first - 1)) / scrollRange;
        fillRound(g, RectF(track.X + 2.f, top, track.Width - 4.f, thumb), 4.f, col(gold));
        controls.push_back({track, UiAction::DragTowerScroll, static_cast<int>(thumb * ratio * 100.f), true});
    }

    const auto& def = game.towerFloorDef(selected);
    const auto kind = floorType(selected);
    const uint32_t accent = highlight(kind);
    const RectF detail(792.f, 82.f, 316.f, 316.f * 465.f / 400.f);
    const bool infoV2 = art("tower_info_panel_v2", detail);
    if (!infoV2) box(RectF(792.f, 82.f, 316.f, 371.f), 0xFF241A32, accent);
    const auto info = [&](float x, float y) { return mapped(detail, 400.f, x, y, 0.f, 0.f); };
    text(g, label(selected) + " · " + kindLabel(kind), 950.f, infoV2 ? info(0.f, 32.f).Y : 94.f, infoV2 ? 16.f : 22.f, gold, 1, true);
    const RectF detailArt = infoV2 ? mapped(detail, 400.f, 19.f, 59.f, 362.f, 192.f)
                                  : RectF(804.f, 128.f, 292.f, 155.f);
    if (!infoV2) box(detailArt, kind == FloorType::Normal ? 0xFF202840 : 0xFF51273E, accent);
    if (!art("tower_floor_" + std::to_string(selected), detailArt)) portrait(def, detailArt, accent);
    const float valueX = infoV2 ? info(125.f, 0.f).X : 807.f;
    text(g, std::string(infoV2 ? "Lv." : "권장 Lv.") + std::to_string(game.towerRecommendedLevel(selected)),
         valueX, infoV2 ? info(0.f, 269.f).Y : 293.f, infoV2 ? 13.f : 17.f, accent, 0, true);
    float ey = infoV2 ? info(0.f, 302.f).Y : 320.f;
    int spawnExp = 0;
    for (const auto& spawn : def.spawns) {
        const auto key = enemyKind(spawn, def.boss);
        spawnExp += spawn.count * enemyStatsFor(key, spawn.level).expReward;
        if (ey > 361.f) continue;
        const auto& enemy = enemyDef(key);
        text(g, enemy.name + " ×" + std::to_string(spawn.count) + "  Lv." + std::to_string(spawn.level),
             valueX, ey, 13.f, kText);
        ey += 18.f;
    }
    text(g, dragon.clearedFloors.count(selected) ? "이 드래곤 · 돌파 완료" : "이 드래곤 · 미격파", valueX, infoV2 ? info(0.f, 375.f).Y : 380.f, 13.f, gold);
    const bool reward = selected == game.towerFloorCount() && !game.save().firstClearFloors.count(selected);
    const std::string xp = "처치 EXP " + std::to_string(spawnExp);
    text(g, reward ? xp + " + 첫 돌파 " + std::to_string(cfg::kTowerClearExp) : xp,
         valueX, infoV2 ? info(0.f, 414.f).Y : 404.f, 13.f, kText);
    text(g, game.save().firstClearFloors.count(selected) ? "계정 첫 돌파 기록 있음" : "계정 첫 돌파 기록 없음",
         valueX, infoV2 ? info(0.f, 392.f).Y : 427.f, infoV2 ? 10.f : 12.f, kSub);

    const RectF dragonPanel(12.f, 468.f, 1096.f, 1096.f * 175.f / 1380.f);
    const bool dragonV2 = art("tower_dragon_panel_v2", dragonPanel);
    if (!dragonV2) box(dragonPanel, 0xFF231831, 0xFF9F7591);
    const auto panelAt = [&](float x, float y, float w = 0.f, float h = 0.f) {
        return mapped(dragonPanel, 1380.f, x, y, w, h);
    };
    const auto& actor = game.world().dragon();
    const auto& species = speciesDef(dragon.species);
    const RectF dragonArt = dragonV2 ? panelAt(24.f, 27.f, 144.f, 124.f) : RectF(23.f, 479.f, 130.f, 118.f);
    if (!art("tower_portrait_" + species.key, dragonArt)) {
        const auto sheet = sprites.sheet(species.key, AnimState::Idle);
        const float x = dragonArt.X + dragonArt.Width * 0.5f, y = dragonArt.Y + dragonArt.Height * 0.5f;
        const auto clip = g.Save();
        g.SetClip(dragonArt, CombineModeIntersect);
        if (sheet.bmp) drawSheetFrame(g, sheet, 0, x, y, dragonArt.Height, false, 0.f, 1.f);
        else fillCircle(g, x, y, 24.f, col(species.color));
        g.Restore(clip);
    }
    if (!dragonV2) {
        text(g, "출전 드래곤", 160.f, 482.f, 14.f, gold, 0, true);
        text(g, "장착 스킬", 537.f, 481.f, 14.f, gold, 0, true);
    }
    text(g, dragonName(dragon), 160.f, dragonV2 ? panelAt(0.f, 60.f).Y : 510.f, 22.f, kText, 0, true);
    text(g, "Lv." + std::to_string(dragon.level), 160.f, dragonV2 ? panelAt(0.f, 110.f).Y : 549.f, 20.f, gold, 0, true);
    const auto stat = [&](const char* name, const std::string& value, float y, float v2Y) {
        if (dragonV2) text(g, value, panelAt(612.f, 0.f).X, panelAt(0.f, v2Y).Y, 16.f, kText, 2);
        else text(g, std::string(name) + "   " + value, 333.f, y, 16.f, kText);
    };
    stat("HP", fmtInt(actor.hp) + " / " + fmtInt(actor.stats.maxHp), 492.f, 40.f);
    stat("공격력", fmtInt(actor.stats.atk * actor.abyssLedger.attackMultiplier()), 524.f, 78.f);
    stat("방어력", fmtInt(actor.stats.def), 556.f, 116.f);
    for (int i = 0; i < kSkillSlots; ++i) {
        const RectF slot = dragonV2 ? panelAt(661.f + i * 80.f, 59.f, 63.f, 63.f)
                                    : RectF(537.f + i * 63.f, 510.f, 54.f, 51.f);
        const int index = dragon.slots[i];
        drawSkillBox(g, sprites, species, actor, index, slot, dragon.level, std::to_string(i + 1));
        if (index >= 0 && index < static_cast<int>(species.skills.size()) &&
            slot.Contains(PointF(local.mouseX, local.mouseY)))
            text(g, species.skills[index].name, slot.X, slot.GetBottom() + 3.f, 12.f, kText);
    }
    const RectF enterArt = panelAt(1000.f, 40.f, 360.f, 360.f * 124.f / 508.f);
    RectF enter(826.f, 507.f, 254.f, 62.f);
    if (art("tower_enter_v2", enterArt)) {
        // 클릭 영역은 외곽의 투명 여백과 뾰족한 장식보다 보라색 본체에 가깝게 맞춘다.
        enter = mapped(enterArt, 508.f, 48.f, 23.f, 412.f, 73.f);
        if (enter.Contains(PointF(local.mouseX, local.mouseY))) strokeRound(g, enter, 12.f, col(gold, 0.7f), 1.f);
    } else {
        if (!art("tower_enter", enter)) box(enter, 0xFF633187, gold);
        if (enter.Contains(PointF(local.mouseX, local.mouseY))) strokeRound(g, enter, 10.f, col(gold), 3.f);
        text(g, "탑 입장", 953.f, 522.f, 27.f, kText, 1, true);
    }
    controls.push_back({enter, UiAction::ConfirmTowerFloor, 0, true});
    g.Restore(state);
    for (const auto& control : controls)
        out.push_back({placed(control.rect), control.action, control.arg, control.enabled});
}

bool Renderer::drawTowerBackground(Graphics& g, int floor, const RectF& a) {
    if (!sprites_ || scale_ <= 0.f) return false;
    const int zone = std::clamp((floor - 1) / 10 + 1, 1, 10);
    const int devX = static_cast<int>(std::floor(a.X * scale_ + 0.5f));
    const int devY = static_cast<int>(std::floor(a.Y * scale_ + 0.5f));
    const int devW = static_cast<int>(std::floor(a.GetRight() * scale_ + 0.5f)) - devX;
    const int devH = static_cast<int>(std::floor(a.GetBottom() * scale_ + 0.5f)) - devY;
    if (devW <= 0 || devH <= 0) return false;
    if (zone != towerBgZone_ || devW != towerBgW_ || devH != towerBgH_) {
        towerBgZone_ = zone;
        towerBgW_ = devW;
        towerBgH_ = devH;
        towerBg_.reset();
        towerBgMissing_ = true;
        std::unique_ptr<Bitmap> src = sprites_->loadTowerBackground(zone);
        if (src) {
            // 전투장 비율에 맞춰 가운데를 잘라(cover) 장치 크기로 한 번만 줄인다.
            auto dst = std::make_unique<Bitmap>(devW, devH, PixelFormat32bppPARGB);
            if (dst->GetLastStatus() == Ok) {
                Graphics cg(dst.get());
                cg.SetInterpolationMode(InterpolationModeHighQualityBicubic);
                cg.SetPixelOffsetMode(PixelOffsetModeHalf);
                const float sw = static_cast<float>(src->GetWidth()), sh = static_cast<float>(src->GetHeight());
                const float k = std::max(static_cast<float>(devW) / sw, static_cast<float>(devH) / sh);
                const float cw = static_cast<float>(devW) / k, ch = static_cast<float>(devH) / k;
                ImageAttributes ia;
                ia.SetWrapMode(WrapModeTileFlipXY);
                cg.DrawImage(src.get(), RectF(0.f, 0.f, static_cast<float>(devW), static_cast<float>(devH)),
                             (sw - cw) * 0.5f, (sh - ch) * 0.5f, cw, ch, UnitPixel, &ia);
                towerBg_ = std::move(dst);
                towerBgMissing_ = false;
            }
        }
    }
    if (towerBgMissing_ || !towerBg_) return false;
    Matrix saved;
    g.GetTransform(&saved);
    g.ResetTransform();
    g.DrawImage(towerBg_.get(), devX, devY);
    g.SetTransform(&saved);
    return true;
}

void Renderer::drawTowerHud(Graphics& g, const Game& game) {
    RectF a(game.arena().x, game.arena().y, game.arena().w, game.arena().h);
    text(g, "탑 " + std::to_string(game.towerFloor()) + "층 / " + std::to_string(game.towerFloorCount()), a.X + 16.f,
         a.Y - 34.f, 18.f, kText, 0, true, true);
    text(g, std::string(combatModeName(game.towerMode())) + " · 자동 사냥 불가", a.GetRight() - 16.f, a.Y - 30.f, 14.f,
         kSub, 2, false, true);
    for (const Enemy& e : game.world().enemies()) {
        if (enemyDef(e.kind).role != EnemyRole::Boss) continue;
        RectF br(a.X + a.Width * 0.2f, a.Y + 14.f, a.Width * 0.6f, 16.f);
        const float molten = game.world().moltenStatusRemaining(e);
        if (molten > 0.f)
            drawMoltenBadge(g, br.X + (br.Width - kEnemyBadgeWidth) * 0.5f,
                            br.Y - kEnemyBadgeHeight - 3.f, molten);
        const std::string& bn = enemyDef(e.kind).name;
        bar(g, br, e.hp / e.maxHp, e.phase2 ? 0xFFFF4D4D : 0xFFE0703A, e.phase2 ? bn + " (분노)" : bn);
    }
}

// ---------------------------------------------------------------------------
// 창(모달)
// ---------------------------------------------------------------------------

void Renderer::drawModal(Graphics& g, const Game& game, const Sprites& sprites, const RenderContext& ctx,
                         std::vector<UiButton>& out) {
    Screen sc = game.screen();
    float cx = width_ * 0.5f;
    float cy = height_ * 0.5f;
    const DragonRecord& rec = game.dragonRecord();

    if (sc == Screen::Select || sc == Screen::Stable || sc == Screen::Skills || sc == Screen::Shop) {
        // 좁은 작업 영역에서는 창과 클릭 좌표에 동일한 축소율을 적용한다.
        const float factor = std::min({1.f, width_ / 870.f, height_ / 1010.f});
        if (factor <= 0.f) return;
        const float originalWidth = width_, originalHeight = height_, originalScale = scale_;
        const size_t first = out.size();
        const size_t firstRegion = g_regions ? g_regions->hit.size() : 0;
        const auto transform = g.Save();
        g.ScaleTransform(factor, factor);
        width_ /= factor;
        height_ /= factor;
        if (factor < 1.f) scale_ = 0.f;  // 캐시의 장치 좌표 붙이기 대신 현재 변환으로 그린다.
        RenderContext local = ctx;
        local.mouseX /= factor;
        local.mouseY /= factor;
        if (sc == Screen::Select) drawSelect(g, game, sprites, local, out);
        else if (sc == Screen::Stable) drawStable(g, game, sprites, local, out);
        else if (sc == Screen::Shop) drawShop(g, game, local, out);
        else drawSkills(g, game, sprites, local, out);
        const auto scaleRect = [factor](RectF& r) {
            r.X *= factor; r.Y *= factor; r.Width *= factor; r.Height *= factor;
        };
        for (size_t i = first; i < out.size(); ++i) scaleRect(out[i].rect);
        if (g_regions)
            for (size_t i = firstRegion; i < g_regions->hit.size(); ++i) scaleRect(g_regions->hit[i]);
        g.Restore(transform);
        width_ = originalWidth;
        height_ = originalHeight;
        scale_ = originalScale;
        return;
    }
    switch (sc) {
        case Screen::TowerSelect: break;  // drawOverlay에서 전용 레이아웃으로 처리
        case Screen::Select:
        case Screen::Stable:
        case Screen::Skills:
        case Screen::Shop:
            break;
        case Screen::Codex:
            drawCodex(g, game, ctx, out);
            break;
        case Screen::AutoWarning: {
            RectF r(cx - 290.f, cy - 160.f, 580.f, 320.f);
            panel(g, r);
            text(g, "자동 사냥을 시작할까요?", r.X + 24.f, r.Y + 20.f, 20.f, kText, 0, true);
            std::string body =
                "• 드래곤이 스스로 이동·공격·스킬을 사용합니다.\n"
                "• 자동 사냥에서도 피해를 입습니다. 체력이 0이 되면 이 드래곤은 영구히 사라집니다.\n"
                "• 다른 앱이 전체화면이어도 자동 사냥은 계속됩니다(숨김은 일시정지가 아닙니다).\n"
                "• 자동으로 얻을 수 있는 경험치는 남은 " + std::to_string(autoExpRemaining(rec)) +
                "까지이며, 상한에 도달하면 자동으로 멈춥니다.";
            paragraph(g, body, RectF(r.X + 24.f, r.Y + 62.f, r.Width - 48.f, 150.f), 14.f, kText);
            text(g, "현재 체력 " + fmtInt(game.world().dragon().hp) + " / " + fmtInt(game.world().dragon().stats.maxHp),
                 r.X + 24.f, r.Y + 216.f, 14.f, kWarnC, 0, true);
            button(g, out, ctx, RectF(r.X + 24.f, r.GetBottom() - 64.f, 250.f, 44.f), "자동 사냥 시작", UiAction::ConfirmAuto);
            button(g, out, ctx, RectF(r.GetRight() - 24.f - 180.f, r.GetBottom() - 64.f, 180.f, 44.f), "취소",
                   UiAction::CloseModal);
            break;
        }
        case Screen::TowerWarning: {
            const bool partyFloor = game.fieldBossFloorSelected();
            const int partyRows = partyFloor ? static_cast<int>(game.stable().size()) : 0;
            const float extraH = partyFloor ? 70.f + 40.f * static_cast<float>(partyRows) : 0.f;
            RectF r(cx - 310.f, cy - 236.f - extraH * 0.5f, 620.f, 472.f + extraH);
            panel(g, r);
            text(g, "탑에 도전할까요?", r.X + 24.f, r.Y + 20.f, 20.f, kText, 0, true);
            const int floor = game.selectedTowerFloor();
            const int recommended = game.towerRecommendedLevel(floor);
            text(g, std::to_string(floor) + (partyFloor ? "층 · 필드 보스 · 4마리 파티 도전" : "층 · 단독 도전"), r.X + 24.f,
                 r.Y + 56.f, 14.f, partyFloor ? 0xFFFFAD7C : kSub, 0, partyFloor);
            bool low = rec.level < recommended;
            text(g, "현재 Lv." + std::to_string(rec.level) + "  ·  권장 Lv." + std::to_string(recommended),
                 r.X + 24.f, r.Y + 84.f, 16.f, low ? kWarnC : kHpC, 0, true);
            RectF danger(r.X + 24.f, r.Y + 116.f, r.Width - 48.f, 92.f);
            fillRound(g, danger, 8.f, Color(120, 120, 20, 24));
            paragraph(g,
                      "탑에서 체력이 0이 되면 " + dragonName(rec) + "은(는) 영구히 사라지고 다시 사용할 수 없습니다. "
                      "레벨·경험치·스킬은 모두 사라지며, 탑 최고 기록과 도감만 남습니다.",
                      RectF(danger.X + 12.f, danger.Y + 10.f, danger.Width - 24.f, danger.Height - 16.f), 14.f, 0xFFFFC2C2,
                      0, true);
            paragraph(g,
                      "탑에서는 자동 사냥을 쓸 수 없습니다. 들어가면 체력이 모두 회복되고, 층을 돌파할 때마다 30% 회복합니다. "
                      "층 사이에서 탑을 나가면 드래곤은 살아서 돌아옵니다.",
                      RectF(r.X + 24.f, r.Y + 220.f, r.Width - 48.f, 60.f), 13.f, kSub);
            {
                // T6: 가방의 물약을 모두 가지고 간다(개수 제한 없음). 쓰지 않은 것은 나올 때 돌려받는다.
                const SaveData& sv = game.save();
                const float py = r.Y + 290.f;
                text(g, "가지고 갈 물약", r.X + 24.f, py, 14.f, kText, 0, true);
                std::string line;
                int total = 0;
                for (int k = 0; k < kPotionKinds; ++k) {
                    const int n = sv.potion(static_cast<PotionKind>(k));
                    total += n;
                    if (n > 0) line += std::string(line.empty() ? "" : "  ·  ") + potionName(static_cast<PotionKind>(k)) + " " + std::to_string(n);
                }
                text(g, total > 0 ? line : std::string("가방에 물약이 없습니다. 상점에서 살 수 있습니다."), r.X + 24.f, py + 26.f,
                     14.f, total > 0 ? kText : 0xFF7C8090);
                text(g, "가방에 있는 물약을 모두 가지고 갑니다. 남은 것은 나올 때 돌려받습니다.", r.X + 24.f, py + 48.f, 12.f, kSub);
            }
            if (partyFloor) {
                // T7: 출전 4마리 고르기. 지금 띄운 드래곤은 늘 들어가고 조작한다. 상한을 넘으면 고를 수 없다.
                const int cap = fieldBossLevelCap(floor);
                float py = r.Y + 360.f;
                text(g, "출전 드래곤 " + std::to_string(game.partyPick().size()) + " / " +
                            std::to_string(cfg::kFieldBossPartySize) + "  ·  레벨 상한 Lv." + std::to_string(cap),
                     r.X + 24.f, py, 14.f, kText, 0, true);
                py += 26.f;
                const auto& list = game.stable();
                for (int i = 0; i < static_cast<int>(list.size()); ++i) {
                    const DragonRecord& d = list[static_cast<size_t>(i)];
                    const bool me = d.id == rec.id;
                    const bool picked = game.partyPicked(d.id);
                    const bool over = d.level > cap;
                    text(g, dragonName(d) + "  Lv." + std::to_string(d.level) + (me ? "  (조작)" : "") +
                                (over ? "  — 레벨 상한 초과" : ""),
                         r.X + 32.f, py + 8.f, 13.f, over ? kWarnC : (picked ? kText : kSub));
                    button(g, out, ctx, RectF(r.GetRight() - 24.f - 120.f, py + 2.f, 120.f, 32.f),
                           me ? "조작" : (picked ? "빼기" : "넣기"), UiAction::TogglePartyMember, i,
                           !me && (picked || (!over && static_cast<int>(game.partyPick().size()) < cfg::kFieldBossPartySize)),
                           picked);
                    py += 40.f;
                }
                if (const char* why = game.partyBlockedReason())
                    text(g, why, r.X + 24.f, py + 4.f, 13.f, kWarnC, 0, true);
            }
            float bw = (r.Width - 48.f - 16.f) / 3.f;
            float by = r.GetBottom() - 68.f;
            button(g, out, ctx, RectF(r.X + 24.f, by, bw, 46.f), "직접 조작으로 도전", UiAction::EnterTower,
                   static_cast<int>(CombatMode::Direct));
            button(g, out, ctx, RectF(r.X + 24.f + bw + 8.f, by, bw, 46.f), "스킬 수동으로 도전", UiAction::EnterTower,
                   static_cast<int>(CombatMode::SkillManual));
            button(g, out, ctx, RectF(r.X + 24.f + (bw + 8.f) * 2.f, by, bw, 46.f), "취소", UiAction::CloseModal);
            break;
        }
        case Screen::FloorClear: {
            RectF r(cx - 260.f, cy - 130.f, 520.f, 260.f);
            panel(g, r);
            text(g, std::to_string(game.towerFloor()) + "층 돌파!", r.X + r.Width * 0.5f, r.Y + 24.f, 24.f, 0xFFFFE9A8, 1,
                 true);
            text(g, "체력이 30% 회복되었습니다.", r.X + r.Width * 0.5f, r.Y + 66.f, 15.f, kText, 1);
            const DragonActor& d = game.world().dragon();
            bar(g, RectF(r.X + 60.f, r.Y + 100.f, r.Width - 120.f, 16.f), d.hp / d.stats.maxHp, kHpC,
                "체력 " + fmtInt(d.hp) + " / " + fmtInt(d.stats.maxHp));
            // v1.6: 층 수가 데이터에서 오므로 "마지막 층인가"가 아니라 "다음 층이 보스인가"로 본다.
            const bool nextParty = floorType(game.towerFloor() + 1) == FloorType::FieldBoss;
            std::string next = nextParty ? "다음은 필드 보스입니다. 탑 선택창에서 4마리로 도전하세요."
                               : game.towerFloorDef(game.towerFloor() + 1).boss ? "다음은 보스 층입니다." : "다음 층으로 갈까요?";
            text(g, next, r.X + r.Width * 0.5f, r.Y + 130.f, 14.f, nextParty ? kWarnC : kSub, 1);
            button(g, out, ctx, RectF(r.X + 24.f, r.GetBottom() - 66.f, 220.f, 46.f), "다음 층", UiAction::NextFloor, 0,
                   !nextParty);
            button(g, out, ctx, RectF(r.GetRight() - 24.f - 220.f, r.GetBottom() - 66.f, 220.f, 46.f), "탑에서 나가기",
                   UiAction::LeaveTower);
            break;
        }
        case Screen::TowerVictory: {
            RectF r(cx - 260.f, cy - 130.f, 520.f, 260.f);
            panel(g, r);
            text(g, "탑 정복!", r.X + r.Width * 0.5f, r.Y + 26.f, 28.f, 0xFFFFD86B, 1, true);
            text(g, dragonName(rec) + "이(가) 탑의 수호자를 쓰러뜨렸습니다.", r.X + r.Width * 0.5f, r.Y + 76.f, 15.f, kText,
                 1);
            const std::string reward = game.towerFinalRewardGranted()
                ? "첫 돌파 보상 +" + std::to_string(cfg::kTowerClearExp) + " EXP"
                : "마지막 층 돌파";
            text(g, reward + "  ·  정복 횟수 " +
                        std::to_string(game.save().towerClears),
                 r.X + r.Width * 0.5f, r.Y + 106.f, 15.f, kExpC, 1, true);
            button(g, out, ctx, RectF(r.X + r.Width * 0.5f - 120.f, r.GetBottom() - 70.f, 240.f, 46.f), "바탕화면으로",
                   UiAction::LeaveTower);
            break;
        }
        case Screen::Death: {
            RectF r(cx - 290.f, cy - 150.f, 580.f, 300.f);
            panel(g, r, 245);
            const GraveEntry* gr = game.lastGrave();
            text(g, "드래곤이 쓰러졌습니다", r.X + r.Width * 0.5f, r.Y + 24.f, 24.f, kDanger, 1, true);
            if (gr) {
                std::string who = std::string(speciesDef(gr->species).name) + " #" + std::to_string(gr->id) + " · Lv." +
                                  std::to_string(gr->level);
                text(g, who, r.X + r.Width * 0.5f, r.Y + 70.f, 17.f, kText, 1, true);
                text(g, "쓰러진 곳: " + placeLabel(gr->place), r.X + r.Width * 0.5f, r.Y + 100.f, 14.f, kSub, 1);
            }
            paragraph(g, "이 드래곤은 다시 사용할 수 없습니다. 탑 최고 기록(" + std::to_string(game.save().bestFloor) +
                             "층)과 도감은 남아 있습니다. 새 드래곤으로 다시 도전하세요.",
                      RectF(r.X + 40.f, r.Y + 130.f, r.Width - 80.f, 60.f), 14.f, kText, 1);
            button(g, out, ctx, RectF(r.X + r.Width * 0.5f - 130.f, r.GetBottom() - 70.f, 260.f, 46.f), "새 드래곤 선택",
                   UiAction::AckDeath);
            break;
        }
        default:
            break;
    }
}

void Renderer::drawSelect(Graphics& g, const Game& game, const Sprites& sprites, const RenderContext& ctx,
                          std::vector<UiButton>& out) {
    // v0.2: 종이 폴더로 늘어날 수 있으므로 화면 너비에 맞춰 카드 크기를 줄이고,
    // 그래도 넘치면 들어가는 만큼만 보여 준다.
    const float gap = 14.f;
    const float minCardW = 150.f;
    const float maxCardW = 222.f;
    const float availW = width_ - 150.f - 48.f;  // 양옆 여백과 패널 안쪽 여백
    int total = speciesCount();
    int shown = std::max(1, total);
    float cardW = maxCardW;
    while (shown > 1) {
        cardW = (availW - gap * (shown - 1)) / shown;
        if (cardW >= minCardW) break;
        --shown;
    }
    cardW = std::clamp(cardW, minCardW, maxCardW);

    const float pw = cardW * shown + gap * (shown - 1) + 48.f;
    const float ph = 600.f;
    RectF r(width_ * 0.5f - pw * 0.5f, height_ * 0.5f - ph * 0.5f, pw, ph);
    r = modalPanel(g, r, 242);
    const auto contentClip = g.Save();
    g.SetClip(r, CombineModeIntersect);
    // v1.3: 관리창에서 "새 드래곤"으로 들어왔으면 돌아갈 수 있어야 한다.
    bool adding = game.addingDragon();
    text(g, adding ? "새 드래곤 데려오기" : "드래곤 선택", r.X + 24.f, r.Y + 18.f, 22.f, kText, 0, true);
    std::string sub = adding ? "보유 목록에 더합니다. 지금 띄워 둔 드래곤은 그대로 있습니다."
                             : "함께 탑을 오를 드래곤 한 마리를 고르세요. 이름과 수치는 임시안입니다.";
    if (shown < total) sub += "  (" + std::to_string(total) + "종 중 " + std::to_string(shown) + "종 표시)";
    text(g, sub, r.X + 24.f, r.Y + 54.f, 14.f, kSub);
    float hx = r.GetRight() - 24.f - 130.f;
    if (adding) {
        button(g, out, ctx, RectF(hx, r.Y + 18.f, 130.f, 34.f), "관리창으로", UiAction::OpenStable);
        hx -= 138.f;
    }
    if (!game.save().graves.empty() || game.save().bestFloor > 0) {
        button(g, out, ctx, RectF(hx, r.Y + 18.f, 130.f, 34.f), "기록·도감", UiAction::OpenCodex);
    }

    float y0 = r.Y + 88.f;
    for (int i = 0; i < shown; ++i) {
        const SpeciesDef& sp = speciesDef(static_cast<Species>(i));
        RectF c(r.X + 24.f + i * (cardW + gap), y0, cardW, ph - 88.f - 72.f);
        bool hover = c.Contains(PointF(ctx.mouseX, ctx.mouseY));
        fillRound(g, c, 10.f, hover ? Color(255, 44, 48, 68) : Color(255, 34, 37, 52));
        strokeRound(g, c, 10.f, col(sp.color, hover ? 1.f : 0.6f), hover ? 2.5f : 1.5f);

        DragonActor preview;
        preview.species = sp.id;
        preview.facing = Vec2{1.f, 0.f};
        preview.anim = AnimState::Idle;
        Bitmap* portrait = sp.selectionPortrait ? sprites.get("dragon_" + sp.key) : nullptr;
        if (portrait && portrait->GetWidth() > 0) {
            const float fittedHeight = std::min(96.f, (c.Width - 24.f) *
                static_cast<float>(portrait->GetHeight()) / portrait->GetWidth());
            drawSprite(g, portrait, c.X + c.Width * 0.5f, c.Y + 62.f, fittedHeight, false, 0.f, 1.f);
        } else {
            drawDragon(g, preview, sprites, ctx.time + i, c.X + c.Width * 0.5f, c.Y + 62.f, 96.f, true);
        }

        float x = c.X + 14.f;
        float y = c.Y + 128.f;
        text(g, sp.name, x, y, 17.f, kText, 0, true);
        text(g, sp.role, c.GetRight() - 14.f, y + 2.f, 13.f, sp.color, 2, true);
        y += 28.f;
        paragraph(g, sp.desc, RectF(x, y, c.Width - 28.f, 40.f), 12.f, kSub);
        y += 42.f;
        DragonStats st = statsFor(sp.id, 1);
        text(g, "체력 " + fmtInt(st.maxHp) + " · 공격 " + fmtInt(st.atk) + " · 방어 " + fmtInt(st.def), x, y, 12.f, kText);
        y += 18.f;
        std::string line2 = "속도 " + fmtInt(st.speed) + " · 회피 " + fmtPct(st.dodge);
        if (st.regen > 0.f) line2 += " · 재생";
        text(g, line2, x, y, 12.f, kText);
        y += 26.f;
        const size_t previewSkills = std::min<size_t>(2, sp.skills.size());
        for (size_t skillIndex = 0; skillIndex < previewSkills; ++skillIndex) {
            const auto& s = sp.skills[skillIndex];
            text(g, s.name, x, y, 12.f, 0xFFE8EAF2, 0, true);
            text(g, "Lv." + std::to_string(s.unlockLevel), c.GetRight() - 14.f, y, 12.f, kSub, 2);
            y += 17.f;
            paragraph(g, s.desc, RectF(x, y, c.Width - 28.f, 30.f), 11.f, 0xFF9AA2B4);
            y += 30.f;
        }
        if (sp.skills.size() > previewSkills)
            text(g, "외 " + std::to_string(sp.skills.size() - previewSkills) + "개 · 스킬 관리에서 확인", x, y, 10.f, kSub);
        button(g, out, ctx, RectF(c.X + 14.f, c.GetBottom() - 52.f, c.Width - 28.f, 40.f), "이 드래곤으로 시작",
               UiAction::ChooseSpecies, i);
    }
    RectF warn(r.X + 24.f, r.GetBottom() - 60.f, r.Width - 48.f, 40.f);
    fillRound(g, warn, 8.f, Color(110, 120, 20, 24));
    text(g, "드래곤이 쓰러지면 그 개체는 되살릴 수 없습니다. 탑 최고 기록과 도감은 남습니다.", warn.X + warn.Width * 0.5f,
         warn.Y + 10.f, 14.f, 0xFFFFC2C2, 1, true);
    g.Restore(contentClip);
}

void Renderer::drawStable(Graphics& g, const Game& game, const Sprites& sprites, const RenderContext& ctx,
                          std::vector<UiButton>& out) {
    const std::vector<DragonRecord>& list = game.stable();
    const SaveData& s = game.save();
    const int rows = std::max(static_cast<int>(list.size()), s.stableCapacity());  // T6: 칸 수는 늘어난다
    // 4칸이면 예전 크기(580). 칸이 늘면 창을 아래로 늘린다(최대 9칸 ≈ 980, drawModal 이 화면에 맞춰 줄인다).
    const float winH = 580.f + 84.f * static_cast<float>(std::max(0, rows - 4));
    RectF r(width_ * 0.5f - 350.f, height_ * 0.5f - winH * 0.5f, 700.f, winH);
    r = modalPanel(g, r, 244);
    const auto contentClip = g.Save();
    g.SetClip(r, CombineModeIntersect);
    text(g, "드래곤 관리", r.X + 24.f, r.Y + 18.f, 22.f, kText, 0, true);
    text(g, std::to_string(list.size()) + " / " + std::to_string(s.stableCapacity()) + " 마리  ·  크레딧 " +
             std::to_string(game.credits()),
         r.GetRight() - 24.f, r.Y + 24.f, 14.f, kSub, 2);

    const char* why = game.switchBlockedReason();
    text(g, why ? why : "바탕화면에 띄운 드래곤이 지금 플레이하는 드래곤입니다.", r.X + 24.f, r.Y + 48.f, 13.f,
         why ? kWarnC : kSub);

    float y = r.Y + 76.f;
    const float rowH = 84.f;
    for (int i = 0; i < rows; ++i) {
        RectF row(r.X + 20.f, y, r.Width - 40.f, rowH - 8.f);
        bool filled = i < static_cast<int>(list.size());
        if (!filled) {
            // 빈 자리: 새 드래곤을 데려온다
            fillRound(g, row, 10.f, Color(90, 40, 44, 58));
            strokeRound(g, row, 10.f, Color(120, 90, 100, 130), 1.f);
            text(g, "비어 있음", row.X + 18.f, row.Y + row.Height * 0.5f - 10.f, 14.f, 0xFF7C8090, 0, true);
            // 2026-11-24: 처음 4마리만 공짜(모두 죽으면 한 마리). 그 뒤는 상점의 알.
            const float bh = std::min(40.f, row.Height - 8.f);
            RectF b(row.GetRight() - 170.f, row.Y + (row.Height - bh) * 0.5f, 150.f, bh);
            if (game.freeDragonAvailable())
                button(g, out, ctx, b, "새 드래곤 (공짜)", UiAction::AddDragon, 0, true);
            else
                button(g, out, ctx, b, "상점에서 알 사기", UiAction::OpenShop, 0, true);
            y += rowH;
            continue;
        }
        const DragonRecord& d = list[static_cast<size_t>(i)];
        const SpeciesDef& sp = speciesDef(d.species);
        bool active = i == game.activeIndex() && game.hasDragon();
        fillRound(g, row, 10.f, active ? Color(235, 42, 60, 96) : Color(215, 32, 34, 46));
        strokeRound(g, row, 10.f, active ? Color(255, 120, 180, 255) : Color(120, 80, 88, 120), active ? 2.f : 1.f);

        // 작은 미리보기
        DragonActor preview;
        preview.species = d.species;
        preview.alive = true;
        preview.anim = AnimState::Idle;
        drawDragon(g, preview, sprites, ctx.time + i * 0.7f, row.X + 48.f, row.Y + 40.f, 66.f, true);

        float tx = row.X + 96.f;
        fillCircle(g, tx + 6.f, row.Y + 18.f, 6.f, col(sp.color));
        text(g, dragonName(d), tx + 18.f, row.Y + 9.f, 16.f, kText, 0, true);
        text(g, "Lv." + std::to_string(d.level), tx + 18.f + 150.f, row.Y + 10.f, 15.f, 0xFFFFE9A8, 0, true);

        float maxHp = game.maxHpOf(d);
        float hp = active ? game.world().dragon().hp : (d.hp < 0.f ? maxHp : d.hp);
        bar(g, RectF(tx + 18.f, row.Y + 34.f, 240.f, 14.f), hp / std::max(1.f, maxHp), kHpC,
            "체력 " + fmtInt(hp) + " / " + fmtInt(maxHp));
        if (!active) {
            bool full = hp >= maxHp - 0.5f;
            text(g, full ? "쉬는 중 · 체력 가득" : "쉬는 중 · 회복하고 있습니다", tx + 18.f, row.Y + 54.f, 12.f,
                 full ? 0xFF8CFFA0 : kSub);
        } else {
            text(g, "바탕화면에 떠 있음 · 플레이 중", tx + 18.f, row.Y + 54.f, 12.f, 0xFFBFD4FF);
        }

        RectF btn(row.GetRight() - 170.f, row.Y + 18.f, 150.f, 40.f);
        if (active) {
            button(g, out, ctx, btn, "표시 중", UiAction::None, 0, false, true);
        } else {
            button(g, out, ctx, btn, "바탕화면에 표시", UiAction::ShowDragon, i, game.canSwitchDragon());
        }
        y += rowH;
    }

    // 묘비
    y += 6.f;
    text(g, "묘비 (" + std::to_string(s.graves.size()) + ")", r.X + 24.f, y, 14.f, kSub, 0, true);
    y += 22.f;
    if (s.graves.empty()) {
        text(g, "아직 없습니다.", r.X + 24.f, y, 13.f, 0xFF7C8090);
    } else {
        // 최근 것부터 한 줄에 둘씩
        int shown = 0;
        for (auto it = s.graves.rbegin(); it != s.graves.rend() && shown < 4; ++it, ++shown) {
            float bx = r.X + 24.f + (shown % 2) * 330.f;
            float by = y + (shown / 2) * 20.f;
            text(g, "✝ " + speciesDef(it->species).name + " Lv." + std::to_string(it->level) + " · " +
                        placeLabel(it->place),
                 bx, by, 13.f, 0xFFB9A8C8);
        }
        if (s.graves.size() > 4)
            text(g, "그 밖 " + std::to_string(s.graves.size() - 4) + "마리는 기록·도감에서 볼 수 있습니다.",
                 r.X + 24.f, y + 44.f, 12.f, 0xFF7C8090);
    }

    // 닫기 — 띄운 개체가 없으면 닫을 수 없다(드래곤 없이 바탕화면만 남지 않게)
    bool canClose = game.hasDragon();
    button(g, out, ctx, RectF(r.GetRight() - 300.f, r.GetBottom() - 54.f, 130.f, 40.f), "상점", UiAction::OpenShop);
    button(g, out, ctx, RectF(r.GetRight() - 150.f, r.GetBottom() - 54.f, 130.f, 40.f),
           canClose ? "닫기" : "띄울 드래곤을 고르세요", UiAction::CloseStable, 0, canClose);
    g.Restore(contentClip);
}
// ---------------------------------------------------------------------------
// 탑 100층 T6 상점(2026-11-24). 수치·규칙은 core(Game::buy, shopBlockedReason)가 정한다.
// ---------------------------------------------------------------------------
void Renderer::drawShop(Graphics& g, const Game& game, const RenderContext& ctx, std::vector<UiButton>& out) {
    const SaveData& s = game.save();
    struct Item {
        ShopItem id;
        std::string name;
        std::string desc;
        int have;  // 가방 수량(-1 이면 표시 안 함)
    };
    const auto pct = [](float v) { return std::to_string(static_cast<int>(v * 100.f + 0.5f)) + "%"; };
    const auto sec = [](float v) { return std::to_string(static_cast<int>(v)) + "초"; };
    const auto oneDecimal = [](float v) {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%.1f", static_cast<double>(v));
        return std::string(buf);
    };
    const Item items[] = {
        {ShopItem::Egg, "드래곤 알", "바로 부화합니다. 종은 무작위, Lv.1. 빈 칸이 있어야 하고 살 때마다 비싸집니다.", -1},
        {ShopItem::PotionSmall, "물약(소)", "탑 전용. 체력 " + pct(cfg::kPotionSmallHeal) + " 회복.", s.potionSmall},
        {ShopItem::PotionLarge, "물약(대)", "탑 전용. 체력 " + pct(cfg::kPotionLargeHeal) + " 회복.", s.potionLarge},
        {ShopItem::PotionFury, "분노의 물약",
         "탑 전용. " + sec(cfg::kFuryTime) + " 동안 공격력 +" + pct(cfg::kFuryAtkMul - 1.f) + ".", s.potionFury},
        {ShopItem::PotionGuard, "수호의 물약",
         "탑 전용. " + sec(cfg::kGuardTime) + " 동안 받는 피해 -" + pct(1.f - cfg::kGuardDamageMul) + ".", s.potionGuard},
        {ShopItem::PotionSwift, "신속의 물약",
         "탑 전용. " + sec(cfg::kSwiftTime) + " 동안 스킬 쿨타임이 " + oneDecimal(cfg::kSwiftCdMul) + "배 빨리 돕니다.",
         s.potionSwift},
        {ShopItem::HunterCharm, "사냥꾼의 부적",
         "실제 시간 " + std::to_string(cfg::kHunterCharmSeconds / 60) + "분 동안 바탕화면 처치 경험치 +" +
             pct(cfg::kHunterCharmExpMul - 1.f) + "(직접·스킬 수동만, 자동 제외). 사면 시간이 이어 붙습니다.",
         -1},
    };
    const int count = static_cast<int>(sizeof(items) / sizeof(items[0]));
    const char* const icons[] = {"shop_icon_egg",          "shop_icon_potion_small", "shop_icon_potion_large",
                                 "shop_icon_potion_fury",  "shop_icon_potion_guard", "shop_icon_potion_swift",
                                 "shop_icon_charm"};
    // 2026-11-24 Codex 상점 그림(assets/ui/default/shop_*). 그림이 없으면 예전처럼 도형으로 그린다.
    // 배치는 Codex 조립 미리보기(assets/references/ui/shop-2026-11-24/shop_preview.png)를 따른다:
    // 위쪽 저울 장식 아래에 제목 띠(64~106), 안내 한 줄, 품목 줄은 147부터 66 간격.
    const bool art = sprites_ && sprites_->ui(skin_, "shop_panel").valid();
    const float rowTop = art ? 147.f : 84.f;
    const float rowStep = 66.f, rowH = 58.f;
    const float eggH = s.eggs > 0 ? 50.f : 0.f;
    const float winH = rowTop + rowStep * static_cast<float>(count) + eggH + 84.f;
    RectF r(width_ * 0.5f - 360.f, height_ * 0.5f - winH * 0.5f, 720.f, winH);
    if (art) {
        markRegion(r);
        piece(g, "shop_panel", r, 244.f / 255.f);
    } else {
        r = modalPanel(g, r, 244);
    }
    const auto clip = g.Save();
    g.SetClip(RectF(r.X - 4.f, r.Y - 40.f, r.Width + 8.f, r.Height + 44.f), CombineModeIntersect);
    const std::string creditText = std::to_string(game.credits());
    if (art) {
        RectF hb(r.X + 28.f, r.Y + 64.f, r.Width - 56.f, 42.f);
        RectF hc = hb;
        if (!piece(g, "shop_header", hb, 1.f, &hc)) hc = hb;
        text(g, "상점", hc.X + 8.f, hb.Y + 9.f, 20.f, kText, 0, true);
        text(g, creditText, hc.GetRight() - 8.f, hb.Y + 11.f, 17.f, 0xFFFFD45A, 2, true);
        const float tw = 11.f * static_cast<float>(creditText.size()) + 14.f;
        piece(g, "icon_credit", RectF(hc.GetRight() - 8.f - tw - 22.f, hb.Y + 10.f, 22.f, 22.f), 1.f);
    } else {
        text(g, "상점", r.X + 24.f, r.Y + 18.f, 22.f, kText, 0, true);
        text(g, "크레딧 " + creditText, r.GetRight() - 24.f, r.Y + 22.f, 18.f, 0xFFFFD45A, 2, true);
    }
    const long long charm = game.hunterCharmLeft();
    text(g, charm > 0 ? "사냥꾼의 부적 " + std::to_string((charm + 59) / 60) + "분 남음"
                      : std::string("물약은 탑 안에서만 마십니다. 마시는 데 1초, 그동안 느려집니다."),
         r.X + 32.f, r.Y + (art ? 116.f : 54.f), 13.f, charm > 0 ? kExpC : kSub);

    float y = r.Y + rowTop;
    for (int idx = 0; idx < count; ++idx) {
        const Item& it = items[idx];
        RectF row(r.X + 20.f, y, r.Width - 40.f, rowH);
        const bool hover = row.Contains(PointF(ctx.mouseX, ctx.mouseY));
        const bool rowArt = art && piece(g, hover ? "shop_row_hover" : "shop_row", row, 1.f);
        if (!rowArt) {
            fillRound(g, row, 10.f, Color(215, 32, 34, 46));
            strokeRound(g, row, 10.f, Color(120, 80, 88, 120), 1.f);
        }
        // 왼쪽 아이콘 받침(줄 그림의 왼쪽 정사각형) 안에 아이콘
        const bool iconArt = piece(g, icons[idx], RectF(row.X + 9.f, row.Y + 9.f, rowH - 18.f, rowH - 18.f), 1.f);
        const float tx = row.X + (iconArt || rowArt ? 66.f : 16.f);
        text(g, it.name, tx, row.Y + 6.f, 15.f, kText, 0, true);
        if (it.have >= 0) text(g, "보유 " + std::to_string(it.have), tx + 140.f, row.Y + 8.f, 12.f, kSub);
        const std::string price = std::to_string(game.shopPrice(it.id));
        const bool coin = piece(g, "icon_credit", RectF(tx + 220.f, row.Y + 7.f, 16.f, 16.f), 1.f);
        text(g, coin ? price : price + " 크레딧", tx + (coin ? 240.f : 220.f), row.Y + 6.f, 14.f, 0xFFFFD45A, 0, true);
        paragraph(g, it.desc, RectF(tx, row.Y + 29.f, row.GetRight() - 170.f - tx, 26.f), 11.f, kSub);
        const char* why = game.shopBlockedReason(it.id);
        const bool enabled = why == nullptr;
        RectF b(row.GetRight() - 158.f, row.Y + 11.f, 140.f, 34.f);
        const bool bHover = enabled && b.Contains(PointF(ctx.mouseX, ctx.mouseY));
        if (art && piece(g, !enabled ? "shop_buy_off" : bHover ? "shop_buy_hover" : "shop_buy", b, 1.f)) {
            text(g, "사기", b.X + b.Width * 0.5f, b.Y + 7.f, 15.f, enabled ? 0xFF2A1640 : 0xFF6A6A72, 1, true);
            UiButton ub;
            ub.rect = b;
            ub.action = UiAction::BuyItem;
            ub.arg = static_cast<int>(it.id);
            ub.enabled = enabled;
            out.push_back(ub);
            markRegion(b);
        } else {
            button(g, out, ctx, b, "사기", UiAction::BuyItem, static_cast<int>(it.id), enabled);
        }
        if (why) text(g, why, b.X + b.Width * 0.5f, b.GetBottom() + 1.f, 10.f, kWarnC, 1);
        y += rowStep;
    }

    // 보상으로 받은 알(칸이 없어 남겨 둔 것)
    if (s.eggs > 0) {
        const bool can = !game.stableFull();
        piece(g, "shop_icon_egg", RectF(r.X + 28.f, y + 4.f, 36.f, 36.f), 1.f);
        text(g, "부화하지 않은 알 " + std::to_string(s.eggs) + "개", r.X + 72.f, y + 12.f, 15.f, kText, 0, true);
        button(g, out, ctx, RectF(r.X + 280.f, y + 2.f, 150.f, 40.f), "알 부화", UiAction::HatchEgg, 0, can);
        if (!can) text(g, "빈 칸이 없습니다", r.X + 444.f, y + 14.f, 12.f, kWarnC);
    }

    paragraph(g, "크레딧은 바탕화면에서 적을 쓰러뜨리거나 탑의 층을 처음 돌파하면 얻습니다. 부활·사망 무효는 팔지 않습니다.",
              RectF(r.X + 32.f, r.GetBottom() - 70.f, r.Width - 230.f, 36.f), 12.f, 0xFF9AA0B4);
    button(g, out, ctx, RectF(r.GetRight() - 170.f, r.GetBottom() - 70.f, 130.f, 38.f), "닫기", UiAction::CloseShop);
    g.Restore(clip);
}

// 탑 전투 중 물약 버튼(마우스는 키보드 조작과 무관하게 항상 받는다).
void Renderer::drawTowerPotions(Graphics& g, const Game& game, const RenderContext& ctx, std::vector<UiButton>& out) {
    RectF a(game.arena().x, game.arena().y, game.arena().w, game.arena().h);
    const DragonActor& d = game.world().dragon();
    const bool drinking = game.drinkLeft() > 0.f;
    const float bw = 118.f, bh = 34.f;
    float x = a.X + 16.f;
    const float y = a.GetBottom() + 10.f;
    static const char* const kIcons[kPotionKinds] = {"shop_icon_potion_small", "shop_icon_potion_large",
                                                     "shop_icon_potion_fury", "shop_icon_potion_guard",
                                                     "shop_icon_potion_swift"};
    for (int k = 0; k < kPotionKinds; ++k) {
        const PotionKind pk = static_cast<PotionKind>(k);
        const int n = game.carried(pk);
        if (n <= 0) continue;  // 가지고 들어오지 않은 종류는 버튼을 만들지 않는다
        // 상점 아이콘이 있으면 버튼 왼쪽에 붙인다(그림이 없으면 글자 버튼만)
        if (piece(g, kIcons[k], RectF(x, y, bh, bh), drinking ? 0.5f : 1.f)) x += bh + 2.f;
        button(g, out, ctx, RectF(x, y, bw, bh), std::string(potionName(pk)) + " x" + std::to_string(n),
               UiAction::DrinkPotion, k, !drinking);
        x += bw + 8.f;
    }
    if (drinking) {
        bar(g, RectF(x + 4.f, y + 10.f, 120.f, 14.f), 1.f - game.drinkLeft() / cfg::kPotionDrinkTime, 0xFF7CFFB0, "마시는 중");
        x += 132.f;
    }
    // 켜져 있는 물약 효과와 남은 초
    std::string buffs;
    if (d.furyTime > 0.f) buffs += "분노 " + fmtInt(d.furyTime) + "초  ";
    if (d.guardTime > 0.f) buffs += "수호 " + fmtInt(d.guardTime) + "초  ";
    if (d.swiftTime > 0.f) buffs += "신속 " + fmtInt(d.swiftTime) + "초";
    if (!buffs.empty()) text(g, buffs, x + 4.f, y + 8.f, 14.f, 0xFFFFD45A, 0, true, true);
}

// ---------------------------------------------------------------------------
// v1.4 스킬 관리창
// ---------------------------------------------------------------------------
// 위쪽에 장착 4칸, 아래에 그 종의 스킬 전부. 칸을 고르고 스킬을 누르면 그 칸에 들어간다.
// 패시브는 칸을 쓰지 않으므로 목록에서 "항상 적용"으로만 보여 준다.
void Renderer::drawSkills(Graphics& g, const Game& game, const Sprites& sprites,
                          const RenderContext& ctx, std::vector<UiButton>& out) {
    const DragonRecord& rec = game.dragonRecord();
    const SpeciesDef& sp = speciesDef(rec.species);
    const DragonActor& d = game.world().dragon();
    const int sel = game.selectedSlot();

    // 창 높이는 스킬 수에 맞춘다. 화면이 작으면 들어가는 만큼만 보여 주고 쪽으로 넘긴다.
    const int total = static_cast<int>(sp.skills.size());
    const float rowH = 48.f;
    const float headTop = 76.f;    // 제목·안내
    const float slotsH = 56.f + 44.f;  // 장착 칸 + 이름 줄
    const float listHeadH = 28.f;
    const float footerH = 66.f;
    const float chromeH = headTop + slotsH + listHeadH + footerH;
    float maxH = std::max(320.f, height_ - 400.f);
    float ph = std::min(chromeH + rowH * static_cast<float>(std::max(1, total)), maxH);
    int rowsPerPage = static_cast<int>((ph - chromeH) / rowH);
    if (rowsPerPage < 1) rowsPerPage = 1;
    const int pages = (total + rowsPerPage - 1) / rowsPerPage;
    const int page = std::clamp(game.skillPage(), 0, std::max(0, pages - 1));

    const float pw = std::min(760.f, std::max(560.f, width_ - 150.f));
    RectF r(width_ * 0.5f - pw * 0.5f, std::max(10.f, height_ * 0.5f - ph * 0.5f), pw, ph);
    r = modalPanel(g, r, 244);
    const auto contentClip = g.Save();
    g.SetClip(r, CombineModeIntersect);
    text(g, "스킬 관리", r.X + 24.f, r.Y + 18.f, 22.f, kText, 0, true);
    text(g, std::string(sp.name) + " Lv." + std::to_string(rec.level), r.GetRight() - 24.f, r.Y + 24.f, 14.f, kSub, 2);

    const char* why = game.switchBlockedReason();
    text(g, why ? why : "칸을 고른 뒤 아래 스킬을 누르면 그 칸에 들어갑니다. 레벨이 오를 때마다 하나씩 해제됩니다.",
         r.X + 24.f, r.Y + 48.f, 13.f, why ? kWarnC : kSub);
    const bool canEdit = game.canSwitchDragon();
    int hoveredSkill = -1;
    RectF hoveredIcon{};
    const PointF pointer(ctx.mouseX, ctx.mouseY);
    const auto offerTooltip = [&](int index, const RectF& icon) {
        if (index >= 0 && r.Contains(pointer) && icon.Contains(pointer)) {
            hoveredSkill = index;
            hoveredIcon = icon;
        }
    };

    // ---- 장착 4칸 ----
    float y = r.Y + headTop;
    const float box = 56.f;
    for (int slot = 0; slot < kSkillSlots; ++slot) {
        RectF b(r.X + 24.f + slot * (box + 14.f), y, box, box);
        int idx = game.skillSlots()[static_cast<size_t>(slot)];
        drawSkillBox(g, sprites, sp, d, idx, b, rec.level, std::to_string(slot + 1));
        offerTooltip(idx, b);
        if (slot == sel) strokeRound(g, b, 6.f, Color(255, 255, 220, 140), 2.5f);
        // 칸 전체가 "이 칸 고르기" 버튼이다(그림은 drawSkillBox가 이미 그렸다)
        out.push_back({b, UiAction::SelectSlot, slot, true});
        markRegion(b);
        // 이름과 비우기
        float tx = b.X;
        if (idx >= 0 && idx < static_cast<int>(sp.skills.size())) {
            text(g, sp.skills[static_cast<size_t>(idx)].name, tx + box * 0.5f, b.GetBottom() + 4.f, 11.f, kSub, 1);
        } else {
            text(g, "비어 있음", tx + box * 0.5f, b.GetBottom() + 4.f, 11.f, 0xFF7C8090, 1);
        }
    }
    {
        float bx = r.X + 24.f + kSkillSlots * (box + 14.f) + 6.f;
        int cur = game.skillSlots()[static_cast<size_t>(sel)];
        button(g, out, ctx, RectF(bx, y + 8.f, 110.f, 36.f), std::to_string(sel + 1) + "번 비우기",
               UiAction::ClearSlot, sel, canEdit && cur >= 0);
        text(g, "키 1~4가 이 칸입니다.", bx, y + 50.f, 11.f, kSub);
    }

    // ---- 스킬 목록 ----
    y = r.Y + headTop + slotsH;
    {
        std::string head = "이 드래곤의 스킬 " + std::to_string(total) + "개";
        if (pages > 1) head += "  (" + std::to_string(page + 1) + "/" + std::to_string(pages) + " 쪽)";
        text(g, head, r.X + 24.f, y, 14.f, kSub, 0, true);
        if (pages > 1) {
            button(g, out, ctx, RectF(r.GetRight() - 92.f, y - 6.f, 32.f, 24.f), "◀", UiAction::SkillPage,
                   page - 1, page > 0);
            button(g, out, ctx, RectF(r.GetRight() - 56.f, y - 6.f, 32.f, 24.f), "▶", UiAction::SkillPage,
                   page + 1, page < pages - 1);
        }
    }
    y += listHeadH;

    const int first = page * rowsPerPage;
    const int last = std::min(total, first + rowsPerPage);
    for (int i = first; i < last; ++i) {
        const SkillDef& s = sp.skills[static_cast<size_t>(i)];
        const bool unlocked = rec.level >= s.unlockLevel;
        const bool passive = skillIsPassive(s.kind);
        bool equipped = false;
        int inSlot = -1;
        for (int k = 0; k < kSkillSlots; ++k)
            if (game.skillSlots()[static_cast<size_t>(k)] == i) { equipped = true; inSlot = k; }

        RectF row(r.X + 24.f, y, r.Width - 48.f, rowH - 6.f);
        const float rx = row.GetRight();
        fillRound(g, row, 8.f, equipped ? Color(225, 42, 60, 96) : Color(200, 32, 34, 46));
        strokeRound(g, row, 8.f, equipped ? Color(255, 120, 180, 255) : Color(110, 80, 88, 120), equipped ? 2.f : 1.f);

        RectF icon(row.X + 7.f, row.Y + 5.f, 32.f, 32.f);
        drawSkillBox(g, sprites, sp, d, i, icon, rec.level, "");
        offerTooltip(i, icon);

        float tx = row.X + 48.f;
        // 이름 길이에 상관없이 겹치지 않도록, 오른쪽 글자는 버튼 왼쪽 끝에 맞춰 오른쪽 정렬한다.
        const float labelRight = rx - 136.f;
        uint32_t nameColor = unlocked ? kText : 0xFF8A8FA0;
        text(g, s.name, tx, row.Y + 5.f, 15.f, nameColor, 0, true);
        text(g, "Lv." + std::to_string(s.unlockLevel), labelRight, row.Y + 6.f, 13.f,
             unlocked ? 0xFFFFE9A8 : 0xFF8A8FA0, 2, true);
        if (passive) text(g, "패시브 · 항상 적용", labelRight, row.Y + 25.f, 12.f, 0xFF9CE8C0, 2, true);
        else if (s.ultimate) text(g, "궁극기 · 키 5", labelRight, row.Y + 25.f, 12.f, 0xFFA6FFF0, 2, true);
        else if (inSlot >= 0)
            text(g, std::to_string(inSlot + 1) + "번 칸", labelRight, row.Y + 25.f, 12.f, 0xFFBFD4FF, 2, true);

        std::string desc = s.desc;
        if (s.demonAbyssLedger) desc = "각인당 공격력 +5% · 최대 +30%";
        else if (passive && s.kind == SkillKind::PassiveStat) {
            // hp/atk/def/speed 는 비율, dodge/regen 은 더하기다(Species.cpp statsFor 참고).
            bool ratio = s.stat != StatKind::Dodge && s.stat != StatKind::Regen;
            std::string amount = ratio ? "+" + fmtPct(s.power)
                                 : s.stat == StatKind::Dodge ? "+" + fmtPct(s.power) + "p"
                                                             : "+" + fmtInt(s.power);
            desc += "  (" + std::string(statKindLabel(s.stat)) + " " + amount + ")";
        } else if (!passive) {
            desc += "  (재사용 " + fmtInt(s.cooldown) + "초)";
        }
        paragraph(g, desc, RectF(tx, row.Y + 24.f, std::max(1.f, labelRight - tx - 105.f), 16.f), 12.f, kSub);

        RectF btn(rx - 126.f, row.Y + 6.f, 116.f, 30.f);
        if (passive) {
            button(g, out, ctx, btn, unlocked ? "적용 중" : "잠김", UiAction::None, 0, false, unlocked);
        } else if (s.ultimate) {
            // 2026-11-20: 궁극기는 장착 칸에 넣지 않는다 — 상태창 전용 칸(키 5·클릭)에서 쓴다.
            button(g, out, ctx, btn, unlocked ? "전용 칸" : "Lv." + std::to_string(s.unlockLevel) + " 필요",
                   UiAction::None, 0, false, unlocked);
        } else if (!unlocked) {
            button(g, out, ctx, btn, "Lv." + std::to_string(s.unlockLevel) + " 필요", UiAction::None, 0, false);
        } else {
            button(g, out, ctx, btn, equipped ? (inSlot == sel ? "장착됨" : "이 칸으로") : std::to_string(sel + 1) + "번에 장착",
                   UiAction::EquipSkill, i, canEdit && inSlot != sel, equipped);
        }
        y += rowH;
    }
    if (total == 0) text(g, "이 드래곤에게는 아직 스킬이 없습니다.", r.X + 24.f, y, 13.f, 0xFF7C8090);

    button(g, out, ctx, RectF(r.GetRight() - 150.f, r.GetBottom() - 52.f, 130.f, 38.f), "닫기",
           UiAction::CloseSkills);
    g.Restore(contentClip);
    if (hoveredSkill >= 0) drawSkillTooltip(g, sp, d, hoveredSkill, rec.level, hoveredIcon);
}


void Renderer::drawCodex(Graphics& g, const Game& game, const RenderContext& ctx, std::vector<UiButton>& out) {
    const SaveData& s = game.save();
    RectF r(width_ * 0.5f - 330.f, height_ * 0.5f - 250.f, 660.f, 500.f);
    panel(g, r, 244);
    text(g, "기록·도감", r.X + 24.f, r.Y + 18.f, 22.f, kText, 0, true);
    float x = r.X + 24.f;
    float y = r.Y + 62.f;
    text(g, "탑 최고 도달 층: " + std::to_string(s.bestFloor) + " / " + std::to_string(game.towerFloorCount()) +
                "   ·   탑 정복 " + std::to_string(s.towerClears) + "회",
         x, y, 15.f, 0xFFFFE9A8, 0, true);
    y += 34.f;
    int total = speciesCount();
    int seenCount = 0;
    for (int i = 0; i < total; ++i)
        if (s.sawSpecies(static_cast<Species>(i))) ++seenCount;
    text(g, "드래곤 도감 (" + std::to_string(seenCount) + " / " + std::to_string(total) + ")", x, y, 14.f, kSub, 0, true);
    y += 24.f;
    // 종이 늘어날 수 있으므로 한 줄에 4개씩 줄바꿈한다.
    const int perRow = 4;
    for (int i = 0; i < total; ++i) {
        const SpeciesDef& sp = speciesDef(static_cast<Species>(i));
        bool seen = s.sawSpecies(sp.id);
        float bx = x + (i % perRow) * 150.f;
        float by = y + (i / perRow) * 22.f;
        fillCircle(g, bx + 8.f, by + 9.f, 7.f, seen ? col(sp.color) : Color(255, 70, 72, 80));
        text(g, seen ? sp.name : std::string("???"), bx + 22.f, by, 13.f, seen ? kText : 0xFF7C8090);
    }
    y += ((total + perRow - 1) / perRow) * 22.f + 10.f;
    text(g, "만난 적", x, y, 14.f, kSub, 0, true);
    y += 24.f;
    {
        int et = enemyCount();
        for (int i = 0; i < et; ++i) {
            EnemyKind k = static_cast<EnemyKind>(i);
            const EnemyDef& d = enemyDef(k);
            bool seen = s.sawEnemy(k);
            float bx = x + (i % perRow) * 150.f;
            float by = y + (i / perRow) * 22.f;
            fillCircle(g, bx + 8.f, by + 9.f, 7.f, seen ? col(d.color) : Color(255, 70, 72, 80));
            std::string label = seen ? d.name + (d.role == EnemyRole::Boss ? " (보스)" : "") : std::string("???");
            text(g, label, bx + 22.f, by, 13.f, seen ? kText : 0xFF7C8090);
        }
        y += ((et + perRow - 1) / perRow) * 22.f + 12.f;
    }
    text(g, "쓰러진 드래곤 (" + std::to_string(s.graves.size()) + ")", x, y, 14.f, kSub, 0, true);
    y += 24.f;
    if (s.graves.empty()) {
        text(g, "아직 없습니다.", x, y, 13.f, 0xFF7C8090);
    } else {
        // 도감 줄 수에 따라 남는 높이만큼만 보여 준다(종이 늘어나도 패널을 넘지 않게).
        int room = static_cast<int>((r.GetBottom() - 74.f - y) / 22.f);
        int limit = std::clamp(room, 1, 8);
        int shown = 0;
        for (auto it = s.graves.rbegin(); it != s.graves.rend() && shown < limit; ++it, ++shown) {
            const SpeciesDef& sp = speciesDef(it->species);
            std::string line = std::string(sp.name) + " #" + std::to_string(it->id) + "  ·  Lv." +
                               std::to_string(it->level) + "  ·  " + placeLabel(it->place);
            fillCircle(g, x + 6.f, y + 9.f, 5.f, col(sp.color, 0.8f));
            text(g, line, x + 18.f, y, 13.f, kText);
            y += 22.f;
        }
    }
    button(g, out, ctx, RectF(r.GetRight() - 24.f - 160.f, r.GetBottom() - 62.f, 160.f, 42.f), "닫기", UiAction::CloseModal);
}

// ---------------------------------------------------------------------------
// 설정 버튼
// ---------------------------------------------------------------------------

}  // namespace dt::win
