// Deterministic four-species, save-free stress fixture for the native renderer.
#pragma once
#include "Renderer.h"
#include "FrameProfiler.h"
#include "core/DragonData.h"
#include "core/EnemyData.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <vector>

namespace dt::win {

inline int capturePartyStress(const std::filesystem::path& assets, const std::filesystem::path& output,
                              bool stages) {
    namespace fs = std::filesystem;
    using Clock = std::chrono::steady_clock;
    using namespace Gdiplus;
    constexpr int width = 1920, height = 1080, level = 22, frameCount = 600, prelude = 45;
    constexpr float tick = 1.f / 60.f;
    loadDragonFolders(assets / "dragons");
    loadEnemyFolders(assets / "enemies");

    constexpr std::array<const char*,4> keys{{"steel_dragon","revenant","demon","shadow"}};
    std::array<Species,keys.size()> species{};
    for (size_t i=0; i<keys.size(); ++i)
        if (!speciesFromKey(keys[i],species[i])) return 2;

    SaveData save;
    save.hasDragon = true;
    save.dragon.species = species[0];
    save.dragon.level = level;
    save.dragon.hp = -1.f;
    save.dragon.id = 1;
    save.confineToBand = false;
    save.charScale = 1.f;
    Game game;
    game.init(save,{0.f,0.f,static_cast<float>(width),static_cast<float>(height)});
    auto& w = game.world();
    w.seed(782102);
    w.setBounds({125.f,460.f,1670.f,500.f});

    const std::array<Vec2,keys.size()> starts{{
        {450.f,710.f},{700.f,764.f},{955.f,712.f},{1210.f,765.f}}};
    game.placeDragon(starts[0]);
    const auto findSkill = [](Species s, const auto& test) {
        const auto& skills = speciesDef(s).skills;
        const auto it = std::find_if(skills.begin(),skills.end(),test);
        return it == skills.end() ? -1 : static_cast<int>(it-skills.begin());
    };
    const int steelBreath = findSkill(species[0],[](const SkillDef& s){return s.usesFurnaceBreath();});
    const int heatBlade = findSkill(species[0],[](const SkillDef& s){return s.heatBladeStorm;});
    const int barrage = findSkill(species[0],[](const SkillDef& s){return s.carpetBombardment;});
    const int furnaceShot = findSkill(species[0],[](const SkillDef& s){return s.furnaceBurst;});
    const int curse = findSkill(species[1],[](const SkillDef& s){
        return s.kind == SkillKind::Zone && !s.soulfire && s.appliesCurse;});
    const int revenantBreath = findSkill(species[1],[](const SkillDef& s){return s.layeredBreath == "bonestorm";});
    const int soulfire = findSkill(species[1],[](const SkillDef& s){return s.soulfire;});
    const int rift = findSkill(species[2],[](const SkillDef& s){return s.demonSkyRift;});
    const int demonBreath = findSkill(species[2],[](const SkillDef& s){return s.demonBackdraft;});
    const int spire = findSkill(species[2],[](const SkillDef& s){return s.demonSpire;});
    const int shadowBreath = findSkill(species[3],[](const SkillDef& s){return s.usesUmbralBreath();});
    if (std::min({steelBreath,heatBlade,barrage,furnaceShot,curse,revenantBreath,demonBreath,soulfire,rift,spire,shadowBreath}) < 0) return 2;
    w.setSlots({steelBreath,heatBlade,barrage,furnaceShot});
    w.addAlly(species[1],level,-1.f,starts[1],{revenantBreath,soulfire,curse,-1},2);
    w.addAlly(species[2],level,-1.f,starts[2],{rift,demonBreath,spire,-1},3);
    w.addAlly(species[3],level,-1.f,starts[3],{shadowBreath,2,0,-1},4);

    // Durable targets keep all four real auto/skill logic active: no mocked FX or save access.
    for (int row=0; row<3; ++row) {
        for (int col=0; col<7; ++col) {
            auto& enemy = w.spawnEnemy(defaultMelee(),1,
                {560.f+143.f*col+31.f*(row%2), 695.f+51.f*row},false);
            enemy.hp = enemy.maxHp = 15000.f;
        }
    }

    Sprites sprites;
    sprites.load(assets);
    Renderer renderer;
    if (!renderer.init()) return 3;
    std::vector<uint32_t> storage(static_cast<size_t>(width)*height);
    Bitmap surface(width,height,width*4,PixelFormat32bppPARGB,reinterpret_cast<BYTE*>(storage.data()));
    if (surface.GetLastStatus()!=Ok) return 3;
    std::error_code ec;
    fs::create_directories(output,ec);
    if (ec) return 3;
    struct Sample {
        int frame, dragons, enemies, specials, effects, projectiles, texts, spireLinks;
        double sim, clear, render, world, ui;
    };
    std::vector<Sample> samples;
    samples.reserve(frameCount);
    std::unique_ptr<Bitmap> snapshot;
    std::unique_ptr<Bitmap> idle;
    int maxSpecials=0, minDragons=4;
    int overlapFrames=0;
    std::vector<UiButton> controls;
    FrameRegions regions;
    auto& profiler=frameProfiler();
    profiler.setEnabled(stages);

    for (int f=-prelude; f<frameCount; ++f) {
        const auto begun=Clock::now();
        if (f>=0) {
            PlayerInput command;
            command.ultimate = f==0;
            command.skill[0] = f>=30 && f<264;
            command.skill[1] = f>=175 && f<372;
            command.skill[2] = f>=250 && f<447;
            command.skill[3] = f>=320 && f<520;
            w.updateCombat(tick,CombatMode::Direct,command);
            w.updateFx(tick,false);
            w.takeEvents();  // Keep the profiling fixture's event list bounded.
        }
        const auto simmed=Clock::now();
        {
            Graphics canvas(&surface);
            profiler.beginFrame();
            canvas.SetCompositingMode(CompositingModeSourceCopy);
            canvas.Clear(Color(0,0,0,0));
            canvas.SetCompositingMode(CompositingModeSourceOver);
            canvas.SetSmoothingMode(SmoothingModeAntiAlias);
            canvas.SetTextRenderingHint(TextRenderingHintAntiAlias);
            canvas.SetInterpolationMode(InterpolationModeBilinear);
            profiler.mark(FrameStage::Clear);
            const auto cleared=Clock::now();
            RenderContext ctx;
            ctx.time=static_cast<float>(f+prelude)*tick;
            ctx.effectTime=ctx.time;
            ctx.refraction={storage.data(),width,height};
            renderer.drawOverlay(canvas,game,sprites,ctx,controls,&regions);
            canvas.Flush(FlushIntentionSync);
            profiler.endFrame();
            const auto finished=Clock::now();

            if (f>=0) {
                const auto special = [](const DragonActor& a) {
                    return a.alive && (a.breath || a.skillCast || a.furnaceGate ||
                                      a.demonSpire || a.heatBladeStorm || a.procession);
                };
                int dragons=w.dragon().alive?1:0, specials=special(w.dragon())?1:0;
                int links=w.dragon().demonSpire ? static_cast<int>(w.dragon().demonSpire->links.size()) : 0;
                for (const auto& ally:w.party()) {
                    if (ally.actor.demonSpire) links+=static_cast<int>(ally.actor.demonSpire->links.size());
                    dragons+=ally.actor.alive?1:0;
                    specials+=special(ally.actor)?1:0;
                }
                maxSpecials=std::max(maxSpecials,specials);
                minDragons=std::min(minDragons,dragons);
                overlapFrames+=specials>=3?1:0;
                const auto ms=[](auto a, auto b){return std::chrono::duration<double,std::milli>(b-a).count();};
                samples.push_back({f,dragons,w.aliveEnemyCount(),specials,static_cast<int>(w.fx().size()+w.dots().size()+w.skyRifts().size()),
                    static_cast<int>(w.projectiles().size()),static_cast<int>(w.texts().size()),links,ms(begun,simmed),ms(simmed,cleared),ms(cleared,finished),
                    profiler.stats().row(FrameStage::World).lastMs,profiler.stats().row(FrameStage::Ui).lastMs});
            }
        }
        if (f==-1) idle.reset(surface.Clone(0,0,width,height,PixelFormat32bppPARGB));
        if (f==145) snapshot.reset(surface.Clone(0,0,width,height,PixelFormat32bppPARGB));
    }
    profiler.setEnabled(false);

    std::ofstream csv(output / "party-stress.csv");
    csv << "frame,dragons,enemies,active_specials,effects,projectiles,floating_labels,spire_links,simulation_ms,clear_ms,render_flush_ms,world_ms,ui_ms\n";
    csv << std::fixed << std::setprecision(5);
    for (const auto& v:samples)
        csv << v.frame << ',' << v.dragons << ',' << v.enemies << ',' << v.specials << ',' << v.effects << ','
            << v.projectiles << ',' << v.texts << ',' << v.spireLinks << ',' << v.sim << ',' << v.clear << ',' << v.render << ',' << v.world << ',' << v.ui << '\n';
    if (!csv) return 3;
    const auto savePng=[&](const std::unique_ptr<Bitmap>& frame,const wchar_t* name) {
        CLSID png{};
        return frame && SUCCEEDED(CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}",&png)) &&
            frame->Save((output/name).c_str(),&png,nullptr)==Ok;
    };
    if (!savePng(idle,L"party-idle.png") || !savePng(snapshot,L"party-combat.png")) return 3;
    renderer.shutdown();
    // Never accept a 'fast' run in which the scene silently failed to exercise the party.
    return minDragons==4 && maxSpecials>=3 && overlapFrames>=15 ? 0 : 4;
}
}  // namespace dt::win
