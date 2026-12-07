#include "ReforgeArt.h"
#include "core/SteelEmberSweep.h"
#include "core/DemonRiftLash.h"
#include "core/DemonBlackwind.h"
#include <cstdio>
#include <cstring>
#include "Sprites.h"
#include "HeatBladeAtlases.h"
#include "DemonAura.h"
#include "DemonBackdraftAtlas.h"
#include "DemonRecallArt.h"
#include "DemonTwinShearArt.h"
#include "DemonSpireArt.h"
#include "DemonRedLawArt.h"
#include "DemonSkyRiftArt.h"
#include "DemonBloodsealArt.h"
#include "core/CarpetBombardment.h"
#include "core/FurnaceGate.h"
#include "core/SteelShatterburst.h"
#include "core/SteelWingGust.h"
#include "core/MoltenDepositArt.h"

#include "core/World.h"

#include <algorithm>
#include <array>
#include <fstream>

namespace dt::win {

namespace {
// assets/README.md의 파일 목록과 같아야 한다(기존 정지 이미지).
const char* kSpriteKeys[] = {
    "dragon_fire", "dragon_earth", "dragon_wind", "dragon_water",
    "enemy_imp",   "boss_guardian", "button_settings",
};

std::unique_ptr<Gdiplus::Bitmap> loadPng(const std::filesystem::path& p, bool detach = false) {
    using namespace Gdiplus;
    std::error_code ec;
    if (!std::filesystem::exists(p, ec)) return nullptr;
    std::unique_ptr<Gdiplus::Bitmap> bmp(Gdiplus::Bitmap::FromFile(p.wstring().c_str(), FALSE));
    if (!bmp || bmp->GetLastStatus() != Ok || bmp->GetWidth() == 0 || bmp->GetHeight() == 0) return nullptr;
    if (!detach) return bmp;

    auto copy = std::make_unique<Bitmap>(bmp->GetWidth(), bmp->GetHeight(), PixelFormat32bppPARGB);
    Graphics graphics(copy.get());
    graphics.SetCompositingMode(CompositingModeSourceCopy);
    const Rect rect(0, 0, static_cast<INT>(bmp->GetWidth()), static_cast<INT>(bmp->GetHeight()));
    if (graphics.DrawImage(bmp.get(), rect, 0, 0, rect.Width, rect.Height, UnitPixel) != Ok) return nullptr;
    return copy;
}

// Bake the ink-violet grade when Shadow effects are loaded, not on every draw.
bool gradeShadowFx(Gdiplus::Bitmap& bmp) {
    using namespace Gdiplus;
    Rect rect(0,0,static_cast<INT>(bmp.GetWidth()),static_cast<INT>(bmp.GetHeight()));
    BitmapData pixels{};
    if(bmp.LockBits(&rect,ImageLockModeRead|ImageLockModeWrite,PixelFormat32bppARGB,&pixels)!=Ok)
        return false;
    // Preserve the painted translucency: neutral soot receives violet light only in exposed folds.
    for(int y=0;y<rect.Height;++y) {
        auto* row=static_cast<BYTE*>(pixels.Scan0)+static_cast<ptrdiff_t>(y)*pixels.Stride;
        for(int x=0;x<rect.Width;++x) {
            auto* px=row+x*4;
            if(!px[3]) continue;
            const int v=(54*px[2]+183*px[1]+19*px[0]+128)/256;
            const float t=std::clamp((v-80.f)/119.f,0.f,1.f);
            const float light=t*t*(3.f-2.f*t);
            const float soot=8.f+35.f*(v/255.f);
            px[2]=static_cast<BYTE>(soot+114.f*light);
            px[1]=static_cast<BYTE>(soot+31.f*light);
            px[0]=static_cast<BYTE>(soot+173.f*light);
        }
    }
    return bmp.UnlockBits(&pixels)==Ok;
}

struct FxPass {
    Sheet sheet;
    int frame, x, y;
    float opacity = 1.f;
};

// Prepare only on asset load/reload. Never combine atlas cells on a presented frame.
std::optional<PreparedFxFrame> prepareFxFrame(int width, int height, const FxPass* passes, size_t count) {
    using namespace Gdiplus;
    Bitmap baked(width, height, PixelFormat32bppPARGB);
    if (baked.GetLastStatus() != Ok) return std::nullopt;
    {
        Graphics canvas(&baked);
        if (canvas.Clear(Color(0,0,0,0)) != Ok) return std::nullopt;
        canvas.SetInterpolationMode(InterpolationModeNearestNeighbor);
        for (size_t i = 0; i < count; ++i) {
            const FxPass& pass = passes[i];
            const Sheet& src = pass.sheet;
            if (!src.bmp) return std::nullopt;
            if (pass.frame < 0 || pass.frame >= src.frames || pass.opacity < .005f) continue;
            const Rect dst(pass.x,pass.y,src.frameW,src.frameH);
            const int x = src.frameW*(pass.frame % src.columns);
            const int y = src.frameH*(pass.frame / src.columns);
            ImageAttributes blend;
            const bool faded = pass.opacity < 1.f;
            if (faded) {
                ColorMatrix mat = {{{1,0,0,0,0}, {0,1,0,0,0}, {0,0,1,0,0},
                                    {0,0,0,pass.opacity,0}, {0,0,0,0,1}}};
                blend.SetColorMatrix(&mat);
            }
            if (canvas.DrawImage(src.bmp,dst,x,y,src.frameW,src.frameH,UnitPixel,faded ? &blend : nullptr) != Ok)
                return std::nullopt;
        }
    }
    const Rect area(0,0,width,height);
    BitmapData data{};
    if (baked.LockBits(&area,ImageLockModeRead,PixelFormat32bppPARGB,&data) != Ok) return std::nullopt;
    int minX=width, minY=height, maxX=-1, maxY=-1;
    for (int y = 0; y < height; ++y) {
        const auto* row = static_cast<const BYTE*>(data.Scan0) + static_cast<ptrdiff_t>(y)*data.Stride;
        for (int x = 0; x < width; ++x) {
            if (row[4*x+3] == 0) continue;
            minX = std::min(minX,x); maxX = std::max(maxX,x);
            minY = std::min(minY,y); maxY = y;
        }
    }
    if (baked.UnlockBits(&data) != Ok) return std::nullopt;
    if (maxY < 0) return PreparedFxFrame{};
    minX = std::max(0,minX-2); minY = std::max(0,minY-2);
    maxX = std::min(width-1,maxX+2); maxY = std::min(height-1,maxY+2);
    const int w = maxX-minX+1, h = maxY-minY+1;
    std::unique_ptr<Bitmap> tile(baked.Clone(Rect(minX,minY,w,h),PixelFormat32bppPARGB));
    if (!tile || tile->GetLastStatus() != Ok) return std::nullopt;
    return PreparedFxFrame{std::move(tile),minX,minY,w,h};
}

template <typename Opacity>
bool maskBreathAtlas(Gdiplus::Bitmap& atlas, Opacity opacity) {
    using namespace Gdiplus;
    constexpr int frameW = 1024;
    const Rect area(0, 0, static_cast<int>(atlas.GetWidth()), static_cast<int>(atlas.GetHeight()));
    BitmapData pixels{};
    if (atlas.LockBits(&area, ImageLockModeRead | ImageLockModeWrite, PixelFormat32bppARGB, &pixels) != Ok)
        return false;
    for (int y = 0; y < area.Height; ++y) {
        auto* row = static_cast<BYTE*>(pixels.Scan0) + y * pixels.Stride;
        for (int x = 0; x < area.Width; ++x) {
            BYTE& alpha = row[x * 4 + 3];
            alpha = static_cast<BYTE>(alpha * opacity(x / frameW, x % frameW));
        }
    }
    return atlas.UnlockBits(&pixels) == Ok;
}

float smoothRamp(float t) {
    t = std::clamp(t, 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

std::unique_ptr<Gdiplus::Bitmap> makeEndRibbons(Gdiplus::Bitmap& ribbons) {
    using namespace Gdiplus;
    auto end = std::unique_ptr<Bitmap>(ribbons.Clone(Rect(0, 0, 4096, 512), PixelFormat32bppARGB));
    if (!end || end->GetLastStatus() != Ok || !maskBreathAtlas(*end, [](int frame, int x) {
            constexpr int maskStart[] = {24, 165, 390, 650};
            return smoothRamp((x - maskStart[frame]) / 72.f);
        })) return nullptr;
    return end;
}

std::unique_ptr<Gdiplus::Bitmap> makeUmbralStart(Gdiplus::Bitmap& loop) {
    using namespace Gdiplus;
    constexpr int width = 1024, height = 512;
    auto start = std::make_unique<Bitmap>(4 * width, height, PixelFormat32bppARGB);
    {
        Graphics canvas(start.get());
        canvas.SetCompositingMode(CompositingModeSourceCopy);
        canvas.SetInterpolationMode(InterpolationModeNearestNeighbor);
        for (int i = 0; i < 4; ++i) {
            const int phase = (i + 5) % 8;
            if (canvas.DrawImage(&loop, Rect(i * width, 0, width, height),
                                 (phase % 4) * width, (phase / 4) * height, width, height, UnitPixel) != Ok)
                return nullptr;
        }
    }
    if (!maskBreathAtlas(*start, [](int frame, int x) {
            constexpr int edge[] = {105, 350, 690, 1000};
            return 1.f - smoothRamp((x - (edge[frame] - 42)) / 42.f);
        })) return nullptr;
    return start;
}
// 숨결 그림 key 하나의 층들을 원본 크기 그대로(1:1) 겹친다. 투명도는 예전 drawBreath 와 같다.
// 1:1 정수 좌표라 GDI+ 가 다시 샘플링하지 않는다 — 결과는 층을 각각 그려 겹친 것과 같다.
std::unique_ptr<Gdiplus::Bitmap> composeBreathFrame(const BreathLayers& pack, bool umbral, int key) {
    using namespace Gdiplus;
    constexpr int w = BreathSheets::kWidth, h = BreathSheets::kHeight;
    auto out = std::make_unique<Bitmap>(w, h, PixelFormat32bppPARGB);
    if (out->GetLastStatus() != Ok) return nullptr;
    Graphics g(out.get());
    g.SetCompositingMode(CompositingModeSourceCopy);
    g.Clear(Color(0, 0, 0, 0));
    g.SetCompositingMode(CompositingModeSourceOver);
    g.SetInterpolationMode(InterpolationModeNearestNeighbor);
    bool ok = true;
    const auto layer = [&](Bitmap* bitmap, int frames, int index, float alpha = 1.f) {
        if (!bitmap || alpha <= 0.f) return;
        const int columns = frames == 1 ? 1 : 4;
        const Rect dst(0, 0, w, h);
        const int sx = w * (index % columns), sy = h * (index / columns);
        Status st;
        if (alpha >= 1.f) {
            st = g.DrawImage(bitmap, dst, sx, sy, w, h, UnitPixel);
        } else {
            ColorMatrix cm = {{{1.f, 0.f, 0.f, 0.f, 0.f},
                               {0.f, 1.f, 0.f, 0.f, 0.f},
                               {0.f, 0.f, 1.f, 0.f, 0.f},
                               {0.f, 0.f, 0.f, alpha, 0.f},
                               {0.f, 0.f, 0.f, 0.f, 1.f}}};
            ImageAttributes ia;
            ia.SetColorMatrix(&cm, ColorMatrixFlagsDefault, ColorAdjustTypeBitmap);
            st = g.DrawImage(bitmap, dst, sx, sy, w, h, UnitPixel, &ia);
        }
        ok = ok && st == Ok;
    };
    if (key < 4) {
        constexpr float bonestormAlpha[] = {0.f, 0.12f, 0.45f, 0.96f};
        constexpr float umbralAlpha[] = {0.f, 0.08f, 0.43f, 0.96f};
        layer(pack.start.get(), 4, key);
        if (umbral) {
            layer(pack.startRibbons.get(), 4, key, umbralAlpha[key]);
            layer(pack.startOuter.get(), 4, key, umbralAlpha[key]);
        } else {
            layer(pack.ribbons.get(), 8, (key + 5) % 8, bonestormAlpha[key]);
            layer(pack.outer.get(), 8, (key + 5) % 8, bonestormAlpha[key]);
        }
    } else if (key < 12) {
        const int phase = key - 4;
        layer(pack.core.get(), 8, phase);
        layer(pack.ribbons.get(), 8, phase);
        layer(pack.outer.get(), 8, phase);
    } else {
        constexpr float alpha[] = {0.85f, 0.50f, 0.20f, 0.025f};
        const int index = key - 12;
        layer(pack.end.get(), 4, index);
        if (umbral) layer(pack.endRibbonFrames[index].get(), 1, 0);
        else layer(pack.endRibbons.get(), 4, index, alpha[index]);
        layer(pack.endOuter[index].get(), 1, 0);
    }
    return ok ? std::move(out) : nullptr;
}

// Keep only nontransparent rectangles in memory. Coordinates still refer to the original cell.
bool loadBreathOverlay(const std::filesystem::path& path, int count,
                       std::vector<BreathSheets::OverlayFrame>& out) {
    using namespace Gdiplus;
    constexpr int w = BreathSheets::kWidth, h = BreathSheets::kHeight;
    auto atlas = loadPng(path);
    const int rows = (count + 3) / 4;
    if (!atlas || atlas->GetWidth() != 4 * w || atlas->GetHeight() != rows * h) return false;
    const Rect area(0, 0, 4 * w, rows * h);
    BitmapData pixels{};
    if (atlas->LockBits(&area, ImageLockModeRead, PixelFormat32bppARGB, &pixels) != Ok) return false;
    std::vector<Rect> bounds(count);
    for (int i = 0; i < count; ++i) {
        const int sx = i % 4 * w, sy = i / 4 * h;
        int left = w, right = 0, top = h, bottom = 0;
        for (int y = 0; y < h; ++y) {
            const auto* row = static_cast<const BYTE*>(pixels.Scan0) + (sy + y) * pixels.Stride + sx * 4;
            for (int x = 0; x < w; ++x) {
                if (row[x * 4 + 3] == 0) continue;
                left = std::min(left, x);
                right = std::max(right, x + 1);
                top = std::min(top, y);
                bottom = std::max(bottom, y + 1);
            }
        }
        if (left < right) bounds[i] = Rect(left, top, right - left, bottom - top);
    }
    if (atlas->UnlockBits(&pixels) != Ok) return false;
    out.resize(count);
    for (int i = 0; i < count; ++i) {
        const Rect& rect = bounds[i];
        if (rect.Width == 0) continue;
        auto& cell = out[i];
        cell.x = rect.X;
        cell.y = rect.Y;
        cell.bitmap.reset(atlas->Clone(Rect(i % 4 * w + rect.X, i / 4 * h + rect.Y,
                                            rect.Width, rect.Height), PixelFormat32bppARGB));
        if (!cell.bitmap || cell.bitmap->GetLastStatus() != Ok) return false;
    }
    return true;
}

}  // namespace

void Sprites::loadPreviewDragon(const std::filesystem::path& dir, const SpeciesDef& def,
                                const EnemyDef* target) {
    images_.clear();
    sheets_.clear();
    preparedFx_.clear();
    breathSheets_.clear();
    ++generation_;
    warnings_.clear();
    detachFiles_ = true;
    if (auto bmp = loadPng(dir / "dragon.png", true)) images_["dragon_" + def.key] = std::move(bmp);
    loadSheetsFor(dir, def.anims, def.key, def.key);
    loadSheetsFor(dir / "awakened", def.anims, def.key + ":awakened", def.key + "/awakened");
    loadSkillSheets(dir, def, def.key);
    loadFxSheets(dir, def, def.key);
    loadBreathSheets(dir, def, def.key);
    if (target) {
        const auto targetDir = dir.parent_path().parent_path() / "enemies" / target->key;
        if (std::filesystem::exists(targetDir))
            loadSheetsFor(targetDir, target->anims, "enemy:" + target->key, target->key);
    }
    if (std::any_of(def.skills.begin(),def.skills.end(),[](const SkillDef& sk){ return sk.demonRiftbolt; })) {
        for (const char* key : {"goblin","ogre","lich","slime"}) {
            EnemyKind kind{};
            if (!enemyFromKey(key,kind) || (target && target->key==key)) continue;
            const auto& enemy=enemyDef(kind);
            const auto art=dir.parent_path().parent_path()/"enemies"/(enemy.artFrom.empty()?enemy.key:enemy.artFrom);
            if (std::filesystem::exists(art)) loadSheetsFor(art,enemy.anims,"enemy:"+enemy.key,enemy.key);
        }
    }
    detachFiles_ = false;
}

void Sprites::loadPreviewEnemy(const std::filesystem::path& dir, const EnemyDef& def) {
    images_.clear();
    sheets_.clear();
    preparedFx_.clear();
    breathSheets_.clear();
    ++generation_;
    warnings_.clear();
    detachFiles_ = true;
    loadSheetsFor(dir, def.anims, "enemy:" + def.key, def.key);
    detachFiles_ = false;
}

void Sprites::load(const std::filesystem::path& assetDir) {
    assetDir_ = assetDir;
    images_.clear();
    sheets_.clear();
    preparedFx_.clear();
    breathSheets_.clear();
    ++generation_;
    warnings_.clear();

    for (const char* key : kSpriteKeys) {
        if (auto bmp = loadPng(assetDir / (std::string(key) + ".png"))) images_[key] = std::move(bmp);
    }
    // 스킬 아이콘은 종이 늘어날 수 있으므로 등록된 종을 돌며 읽는다.
    for (int i = 0; i < speciesCount(); ++i) {
        const SpeciesDef& def = speciesDef(static_cast<Species>(i));
        for (int n = 1; n <= 3; ++n) {
            std::string key = "skill_" + def.key + "_" + std::to_string(n);
            if (auto bmp = loadPng(assetDir / (key + ".png"))) images_[key] = std::move(bmp);
        }
        // 종 폴더: 정지 이미지(dragon.png)와 상태별 시트
        std::filesystem::path dir = assetDir / "dragons" / def.key;
        std::error_code ec;
        if (!std::filesystem::is_directory(dir, ec)) continue;
        if (auto bmp = loadPng(dir / "dragon.png")) images_["dragon_" + def.key] = std::move(bmp);
        // v1.5 스킬 아이콘: 종 폴더의 icon_1.png ~ icon_N.png. 없으면 글자로 그린다.
        for (size_t n = 0; n < def.skills.size(); ++n) {
            std::string file = "icon_" + std::to_string(n + 1) + ".png";
            if (auto bmp = loadPng(dir / file))
                images_["skillicon_" + def.key + "_" + std::to_string(n + 1)] = std::move(bmp);
        }
        loadSheetsFor(dir, def.anims, def.key, "dragons/" + def.key);
        loadSheetsFor(dir / "awakened", def.anims, def.key + ":awakened", def.key + "/awakened");
        loadSkillSheets(dir, def, "dragons/" + def.key);  // v1.4 스킬 전용 모션
        loadFxSheets(dir, def, "dragons/" + def.key);     // v1.6 스킬 효과
        loadBreathSheets(dir, def, "dragons/" + def.key);
    }

    // UI 스킨 폴더 (v0.9)
    loadUiSkins(assetDir / "ui");

    // 적 폴더 (v0.4)
    for (int i = 0; i < enemyCount(); ++i) {
        const EnemyDef& def = enemyDef(static_cast<EnemyKind>(i));
        // v1.6: art_from= 을 적은 변종은 다른 적 폴더의 시트를 그대로 읽는다(그림 복사 없음).
        // 읽어 넣는 자리는 자기 키("enemy:<키>")이고, [anim.*] 설정은 자기 enemy.txt 의 것을 쓴다.
        const std::string artKey = def.artFrom.empty() ? def.key : def.artFrom;
        std::filesystem::path dir = assetDir / "enemies" / artKey;
        std::error_code ec;
        if (!std::filesystem::is_directory(dir, ec)) continue;
        loadSheetsFor(dir, def.anims, "enemy:" + def.key, "enemies/" + artKey);
        // T8(2026-11-25): shot 공격의 투사체 그림(있을 때만). 오른쪽으로 날아가는 가로 한 줄, 정사각 칸.
        if (def.attack.kind == EnemyAttackKind::Shot) {
            const AnimDef square{};
            // 변종(art_from)이라도 자기 폴더에 projectile.png 가 있으면 그것을 쓴다(정예 리치).
            const std::filesystem::path own = assetDir / "enemies" / def.key / "projectile.png";
            const bool hasOwn = std::filesystem::exists(own, ec);
            loadSheetFile(hasOwn ? own : dir / "projectile.png", square, "enemy:" + def.key + "/fx_projectile",
                          "enemies/" + (hasOwn ? def.key : artKey) + "/projectile.png");
        }
        // 2026-11-25 분열 연출(있을 때만): 본체 동작 split.png, 효과 fx_split.png·fx_split_land.png
        if (!def.splitKey.empty()) {
            const AnimDef square{};
            const std::string k = "enemy:" + def.key;
            loadSheetFile(dir / "split.png", square, k + "/skill_split", "enemies/" + artKey + "/split.png");
            loadSheetFile(dir / "fx_split.png", square, k + "/fx_split", "enemies/" + artKey + "/fx_split.png");
            loadSheetFile(dir / "fx_split_land.png", square, k + "/fx_split_land", "enemies/" + artKey + "/fx_split_land.png");
        }
    }
}

void Sprites::loadBreathSheets(const std::filesystem::path& dir, const SpeciesDef& def, const std::string& label) {
    for (const SkillDef& skill : def.skills) {
        if (skill.layeredBreath.empty()) continue;
        const std::string key = def.key + "/" + skill.layeredBreath;
        if (breathSheets_.count(key)) continue;
        const auto folder = dir / skill.layeredBreath;
        const bool umbral = skill.usesUmbralBreath();
        const auto read = [&](const char* name, unsigned columns, unsigned rows) -> std::unique_ptr<Gdiplus::Bitmap> {
            const bool shadow=def.key=="shadow";
            auto bmp = loadPng(folder / name, detachFiles_ || !umbral || shadow);
            if (bmp && bmp->GetWidth() == columns * 1024 && bmp->GetHeight() == rows * 512) {
                if(shadow && !gradeShadowFx(*bmp))
                    warnings_.push_back(label + "/" + name + ": could not apply Shadow ink grade");
                if (umbral || maskBreathAtlas(*bmp, [](int, int x) {
                        // Soften the far end, leaving only faint residual light beyond the core.
                        constexpr float oldTip = bonestorm::anchorX +
                            (bonestorm::coreTipX - bonestorm::anchorX) / bonestorm::reachScale;
                        return 1.f - 0.85f * smoothRamp((x - oldTip + 56.f) / 56.f);
                    })) return bmp;
            }
            warnings_.push_back(label + "/" + skill.layeredBreath + "/" + name +
                                ": missing or invalid breath atlas; using fallback");
            return nullptr;
        };
        BreathLayers bundle;
        bundle.start = read(umbral ? "umbral_vortex_L1_start.png" : "bonestorm_L1_start.png", 4, 1);
        bundle.core = read(umbral ? "umbral_vortex_L1_loop.png" : "bonestorm_L1_loop.png", 4, 2);
        bundle.end = read(umbral ? "umbral_vortex_L1_end.png" : "bonestorm_L1_end.png", 4, 1);
        bundle.ribbons = read(umbral ? "umbral_vortex_L2_helix_loop.png" : "bonestorm_L2_spiral_loop.png", 4, 2);
        bundle.outer = read(umbral ? "umbral_vortex_L3_shadow_currents_loop.png" : "bonestorm_L3_bones_loop.png", 4, 2);
        bool complete = bundle.start && bundle.core && bundle.end && bundle.ribbons && bundle.outer;
        for (size_t i = 0; i < bundle.endOuter.size(); ++i) {
            const std::string suffix = std::to_string(i + 1) + ".png";
            const std::string outer = (umbral ? "L3_shadow_currents_end_0" : "L3_end_tail_0") + suffix;
            bundle.endOuter[i] = read(outer.c_str(), 1, 1);
            complete = complete && bundle.endOuter[i] != nullptr;
            if (umbral) {
                bundle.endRibbonFrames[i] = read(("L2_end_tail_0" + suffix).c_str(), 1, 1);
                complete = complete && bundle.endRibbonFrames[i] != nullptr;
            }
        }
        if (!complete) continue;
        if (umbral) {
            bundle.startRibbons = makeUmbralStart(*bundle.ribbons);
            bundle.startOuter = makeUmbralStart(*bundle.outer);
            complete = bundle.startRibbons && bundle.startOuter;
        } else {
            bundle.endRibbons = makeEndRibbons(*bundle.ribbons);
            complete = bundle.endRibbons != nullptr;
        }
        if (!complete) {
            warnings_.push_back(label + "/" + skill.layeredBreath + ": could not prepare breath masks; using fallback");
            continue;
        }
        if (umbral) {
            const Sheet motion = skillSheet(def.key, skill.motion);
            if (!motion.bmp || motion.frames != 12 || motion.frameW != 256 || motion.frameH != 256) {
                warnings_.push_back(label + ": invalid Umbral breath body motion; using fallback");
                continue;
            }
        }
        // 층을 16장으로 합치고 원본 층은 여기서 버린다(그리는 쪽은 합친 것만 쓴다).
        BreathSheets sheets;
        for (int k = 0; k < BreathSheets::kFrames && complete; ++k) {
            auto full = composeBreathFrame(bundle, umbral, k);
            if (!full) { complete = false; break; }
            constexpr int width=BreathSheets::kWidth, height=BreathSheets::kHeight;
            // Store just the nontransparent part and its original canvas offset.
            const FxPass pass{Sheet{full.get(),1,width,height,1},0,0,0};
            auto cropped=prepareFxFrame(width,height,&pass,1);
            if (!cropped) { complete = false; break; }
            sheets.frames[static_cast<size_t>(k)]={std::move(cropped->bitmap),cropped->x,cropped->y};
        }
        if (!complete) {
            warnings_.push_back(label + "/" + skill.layeredBreath + ": could not compose breath frames; using fallback");
            continue;
        }
        if (skill.usesFurnaceBreath() &&
            (!loadBreathOverlay(folder / "l4/start.png", 12, sheets.overlay[0]) ||
             !loadBreathOverlay(folder / "l4/loop.png", 60, sheets.overlay[1]) ||
             !loadBreathOverlay(folder / "l4/end.png", 12, sheets.overlay[2]))) {
            warnings_.push_back(label + "/" + skill.layeredBreath + ": missing or invalid L4 atlas");
            continue;
        }
        breathSheets_.emplace(key, std::move(sheets));
    }
}

const PreparedFxTrack* Sprites::fxTrack(const std::string& key) const {
    const auto it = preparedFx_.find(key);
    return it == preparedFx_.end() ? nullptr : &it->second;
}

Sheet Sprites::breathBody(const SpeciesDef& species, const SkillDef& skill) const {
    if (skill.usesFurnaceBreath() || !breathSheets(species.key, skill.layeredBreath)) return {};
    if (skill.usesUmbralBreath()) return skillSheet(species.key, skill.motion);
    const Sheet attack = sheet(species.key, AnimState::Attack);
    if (attack.frames < 4) return {};
    return attack;
}

const BreathSheets* Sprites::breathSheets(const std::string& speciesKey, const std::string& package) const {
    const auto it = breathSheets_.find(speciesKey + "/" + package);
    return it == breathSheets_.end() ? nullptr : &it->second;
}

bool Sprites::loadSheetFile(const std::filesystem::path& file, const AnimDef& anim, const std::string& key,
                            const std::string& label) {
    const bool shadowFx=key.rfind("shadow/fx_",0)==0;
    // Enemy body cells are reused by many simultaneous actors. Keep them in the same
    // premultiplied format as the frame cache so a cold pose never converts a PNG atlas.
    const bool enemyArt=key.rfind("enemy:",0)==0;
    auto bmp = loadPng(file, detachFiles_ || shadowFx || enemyArt);
    if (!bmp) {
        std::error_code ec;
        if (detachFiles_ && std::filesystem::exists(file, ec))
            warnings_.push_back(label + ": PNG를 읽을 수 없습니다");
        return false;
    }

    int w = static_cast<int>(bmp->GetWidth());
    int h = static_cast<int>(bmp->GetHeight());
    int frameW = anim.frameW;
    if (frameW <= 0) frameW = h;  // frame_w가 없으면 정사각형 칸으로 본다
    if (frameW > w) {
        if (detachFiles_) warnings_.push_back(label + ": 설정한 칸 너비보다 PNG가 좁아 한 칸으로 읽습니다");
        frameW = w;
    }
    if (frameW <= 0 || w % frameW != 0) {
        warnings_.push_back(label + ": 너비 " + std::to_string(w) + "가 칸 너비 " + std::to_string(frameW) +
                            "로 나누어떨어지지 않습니다");
        return false;
    }
    if(shadowFx && !gradeShadowFx(*bmp))
        warnings_.push_back(label + ": could not apply Shadow ink grade");
    SheetData s;
    s.frames = w / frameW;
    s.frameW = frameW;
    s.frameH = h;
    s.bmp = std::move(bmp);
    sheets_[key] = std::move(s);
    return true;
}

void Sprites::loadSheetsFor(const std::filesystem::path& dir, const AnimDef* anims, const std::string& prefix,
                            const std::string& label) {
    for (int i = 0; i < kAnimStateCount; ++i) {
        AnimState st = static_cast<AnimState>(i);
        std::string name = animStateName(st);
        const std::string key = prefix + "/" + name;
        if (!loadSheetFile(dir / (name + ".png"), anims[i], key, label + "/" + name + ".png") ||
            prefix.compare(0, 6, "enemy:") != 0) continue;
        auto& sheet = sheets_.at(key);
        const int width = sheet.frames * sheet.frameW;
        Gdiplus::Rect rect(0, 0, width, sheet.frameH);
        Gdiplus::BitmapData pixels{};
        std::vector<float> heights(sheet.frames, 1.f);
        if (sheet.bmp->LockBits(&rect, Gdiplus::ImageLockModeRead, PixelFormat32bppPARGB, &pixels) != Gdiplus::Ok)
            continue;
        for (int frame = 0; frame < sheet.frames; ++frame) {
            const auto hasInk = [&](int y) {
                const auto* row = static_cast<const BYTE*>(pixels.Scan0) + y * pixels.Stride;
                for (int x = frame * sheet.frameW; x < (frame + 1) * sheet.frameW; ++x)
                    if (row[4 * x + 3] >= 16) return true;
                return false;
            };
            int top = 0, bottom = sheet.frameH - 1;
            while (top <= bottom && !hasInk(top)) ++top;
            while (bottom > top && !hasInk(bottom)) --bottom;
            if (top <= bottom) heights[frame] = static_cast<float>(bottom - top + 1) / sheet.frameH;
        }
        sheet.bmp->UnlockBits(&pixels);
        sheet.visibleHeight = std::move(heights);
    }
}

// v1.4: 스킬마다 motion= 으로 적어 둔 이름의 시트를 읽는다. 같은 이름을 여러 스킬이
// 함께 써도 되고(한 번만 읽는다), 파일이 없으면 조용히 넘어가 공용 attack 으로 그려진다.
void Sprites::loadSkillSheets(const std::filesystem::path& dir, const SpeciesDef& def, const std::string& label) {
    for (const SkillDef& sk : def.skills) {
        if (sk.motion.empty()) continue;
        std::string key = def.key + "/skill_" + sk.motion;
        if (sheets_.count(key) != 0) continue;  // 다른 스킬이 이미 읽었다
        std::string file = "skill_" + sk.motion + ".png";
        loadSheetFile(dir / file, sk.motionAnim, key, label + "/" + file);
    }
}

// v1.6: 스킬마다 fx= 로 적어 둔 이름의 효과 시트를 읽는다. 규칙은 skill_*.png 와 같다 —
// 같은 이름을 여러 스킬이 함께 써도 한 번만 읽고, 파일이 없으면 조용히 넘어간다.
// 그러면 그리는 쪽이 예전처럼 도형으로 그려서 깨진 그림이 나오지 않는다.
const std::string& soulfireLayerKey(int variant, SoulfirePass pass) {
    static const auto keys = [] {
        std::array<std::array<std::string, 3>, kSoulfireFlameVariants> result;
        constexpr const char* layers[] = {"_ground", "_rear", "_front"};
        for (int i = 0; i < kSoulfireFlameVariants; ++i)
            for (int layer = 0; layer < 3; ++layer)
                result[i][layer] = std::string("soulfire_") + "abcdef"[i] + layers[layer];
        return result;
    }();
    return keys[variant][static_cast<int>(pass)];
}

void Sprites::loadFxSheets(const std::filesystem::path& dir, const SpeciesDef& def, const std::string& label) {
    if (std::any_of(def.skills.begin(),def.skills.end(),[](const SkillDef& s){return s.ancestralManifestation;})) {
        const auto loadAtlas=[&](const char* key,int frames,int cols) {
            const auto file=std::string("fx_")+key+".png";
            auto bmp=loadPng(dir/file,detachFiles_);
            if (!bmp || bmp->GetWidth()!=static_cast<unsigned>(192*cols) ||
                bmp->GetHeight()!=static_cast<unsigned>(144*((frames+cols-1)/cols))) {
                warnings_.push_back(label+"/"+file+": invalid manifestation atlas");
                return;
            }
            SheetData data;
            data.frames=frames;data.frameW=192;data.frameH=144;data.columns=cols;
            data.bmp=std::move(bmp);
            sheets_[def.key+"/fx_"+key]=std::move(data);
        };
        loadAtlas("manifestation_body",24,8);
        loadAtlas("manifestation_aura",67,10);
        loadAtlas("manifestation_vanish",97,10);
    }
    if (std::any_of(def.skills.begin(),def.skills.end(),[](const SkillDef& s){return s.soulShackles;})) {
        for (const std::string key: {"shackles_chain","shackles_pulse","shackles_veil"}) {
            const auto name="fx_"+key;
            loadSheetFile(dir/(name+".png"),AnimDef{16.f,false,key=="shackles_veil"?384:128,1.f},
                          def.key+"/"+name,label+"/"+name+".png");
        }
    }
    if (def.moltenDeposit) {
        auto image = loadPng(dir / moltenArt::file, detachFiles_);
        if (image && image->GetWidth() == moltenArt::width * moltenArt::columns &&
            image->GetHeight() == moltenArt::height * moltenArt::rows) {
            SheetData data;
            data.bmp = std::move(image);
            data.frames = moltenArt::frames;
            data.frameW = moltenArt::width;
            data.frameH = moltenArt::height;
            data.columns = moltenArt::columns;
            sheets_[def.key + "/fx_" + moltenArt::key] = std::move(data);
        } else {
            warnings_.push_back(label + "/" + moltenArt::file + ": invalid molten deposit atlas");
        }
    }
    if (def.key == "demon") {
        for (const char* key : {"body_cast", "caster", "rift", "lash", "hit"}) {
            const std::string name = std::string("rift_lash/") + key + ".png";
            auto image = loadPng(dir / name, detachFiles_);
            if (!image || image->GetWidth() != demonRift::cell * demonRift::columns ||
                image->GetHeight() != demonRift::cell * demonRift::rows) {
                warnings_.push_back(label + "/" + name + ": invalid Rift Lash atlas");
                continue;
            }
            SheetData data;
            data.bmp = std::move(image);
            data.frameW = data.frameH = demonRift::cell;
            data.frames = demonRift::frames;
            data.columns = demonRift::columns;
            sheets_[def.key + "/fx_demon_rift_" + key] = std::move(data);
        }
    }
    if (def.key == "demon" && std::any_of(def.skills.begin(), def.skills.end(),
            [](const SkillDef& sk) { return sk.demonBlackwind; })) {
        for (const auto& atlas : demonBlackwind::atlases) {
            const auto file = dir / "blackwind" / (std::string(atlas.key) + ".png");
            auto image = loadPng(file, detachFiles_);
            if (!image || image->GetWidth() != static_cast<unsigned>(atlas.width * demonBlackwind::columns) ||
                image->GetHeight() != static_cast<unsigned>(atlas.height * demonBlackwind::rows)) {
                warnings_.push_back(label + "/blackwind/" + atlas.key + ": atlas mismatch");
                continue;
            }
            SheetData data;
            data.bmp = std::move(image);
            data.frames = demonBlackwind::frames;
            data.columns = demonBlackwind::columns;
            data.frameW = atlas.width;
            data.frameH = atlas.height;
            sheets_[def.key + "/fx_blackwind_" + atlas.key] = std::move(data);
        }
    }
    if (def.key == "demon" && std::any_of(def.skills.begin(), def.skills.end(),
            [](const SkillDef& sk) { return sk.demonBloodseal; })) {
        using namespace bloodsealArt;
        constexpr char path[] = "bloodseal_floor.png";
        auto image = loadPng(dir / path, true);
        if (image && image->GetWidth() == floorWidth * floorColumns &&
            image->GetHeight() == floorHeight * (floorFrames / floorColumns)) {
            PreparedFxTrack track;
            track.reserve(floorFrames);
            const Sheet sheet{image.get(), floorFrames, floorWidth, floorHeight, floorColumns};
            for (int i = 0; i < floorFrames; ++i) {
                const FxPass pass{sheet, i, 0, 0};
                auto frame = prepareFxFrame(floorWidth, floorHeight, &pass, 1);
                if (!frame) break;
                track.push_back(std::move(*frame));
            }
            if (track.size() == floorFrames) preparedFx_[floorTrack] = std::move(track);
            else warnings_.push_back(label + "/" + path + ": could not prepare Bloodseal frames");
        } else {
            warnings_.push_back(label + "/" + path + ": Bloodseal atlas missing or malformed");
        }
    }
    if (def.key == "demon" && std::any_of(def.skills.begin(), def.skills.end(),
            [](const SkillDef& sk) { return sk.demonSkyRift; })) {
        for (const auto& asset : skyRiftArt::atlases) {
            const auto path=std::string("sky_rift_runic/")+asset.key+".png";
            auto image=loadPng(dir/path,true);
            if (!image || image->GetWidth()!=static_cast<unsigned>(asset.w*asset.columns) ||
                image->GetHeight()!=static_cast<unsigned>(asset.h*((asset.frames+asset.columns-1)/asset.columns))) {
                warnings_.push_back(label+"/"+path+": Sky Rift atlas missing or malformed");
                continue;
            }
            // Crop transparent atlas borders and premultiply once on asset load.
            PreparedFxTrack track;
            track.reserve(asset.frames);
            const Sheet sheet{image.get(),asset.frames,asset.w,asset.h,asset.columns};
            for (int i=0;i<asset.frames;++i) {
                const FxPass pass{sheet,i,0,0};
                auto f=prepareFxFrame(asset.w,asset.h,&pass,1);
                if (!f) break;
                if (f->bitmap) {
                    const Gdiplus::Rect rect(0,0,f->w,f->h);
                    Gdiplus::BitmapData data{};
                    if (f->bitmap->LockBits(&rect,Gdiplus::ImageLockModeRead,PixelFormat32bppPARGB,&data)==Gdiplus::Ok) {
                        f->pargb.resize(static_cast<std::size_t>(f->w)*f->h);
                        for (int y=0;y<f->h;++y)
                            std::memcpy(f->pargb.data()+static_cast<std::size_t>(y)*f->w,
                                static_cast<const BYTE*>(data.Scan0)+static_cast<std::ptrdiff_t>(y)*data.Stride,
                                static_cast<std::size_t>(f->w)*sizeof(std::uint32_t));
                        f->bitmap->UnlockBits(&data);
                    }
                }
                track.push_back(std::move(*f));
            }
            if (track.size()==static_cast<std::size_t>(asset.frames))
                preparedFx_[std::string("demon_sky_rift_")+asset.key]=std::move(track);
            else
                warnings_.push_back(label+"/"+path+": Sky Rift frame preparation failed");
        }
    }
    if (def.key == "demon" && std::any_of(def.skills.begin(), def.skills.end(),
            [](const SkillDef& sk) { return sk.demonAbyssLedger; })) {
        auto image = loadPng(dir / "red_law_v6" / "runestones.png", true);
        if (image && image->GetWidth() == 64u * abyss::cap && image->GetHeight() == 64u) {
            SheetData data;
            data.bmp = std::move(image);
            data.frameW = data.frameH = 64;
            data.frames = data.columns = abyss::cap;
            sheets_[def.key + "/fx_runestones"] = std::move(data);
        } else {
            warnings_.push_back(label + "/red_law_v6/runestones.png: rune atlas unavailable");
        }
    }
    if (def.key == "demon" && std::any_of(def.skills.begin(), def.skills.end(),
            [](const SkillDef& sk) { return sk.demonRedLaw; })) {
        std::array<std::unique_ptr<Gdiplus::Bitmap>, std::size(redLawArt::pages)> pages;
        for (std::size_t i = 0; i < pages.size(); ++i) {
            const auto relative = std::string("red_law_v6/") + redLawArt::pages[i] + ".png";
            pages[i] = loadPng(dir / relative, true);
            if (!pages[i]) warnings_.push_back(label + "/" + relative + ": Red Law atlas missing");
        }
        for (const bool front : {false, true}) {
            PreparedFxTrack track;
            track.reserve(88);
            for (const auto& cell : (front ? redLawArt::front : redLawArt::rear)) {
                PreparedFxFrame f{nullptr,cell.x,cell.y,cell.w,cell.h};
                if (cell.page >= 0 && pages[static_cast<std::size_t>(cell.page)]) {
                    const auto& page = pages[static_cast<std::size_t>(cell.page)];
                    const Gdiplus::Rect rect(cell.sx,cell.sy,cell.w,cell.h);
                    f.bitmap.reset(page->Clone(rect,PixelFormat32bppPARGB));
                    if (f.bitmap && f.bitmap->GetLastStatus() != Gdiplus::Ok) f.bitmap.reset();
                    if (f.bitmap) {
                        Gdiplus::BitmapData lock{};
                        const Gdiplus::Rect cellRect(0,0,cell.w,cell.h);
                        if (f.bitmap->LockBits(&cellRect,Gdiplus::ImageLockModeRead,PixelFormat32bppPARGB,&lock)==Gdiplus::Ok) {
                            f.pargb.resize(static_cast<std::size_t>(cell.w)*cell.h);
                            for (int y=0;y<cell.h;++y)
                                std::memcpy(f.pargb.data()+static_cast<std::size_t>(y)*cell.w,
                                    static_cast<const BYTE*>(lock.Scan0)+static_cast<std::ptrdiff_t>(y)*lock.Stride,
                                    static_cast<std::size_t>(cell.w)*sizeof(std::uint32_t));
                            f.bitmap->UnlockBits(&lock);
                        }
                    }
                }
                track.push_back(std::move(f));
            }
            preparedFx_[front ? "demon_red_law_front" : "demon_red_law_rear"] = std::move(track);
        }
    }
    if (def.key == "demon" && std::any_of(def.skills.begin(),def.skills.end(),
            [](const SkillDef& sk) { return sk.demonTwinShear; })) {
        for (const auto& a : twinShearArt::atlases) {
            const auto relative=std::string("twin_shear_v3/")+a.key+".png";
            auto image=loadPng(dir/relative,detachFiles_);
            const int rows=(a.frames+a.columns-1)/a.columns;
            if (!image || image->GetWidth()!=a.w*a.columns || image->GetHeight()!=a.h*rows) {
                warnings_.push_back(label+"/"+relative+": invalid Twin Shear atlas");
                continue;
            }
            PreparedFxTrack track;
            track.reserve(a.frames);
            const Sheet sheet{image.get(),a.frames,a.w,a.h,a.columns};
            for(int i=0;i<a.frames;++i) {
                const FxPass pass{sheet,i,0,0};
                auto frame=prepareFxFrame(a.w,a.h,&pass,1);
                if(!frame) break;
                track.push_back(std::move(*frame));
            }
            if(track.size()==static_cast<size_t>(a.frames))
                preparedFx_.emplace(std::string("demon_twin_shear_")+a.key,std::move(track));
            else warnings_.push_back(label+"/"+relative+": could not prepare Twin Shear frames");
        }
    }
    if (def.key == "demon" && std::any_of(def.skills.begin(), def.skills.end(),
            [](const SkillDef& sk) { return sk.demonRecall; })) {
        for (const auto& a : recallArt::atlases) {
            const auto relative = std::string("recall_v6/") + a.key + ".png";
            auto image = loadPng(dir / relative, detachFiles_);
            const int rows = (a.frames+a.cols-1)/a.cols;
            if (!image || image->GetWidth() != a.w*a.cols || image->GetHeight() != a.h*rows) {
                warnings_.push_back(label + "/" + relative + ": invalid Recall atlas");
                continue;
            }
            PreparedFxTrack track;
            track.reserve(a.frames);
            const Sheet sheet{image.get(), a.frames, a.w, a.h, a.cols};
            for (int i = 0; i < a.frames; ++i) {
                const FxPass pass{sheet,i,0,0};
                auto prepared = prepareFxFrame(a.w,a.h,&pass,1);
                if (!prepared) break;
                track.push_back(std::move(*prepared));
            }
            if (track.size() == static_cast<size_t>(a.frames))
                preparedFx_.emplace(std::string("demon_recall_")+a.key,std::move(track));
            else warnings_.push_back(label + "/" + relative + ": could not prepare Recall frames");
        }
    }
    if (def.key == "demon" && std::any_of(def.skills.begin(), def.skills.end(),
            [](const SkillDef& sk) { return sk.demonBackdraft; })) {
        using namespace backdraftAtlas;
        for (const char* layer : layers) {
            const auto relative = std::string("backdraft_pressure/") + layer + ".png";
            auto image = loadPng(dir / relative, detachFiles_);
            if (!image || image->GetWidth() != width * columns || image->GetHeight() != height * rows) {
                warnings_.push_back(label + "/" + relative + ": invalid Backdraft pressure atlas");
                continue;
            }
            SheetData sheet;
            sheet.bmp = std::move(image);
            sheet.frames = frames;
            sheet.frameW = width;
            sheet.frameH = height;
            sheet.columns = columns;
            sheets_[def.key + "/fx_backdraft_" + layer] = std::move(sheet);
        }

        std::array<Sheet, layers.size()> src{};
        for (size_t i = 0; i < src.size(); ++i)
            src[i] = fxSheet(def.key, std::string("backdraft_") + layers[i]);
        if (std::all_of(src.begin(), src.end(), [](const Sheet& sheet) { return sheet.bmp != nullptr; })) {
            PreparedFxTrack combined(frames), blended(blendTicks);
            bool ready = true;
            for (int f = 0; f < frames && ready; ++f) {
                const FxPass passes[]{{src[0],f,0,0},{src[1],f,0,0},{src[2],f,0,0}};
                auto composite = prepareFxFrame(width,height,passes,src.size());
                if (!composite) { ready = false; break; }
                combined[f] = std::move(*composite);
            }
            for (int t = 0; t < blendTicks && ready; ++t) {
                const Sample state = sample(static_cast<float>(t)/blendHz);
                if (state.fade < .005f || state.fade >= .995f) continue;
                // Bake the same two layer stacks in their original painter order. No
                // translucent full-size GDI+ draws are needed during the live overlap.
                std::array<FxPass, 2*layers.size()> passes{};
                for (size_t i = 0; i < src.size(); ++i) {
                    passes[i] = {src[i],state.current,0,0,1.f-state.fade};
                    passes[i+src.size()] = {src[i],state.next,0,0,state.fade};
                }
                auto composite = prepareFxFrame(width,height,passes.data(),passes.size());
                if (!composite) { ready = false; break; }
                blended[t] = std::move(*composite);
            }
            if (ready) {
                for (const char* layer : layers) sheets_.erase(def.key + "/fx_backdraft_" + layer);
                preparedFx_.emplace("demon_backdraft_combined", std::move(combined));
                preparedFx_.emplace("demon_backdraft_blended", std::move(blended));
            }
        }
    }
    if (def.key == "demon" && std::any_of(def.skills.begin(), def.skills.end(),
            [](const SkillDef& sk) { return sk.demonSpire; })) {
        for (size_t i=0;i<spireArt::assets.size();++i) {
            const char* asset=spireArt::assets[i];
            const auto relative=std::string("seal_spire_laser/")+asset+".png";
            auto image=loadPng(dir/relative,detachFiles_);
            if (!image) { warnings_.push_back(label+"/"+relative+": missing Seal Spire sprite"); continue; }
            const auto key=std::string("demon_spire_")+asset;
            const bool laser=i==7;
            const auto prepare=[&](int w,int h,float alpha) -> std::unique_ptr<Gdiplus::Bitmap> {
                using namespace Gdiplus;
                auto tile=std::make_unique<Bitmap>(w,h,PixelFormat32bppPARGB);
                if (tile->GetLastStatus()!=Ok) return {};
                Graphics canvas(tile.get());
                canvas.Clear(Color(0,0,0,0));
                canvas.SetInterpolationMode(InterpolationModeHighQualityBilinear);
                ImageAttributes attrs;
                attrs.SetWrapMode(WrapModeTileFlipXY);
                if (alpha<.999f) {
                    ColorMatrix mat={{{1,0,0,0,0},{0,1,0,0,0},{0,0,1,0,0},{0,0,0,alpha,0},{0,0,0,0,1}}};
                    attrs.SetColorMatrix(&mat);
                }
                if (canvas.DrawImage(image.get(),Rect(0,0,w,h),0,0,static_cast<int>(image->GetWidth()),
                                     static_cast<int>(image->GetHeight()),UnitPixel,&attrs)!=Ok) return {};
                return tile;
            };
            const auto& size=spireArt::mipSizes[i];
            if (auto mip=prepare(size[0],size[1],laser?.97f:1.f))
                images_[key+"_mip"]=std::move(mip);
            if (laser) {
                if (auto premultiplied=prepare(static_cast<int>(image->GetWidth()),
                                               static_cast<int>(image->GetHeight()),.97f))
                    image=std::move(premultiplied);
                else { warnings_.push_back(label+"/"+relative+": could not bake laser opacity"); }
            }
            images_[key]=std::move(image);
        }
    }
    if (def.demonAura) {
        const auto loadAura = [&](const char* file, const char* key, int width, int height, int frames) {
            auto image = loadPng(dir / file, detachFiles_);
            constexpr int columns = 4;
            if (!image || image->GetWidth() != static_cast<unsigned>(columns * width) ||
                image->GetHeight() != static_cast<unsigned>(frames / columns * height)) {
                warnings_.push_back(label + "/" + file + ": invalid approved aura atlas");
                return;
            }
            SheetData data;
            data.frames = frames;
            data.frameW = width;
            data.frameH = height;
            data.columns = columns;
            data.bmp = std::move(image);
            sheets_[def.key + "/fx_" + key] = std::move(data);
        };
        using namespace demonAura;
        loadAura("aura/miasma.png", "demon_miasma", miasmaWidth, miasmaHeight, miasmaFrames);
        constexpr const char* files[] = {"aura/lightning_a.png", "aura/lightning_b.png", "aura/lightning_c.png"};
        for (int i = 0; i < 3; ++i)
            loadAura(files[i], bolts[i], boltWidth, boltHeight, lifetime);
        if (std::filesystem::exists(dir / "fly.png")) {
            loadAura("flight/smoke.png", "demon_flight_smoke", 256, 128, 24);
            loadAura("flight/lightning.png", "demon_flight_lightning", 256, 128, 24);
        }
    }
    if (def.key == "steel_dragon") {
        if (std::any_of(def.skills.begin(), def.skills.end(), [](const SkillDef& sk) { return sk.steelReforge; })) {
            for (const auto& a : {reforgeArt::ring,reforgeArt::rear,reforgeArt::front,reforgeArt::weld}) {
                auto bitmap = loadPng(dir / "reforge" / (std::string(a.key)+".png"), true);
                if (!bitmap || bitmap->GetWidth()!=static_cast<unsigned>(a.w*a.cols) ||
                    bitmap->GetHeight()!=static_cast<unsigned>(a.h*((a.frames+a.cols-1)/a.cols))) {
                    warnings_.push_back(label + "/reforge/" + a.key + ": malformed atlas");
                    continue;
                }
                const Sheet source{bitmap.get(),a.frames,a.w,a.h,a.cols};
                PreparedFxTrack track;
                track.reserve(a.frames);
                for (int i=0;i<a.frames;++i) {
                    const FxPass pass{source,i,0,0};
                    auto tile=prepareFxFrame(a.w,a.h,&pass,1);
                    if (!tile) break;
                    track.push_back(std::move(*tile));
                }
                if (track.size()==static_cast<size_t>(a.frames)) preparedFx_[a.key]=std::move(track);
            }
        }
        if (std::any_of(def.skills.begin(), def.skills.end(), [](const SkillDef& sk) { return sk.steelWingGust; })) {
            for (const auto& a : {steelWingGust::cast, steelWingGust::front, steelWingGust::wake,
                                  steelWingGust::flames, steelWingGust::icon}) {
                auto bitmap = loadPng(dir / "wing_gust" / (std::string(a.key)+".png"), true);
                if (!bitmap || bitmap->GetWidth() != static_cast<unsigned>(a.w*a.cols) ||
                    bitmap->GetHeight() != static_cast<unsigned>(a.h*((a.frames+a.cols-1)/a.cols))) {
                    warnings_.push_back(label + "/wing_gust/" + a.key + ": malformed atlas");
                    continue;
                }
                SheetData data;
                data.bmp=std::move(bitmap); data.frames=a.frames; data.columns=a.cols;
                data.frameW=a.w; data.frameH=a.h;
                const Sheet source{data.bmp.get(),a.frames,a.w,a.h,a.cols};
                PreparedFxTrack track;
                for (int i=0;i<a.frames;++i) {
                    const FxPass pass{source,i,0,0};
                    auto tile=prepareFxFrame(a.w,a.h,&pass,1);
                    if (!tile) break;
                    track.push_back(std::move(*tile));
                }
                if (track.size()==static_cast<size_t>(a.frames)) preparedFx_[a.key]=std::move(track);
                sheets_[def.key+"/fx_"+a.key]=std::move(data);
            }
        }
        if (std::any_of(def.skills.begin(), def.skills.end(),
                        [](const SkillDef& sk) { return sk.steelShatterburst; })) {
            const auto loadShatter = [&](const char* key, int w, int h, int cols, int frames) {
                auto bitmap = loadPng(dir / "shatterburst" / (std::string(key) + ".png"), true);
                const int rows = (frames + cols - 1) / cols;
                if (!bitmap || bitmap->GetWidth() != static_cast<unsigned>(w * cols) ||
                    bitmap->GetHeight() != static_cast<unsigned>(h * rows)) {
                    warnings_.push_back(label + "/shatterburst/" + key + ": atlas missing or malformed");
                    return;
                }
                SheetData data;
                data.bmp = std::move(bitmap);
                data.frames = frames;
                data.columns = cols;
                data.frameW = w;
                data.frameH = h;
                sheets_[def.key + "/fx_" + key] = std::move(data);
            };
            loadShatter(steelShatter::orbKey, steelShatter::orbCell, steelShatter::orbCell, 1, 1);
            loadShatter(steelShatter::blastKey, steelShatter::cw, steelShatter::ch,
                        steelShatter::cols, steelShatter::frames);
        }
        if (std::any_of(def.skills.begin(), def.skills.end(),
                        [](const SkillDef& sk) { return sk.emberSweep; })) {
            using namespace emberSweep;
            for (const auto& atlas : atlases) {
                const auto file=dir/"ember_sweep"/(std::string(atlas.key+6)+".png");
                auto bitmap=loadPng(file,true);
                const int rows=(atlas.frames+cols-1)/cols;
                if (!bitmap || bitmap->GetWidth()!=static_cast<unsigned>(cellW*cols) ||
                    bitmap->GetHeight()!=static_cast<unsigned>(cellH*rows)) {
                    warnings_.push_back(label+"/ember_sweep/"+std::string(atlas.key)+": atlas missing or malformed");
                    continue;
                }
                SheetData data;
                data.bmp=std::move(bitmap);
                data.frames=atlas.frames;
                data.columns=cols;
                data.frameW=cellW;
                data.frameH=cellH;
                const Sheet source{data.bmp.get(),data.frames,data.frameW,data.frameH,data.columns};
                PreparedFxTrack track;
                track.reserve(atlas.frames);
                for (int frame=0;frame<atlas.frames;++frame) {
                    const FxPass pass{source,frame,0,0};
                    auto cropped=prepareFxFrame(cellW,cellH,&pass,1);
                    if (!cropped) break;
                    track.push_back(std::move(*cropped));
                }
                if (track.size()==static_cast<size_t>(atlas.frames))
                    preparedFx_[atlas.key]=std::move(track);
                sheets_[def.key+"/fx_"+atlas.key]=std::move(data);
            }
            // Energy and shock keep their authored layers. Bake their matching playback cells
            // together at load time because their pivot, size, mirror and frame clock are identical.
            const auto energy=fxSheet(def.key,atlases[1].key);
            const auto shock=fxSheet(def.key,atlases[2].key);
            if (energy.bmp && shock.bmp && energy.frames==shock.frames) {
                PreparedFxTrack track;
                track.reserve(energy.frames);
                for (int frame=0;frame<energy.frames;++frame) {
                    const FxPass pass[]{{energy,frame,0,0},{shock,frame,0,0}};
                    auto combined=prepareFxFrame(cellW,cellH,pass,2);
                    if (!combined) break;
                    track.push_back(std::move(*combined));
                }
                if (track.size()==static_cast<size_t>(energy.frames))
                    preparedFx_["ember_burst_composed"]=std::move(track);
            }
            // One repeatable ground-glow texture, clipped to the swept distance when drawn.
            // 120 is a multiple of each colour, height and thickness pattern period.
            constexpr int traceW=traceMarks*tracePixelsPerMark;
            constexpr float px=tracePixelsPerMark/traceStep;
            auto bitmap=std::make_unique<Gdiplus::Bitmap>(traceW,traceHeight,PixelFormat32bppPARGB);
            if (bitmap->GetLastStatus()==Gdiplus::Ok) {
                {
                    Gdiplus::Graphics g(bitmap.get());
                    g.Clear(Gdiplus::Color(0,0,0,0));
                    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                    for (int j=0;j<traceMarks;++j) {
                        const float x=j*static_cast<float>(tracePixelsPerMark);
                        const float y=traceHeight*.5f+(j%3-1)*.27f*px;
                        Gdiplus::Pen pen(Gdiplus::Color(67+(j*17)%68,239,78+(j%4)*11,14),
                                         (j%6==0?1.3f:1.f)*px);
                        g.DrawLine(&pen,x,y,x+.86f*tracePixelsPerMark,y+.35f*px);
                    }
                }
                PreparedFxTrack track;
                track.push_back(PreparedFxFrame{std::move(bitmap),0,0,traceW,traceHeight});
                preparedFx_["ember_trace_strip"]=std::move(track);
            }
        }

        const auto load = [&](const char* layer, int cell, float fps = 12.f) {
            const std::string name = std::string("fx_") + layer;
            loadSheetFile(dir / (name + ".png"), AnimDef{fps, false, cell, 1.f},
                          def.key + "/" + name, label + "/" + name + ".png");
        };
        load("fly_thrust", 384);
        load("fly_vent", 384);
        load("idle_vent_body", 256);
        load("idle_vent", 288);
        load("walk_vent", 256, 16.f);
        load("walk_ember", 256, 16.f);
        load("basic_heat", 256, kSteelBasicFps);
        load("basic_projectile", 512, kSteelBasicFps);
        load("basic_hit", 256, kSteelBasicFps);
        for (const auto& atlas : heatBlade::atlases) {
            const auto file = dir / "heat_blade" / atlas.path;
            auto image = loadPng(file, detachFiles_);
            if (!image || image->GetWidth() % atlas.width != 0 ||
                image->GetHeight() % atlas.height != 0 ||
                (image->GetWidth() / atlas.width) * (image->GetHeight() / atlas.height) <
                    static_cast<unsigned>(atlas.frames)) {
                warnings_.push_back(label + "/heat_blade/" + atlas.path + ": 승인 아틀라스 규격 불일치");
                continue;
            }
            SheetData data;
            data.frames = atlas.frames;
            data.frameW = atlas.width;
            data.frameH = atlas.height;
            data.columns = static_cast<int>(image->GetWidth()) / atlas.width;
            data.bmp = std::move(image);
            sheets_[def.key + "/fx_" + atlas.path] = std::move(data);
        }
        if (std::any_of(def.skills.begin(), def.skills.end(), [](const SkillDef& sk) { return sk.carpetBombardment; })) {
            for (const auto& atlas : carpet::atlases) {
                const auto file = dir / "carpet_bombardment_v1_1" / (atlas.key + 7) / "sheet.png";
                auto image = loadPng(file, detachFiles_);
                if (!image || image->GetWidth() != static_cast<unsigned>(atlas.width * atlas.columns) ||
                    image->GetHeight() != static_cast<unsigned>(atlas.height * atlas.rows)) {
                    warnings_.push_back(label + "/" + atlas.key + ": invalid V1.1 atlas");
                    continue;
                }
                SheetData data;
                data.frames = atlas.frames;
                data.frameW = atlas.width;
                data.frameH = atlas.height;
                data.columns = atlas.columns;
                data.bmp = std::move(image);
                sheets_[def.key + "/fx_" + atlas.key] = std::move(data);
            }
        }
        if (std::any_of(def.skills.begin(), def.skills.end(), [](const SkillDef& sk) { return sk.furnaceGate; })) {
            for (const auto& atlas : furnaceGate::atlases) {
                const auto file = dir / "furnace_gate" / (std::string(atlas.key) + ".png");
                auto image = loadPng(file, detachFiles_);
                if (!image || image->GetWidth() != static_cast<unsigned>(atlas.width * atlas.columns) ||
                    image->GetHeight() != static_cast<unsigned>(atlas.height * atlas.rows)) {
                    warnings_.push_back(label + "/furnace_gate/" + atlas.key + ": atlas mismatch");
                    continue;
                }
                SheetData data;
                data.frames = atlas.frames;
                data.frameW = atlas.width;
                data.frameH = atlas.height;
                data.columns = atlas.columns;
                data.bmp = std::move(image);
                sheets_[def.key + "/fx_gate_" + atlas.key] = std::move(data);
            }

            std::array<Sheet, std::size(furnaceGate::atlases)> src{};
            for (size_t i = 0; i < src.size(); ++i)
                src[i] = fxSheet(def.key, std::string("gate_") + furnaceGate::atlases[i].key);
            if (std::all_of(src.begin(), src.end(), [](const Sheet& sheet) { return sheet.bmp != nullptr; })) {
                std::array<PreparedFxTrack, furnaceGate::variants> rear{}, front{};
                bool ready = true;
                for (int v = 0; v < furnaceGate::variants && ready; ++v) {
                    const auto buildPass = [&](bool inFront, PreparedFxTrack& result) {
                        using namespace furnaceGate;
                        const int molten = 2+3*v, fire = molten+1, steel = molten+2;
                        const auto& canvas = atlases[inFront ? fire : 1];
                        const int count = inFront ? std::max(src[fire].frames,src[steel].frames) :
                            std::max({src[0].frames-windupFrames,src[1].frames,src[molten].frames});
                        const auto layer = [&](int index, int frame) {
                            const auto& asset = atlases[index];
                            return FxPass{src[index],frame,canvas.anchorX-asset.anchorX,canvas.anchorY-asset.anchorY};
                        };
                        result.reserve(count);
                        for (int f = 0; f < count; ++f) {
                            const FxPass foreground[] = {layer(fire,f),layer(steel,f)};
                            const FxPass background[] = {layer(0,f+windupFrames),layer(1,f),layer(molten,f)};
                            auto prepared = prepareFxFrame(canvas.width,canvas.height,
                                inFront ? foreground : background, inFront ? 2 : 3);
                            if (!prepared) return false;
                            result.push_back(std::move(*prepared));
                        }
                        return true;
                    };
                    ready = buildPass(false,rear[v]) && buildPass(true,front[v]);
                }
                if (ready) {
                    // Keep a compact premultiplied copy for the four-dragon
                    // combat blitter. Empty frames do not allocate pixels.
                    const auto preparePartyPixels=[](PreparedFxTrack& track) {
                        for (auto& cell:track) {
                            if (!cell.bitmap) continue;
                            const Gdiplus::Rect rect(0,0,cell.w,cell.h);
                            Gdiplus::BitmapData data{};
                            if (cell.bitmap->LockBits(&rect,Gdiplus::ImageLockModeRead,PixelFormat32bppPARGB,&data)!=Gdiplus::Ok)
                                continue;
                            cell.pargb.resize(static_cast<size_t>(cell.w)*cell.h);
                            for (int y=0;y<cell.h;++y)
                                std::memcpy(cell.pargb.data()+static_cast<size_t>(y)*cell.w,
                                    static_cast<const BYTE*>(data.Scan0)+static_cast<ptrdiff_t>(y)*data.Stride,
                                    static_cast<size_t>(cell.w)*sizeof(uint32_t));
                            if (cell.bitmap->UnlockBits(&data)!=Gdiplus::Ok) cell.pargb.clear();
                        }
                    };
                    for (int v = 0; v < furnaceGate::variants; ++v) {
                        preparePartyPixels(rear[v]);
                        preparePartyPixels(front[v]);
                        preparedFx_.emplace("steel_gate_rear_"+std::to_string(v),std::move(rear[v]));
                        preparedFx_.emplace("steel_gate_front_"+std::to_string(v),std::move(front[v]));
                    }
                    for (const auto& atlas : furnaceGate::atlases)
                        sheets_.erase(def.key + "/fx_gate_" + atlas.key);
                }
            }
        }
        for (const char* mask : {"overheat_idle", "overheat_idle_vent", "overheat_move", "overheat_fly", "overheat_attack"})
            load(mask, 256);
    }
    for (const SkillDef& sk : def.skills) {
        if (sk.kind == SkillKind::Procession && def.key == "revenant") {
            const AnimDef sheet{8.f, false, 256, 1.f};
            for (const char* layer : kProcessionLayers) {
                const std::string name = std::string("fx_") + layer;
                loadSheetFile(dir / (name + ".png"), sheet, def.key + "/" + name, label + "/" + name + ".png");
            }
        }
        if (sk.kind == SkillKind::Zone && sk.soulfire) {
            const auto load = [&](const std::string& key, int cell) {
                const std::string name = "fx_" + key;
                loadSheetFile(dir / (name + ".png"), AnimDef{20.f, false, cell, 1.f},
                              def.key + "/" + name, label + "/" + name + ".png");
            };
            load("soulfire_beam", 256);
            load("soulfire_impact", 256);
            load("soulfire_wing", 128);
            load("soulfire_wing_front", 128);
            load("soulfire_orbit", 128);
            load("soulfire_core", 128);
            load("soulfire_fragments", 128);
            load("soulfire_mote", 128);
            load("soulfire_crown", 128);
            load("soulfire_hit_rear", 128);
            load("soulfire_hit_front", 128);
            for (int variant = 0; variant < kSoulfireFlameVariants; ++variant)
                for (SoulfirePass pass : {SoulfirePass::Ground, SoulfirePass::Rear, SoulfirePass::Front})
                    load(soulfireLayerKey(variant, pass), 128);
        }
        if (sk.spectralCleave) {
            for (const char* layer : {"cast_rear", "cast_front", "hit_rear", "hit_front",
                                      "swing", "membrane", "edge", "fragments"}) {
                const std::string name = "fx_" + sk.fx + "_" + layer;
                loadSheetFile(dir / (name + ".png"), sk.fxAnim, def.key + "/" + name,
                              label + "/" + name + ".png");
            }
            continue;
        }
        for (const std::string* effect : {&sk.fx, &sk.fxImpact}) {
            if (effect->empty()) continue;
            std::string key = def.key + "/fx_" + *effect;
            if (sheets_.count(key) != 0) continue;
            std::string file = "fx_" + *effect + ".png";
            AnimDef anim = sk.fxAnim;
            if (sk.furnaceBurst && effect == &sk.fxImpact) anim.frameW = 0;
            loadSheetFile(dir / file, anim, key, label + "/" + file);
        }
    }
}

Sheet Sprites::fxSheet(const std::string& speciesKey, const std::string& fxKey) const {
    Sheet out;
    if (fxKey.empty()) return out;
    auto it = sheets_.find(speciesKey + "/fx_" + fxKey);
    if (it == sheets_.end()) return out;
    out.bmp = it->second.bmp.get();
    out.frames = it->second.frames;
    out.frameW = it->second.frameW;
    out.frameH = it->second.frameH;
    out.columns = it->second.columns;
    return out;
}

Sheet Sprites::skillSheet(const std::string& speciesKey, const std::string& motion) const {
    Sheet out;
    if (motion.empty()) return out;
    auto it = sheets_.find(speciesKey + "/skill_" + motion);
    if (it == sheets_.end()) return out;
    out.bmp = it->second.bmp.get();
    out.frames = it->second.frames;
    out.frameW = it->second.frameW;
    out.frameH = it->second.frameH;
    return out;
}

// ui.txt 의 9조각 여백을 읽는다. 형식은 dragon.txt 와 같은 `[구역]` + `키=값` 이다.
// 파일이 없거나 줄이 이상해도 그냥 넘어간다. 여백이 없으면 늘리지 않고 그대로 그린다.
void Sprites::loadUiSkins(const std::filesystem::path& uiDir) {
    std::error_code ec;
    if (!std::filesystem::is_directory(uiDir, ec)) return;
    for (const auto& entry : std::filesystem::directory_iterator(uiDir, ec)) {
        if (!entry.is_directory()) continue;
        std::string skin = entry.path().filename().string();

        // 먼저 여백 표를 읽는다(조각 이름 -> 네 변)
        std::map<std::string, std::array<int, 4>> margins;
        std::map<std::string, UiFit> fits;
        std::ifstream f(entry.path() / "ui.txt");
        std::string line, section;
        while (std::getline(f, line)) {
            // 주석과 공백 제거
            size_t c = line.find_first_of(";#");
            if (c != std::string::npos) line.erase(c);  // substr 로 임시 문자열을 만들지 않는다
            size_t b = line.find_first_not_of(" \t\r\n");
            if (b == std::string::npos) continue;
            size_t e = line.find_last_not_of(" \t\r\n");
            line = line.substr(b, e - b + 1);
            if (line.empty()) continue;
            if (line.front() == '[' && line.back() == ']') {
                section = line.substr(1, line.size() - 2);
                margins[section];  // 구역만 있어도 자리를 만든다
                continue;
            }
            size_t eq = line.find('=');
            if (eq == std::string::npos || section.empty()) continue;
            std::string key = line.substr(0, eq);
            if (key == "fit") {
                std::string v = line.substr(eq + 1);
                if (v == "height") fits[section] = UiFit::Height;
                else if (v == "contain") fits[section] = UiFit::Contain;
                else if (v == "nine") fits[section] = UiFit::Nine;
                else warnings_.push_back("ui/" + skin + "/" + section + ": fit 값이 이상합니다 (" + v + ")");
                continue;
            }
            int val = 0;
            try {
                val = std::stoi(line.substr(eq + 1));
            } catch (...) {
                continue;
            }
            if (val < 0) val = 0;
            auto& m = margins[section];
            if (key == "left") m[0] = val;
            else if (key == "top") m[1] = val;
            else if (key == "right") m[2] = val;
            else if (key == "bottom") m[3] = val;
        }

        // PNG를 읽는다. ui.txt 에 없는 조각도 그대로 쓴다(늘리지 않음).
        for (const auto& png : std::filesystem::directory_iterator(entry.path(), ec)) {
            if (png.path().extension() != ".png") continue;
            std::string name = png.path().stem().string();
            auto bmp = loadPng(png.path());
            if (!bmp) {
                warnings_.push_back("ui/" + skin + "/" + name + ".png: 그림을 읽지 못했습니다");
                continue;
            }
            UiData u;
            auto it = margins.find(name);
            if (it != margins.end()) {
                int w = static_cast<int>(bmp->GetWidth());
                int h = static_cast<int>(bmp->GetHeight());
                // 여백이 그림보다 크면 9조각 계산이 뒤집힌다. 줄여서 쓰고 알린다.
                if (it->second[0] + it->second[2] >= w || it->second[1] + it->second[3] >= h) {
                    warnings_.push_back("ui/" + skin + "/" + name + ": 여백이 그림보다 큽니다. 줄여서 씁니다");
                    it->second[0] = std::min(it->second[0], (w - 1) / 2);
                    it->second[2] = std::min(it->second[2], (w - 1) / 2);
                    it->second[1] = std::min(it->second[1], (h - 1) / 2);
                    it->second[3] = std::min(it->second[3], (h - 1) / 2);
                }
                u.left = it->second[0];
                u.top = it->second[1];
                u.right = it->second[2];
                u.bottom = it->second[3];
            }
            auto fi = fits.find(name);
            if (fi != fits.end()) {
                u.fit = fi->second;
                u.hasCfg = true;
            }
            if (it != margins.end()) u.hasCfg = true;
            u.bmp = std::move(bmp);
            ui_[skin + "/" + name] = std::move(u);
        }
    }

    // 스킨에 ui.txt 가 없거나 그 조각이 안 적혀 있으면 default 의 설정을 물려받는다.
    // 그림만 바꾼 스킨(색만 다른 것)이 여백·맞춤 방식을 잃고 통째로 늘어나는 것을 막는다.
    for (auto& [key, data] : ui_) {
        if (data.hasCfg) continue;
        size_t slash = key.find('/');
        if (slash == std::string::npos) continue;
        if (key.compare(0, slash, "default") == 0) continue;
        auto base = ui_.find("default/" + key.substr(slash + 1));
        if (base == ui_.end() || !base->second.hasCfg) continue;
        data.left = base->second.left;
        data.top = base->second.top;
        data.right = base->second.right;
        data.bottom = base->second.bottom;
        data.fit = base->second.fit;
    }
}

UiPiece Sprites::ui(const std::string& skinKey, const std::string& name) const {
    // 고른 스킨에 없으면 default 에서 찾는다. 둘 다 없으면 빈 조각(도형으로 그린다).
    for (const std::string& skin : {skinKey, std::string("default")}) {
        auto it = ui_.find(skin + "/" + name);
        if (it == ui_.end()) continue;
        UiPiece p;
        p.bmp = it->second.bmp.get();
        p.left = it->second.left;
        p.top = it->second.top;
        p.right = it->second.right;
        p.bottom = it->second.bottom;
        p.fit = it->second.fit;
        return p;
    }
    return UiPiece{};
}

std::unique_ptr<Gdiplus::Bitmap> Sprites::loadLegionSpeciesPaintings() const {
    return assetDir_.empty()?nullptr:loadPng(assetDir_ / "ui" / "legion_route_terrain.png");
}
std::unique_ptr<Gdiplus::Bitmap> Sprites::loadLegionMapPainting() const {
    return assetDir_.empty()?nullptr:loadPng(assetDir_ / "ui" / "legion_frontier_map.png");
}
std::unique_ptr<Gdiplus::Bitmap> Sprites::loadLegionFieldPanel() const {
    return assetDir_.empty()?nullptr:loadPng(assetDir_ / "ui" / "legion_field_panel.png");
}
std::unique_ptr<Gdiplus::Bitmap> Sprites::loadLegionHud(std::string_view key) const {
    return assetDir_.empty()?nullptr:loadPng(assetDir_ / "ui" / ("legion_"+std::string(key)+".png"));
}
std::unique_ptr<Gdiplus::Bitmap> Sprites::loadLegionTerrain() const {
    return assetDir_.empty()?nullptr:loadPng(assetDir_ / "ui" / "legion_biome_atlas.png");
}

std::unique_ptr<Gdiplus::Bitmap> Sprites::loadTowerBackground(int zone) const {
    if (assetDir_.empty() || zone < 1) return nullptr;
    char name[32];
    std::snprintf(name, sizeof(name), "zone_%02d.png", zone);
    return loadPng(assetDir_ / "tower" / "bg" / name);
}

Gdiplus::Bitmap* Sprites::get(const std::string& key) const {
    auto it = images_.find(key);
    return it == images_.end() ? nullptr : it->second.get();
}

Sheet Sprites::sheet(const std::string& speciesKey, AnimState state, AnimState* resolved) const {
    // 대체 규칙(docs/character-pipeline.md 4장): 없는 상태는 idle로 그린다.
    // fly 시트가 없으면 move를 먼저 써 본다(걷는 그림이 가만히 있는 것보다 낫다).
    AnimState order[3] = {state, state == AnimState::Fly ? AnimState::Move : AnimState::Idle, AnimState::Idle};
    for (AnimState s : order) {
        auto it = sheets_.find(speciesKey + "/" + animStateName(s));
        if (it == sheets_.end()) continue;
        if (resolved) *resolved = s;
        Sheet out;
        out.bmp = it->second.bmp.get();
        out.frames = it->second.frames;
        out.frameW = it->second.frameW;
        out.frameH = it->second.frameH;
        if (!it->second.visibleHeight.empty()) out.visibleHeight = it->second.visibleHeight.data();
        return out;
    }
    return Sheet{};
}

bool Sprites::hasAnySheet(const std::string& speciesKey) const {
    return sheets_.find(speciesKey + "/idle") != sheets_.end();
}

}  // namespace dt::win
