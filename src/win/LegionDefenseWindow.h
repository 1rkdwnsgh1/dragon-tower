#pragma once
#include "Renderer.h"
#include "LegionPotionShop.h"
#include "LegionBoundaryArt.h"
#include "Sprites.h"
#include "WinCommon.h"
#include "Platform.h"
#include "core/LegionDefense.h"
#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstring>
#include <fstream>
#include <memory>
#include <filesystem>
#include <string>
#include <utility>
#include <unordered_map>
#include <vector>

namespace dt::win {

class LegionDefenseWindow {
public:
    bool open(HINSTANCE instance,HWND monitorReference,const std::vector<DragonRecord>& stable,
              const DragonRecord& active,const Sprites& sprites,Game& game,bool visible=true) {
        if (hwnd_) {
            if(IsIconic(hwnd_)) ShowWindow(hwnd_,SW_RESTORE);
            SetForegroundWindow(hwnd_);
            return true;
        }
        roster_=stable;
        const auto current=std::find_if(roster_.begin(),roster_.end(),
            [&](const DragonRecord& d){return d.id==active.id;});
        if (current!=roster_.end()) *current=active;
        else if (active.alive) roster_.push_back(active);
        if (roster_.empty()) return false;
        run_.reset(roster_); selected_=-1; accumulator_=clock_=0.f;paused_=false;
        fullscreen_=sizing_=false;windowButton_={};
        sprites_=&sprites;
        potionShop_.bind(game,sprites);
        if (!renderer_.init()) return false;
        WNDCLASSW wc{};
        wc.lpfnWndProc=proc;wc.hInstance=instance;wc.lpszClassName=L"DragonTowerLegionDefense";
        wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        if (!RegisterClassW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return false;
        MONITORINFO monitor{sizeof(MONITORINFO)};
        const bool work=GetMonitorInfoW(MonitorFromWindow(monitorReference,MONITOR_DEFAULTTOPRIMARY),&monitor)!=FALSE;
        const int windowWidth=work?std::min(1660L,monitor.rcWork.right-monitor.rcWork.left):1660;
        const int windowHeight=work?std::min(800L,monitor.rcWork.bottom-monitor.rcWork.top):800;
        const int windowX=work?monitor.rcWork.left+(monitor.rcWork.right-monitor.rcWork.left-windowWidth)/2:CW_USEDEFAULT;
        const int windowY=work?monitor.rcWork.top+(monitor.rcWork.bottom-monitor.rcWork.top-windowHeight)/2:CW_USEDEFAULT;
        // The desktop overlay is topmost. Use it only for monitor selection, never as owner.
        HWND window=CreateWindowExW(0,wc.lpszClassName,L"Dragon Tower | 용군단 방어전",
            WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,windowX,windowY,windowWidth,windowHeight,
            nullptr,nullptr,instance,this);
        if (!window) {renderer_.shutdown();return false;}
        if(visible) {ShowWindow(window,SW_SHOWNORMAL);UpdateWindow(window);}
        return true;
    }
    static int capture(const std::filesystem::path& output,const Sprites& sprites,
                       const std::vector<DragonRecord>& roster) {
        using namespace Gdiplus;
        LegionDefenseWindow board;
        board.run_.reset(roster); board.sprites_=&sprites;
        SaveData shopFixture;
        shopFixture.credits=640;shopFixture.potionSmall=2;shopFixture.potionFury=1;
        shopFixture.potionGuard=1;shopFixture.potionSwift=1;
        Game shopGame;shopGame.init(shopFixture,{0.f,0.f,1280.f,720.f});
        board.potionShop_.bind(shopGame,sprites);
        {
            LegionDefenseWindow windowProbe;
            const HINSTANCE app=GetModuleHandleW(nullptr);
            const HWND overlay=CreateWindowExW(WS_EX_TOPMOST,L"STATIC",L"",WS_POPUP,
                0,0,16,16,nullptr,nullptr,app,nullptr);
            if(!overlay) return 2;
            const bool opened=windowProbe.open(app,overlay,roster,roster.front(),sprites,shopGame,false);
            const auto normal=[&]() {
                return !GetWindow(windowProbe.hwnd_,GW_OWNER) &&
                    !(GetWindowLongPtrW(windowProbe.hwnd_,GWL_EXSTYLE)&WS_EX_TOPMOST);
            };
            bool checked=opened && normal();
            if(checked) {
                windowProbe.toggleFullscreen();checked=windowProbe.fullscreen_ && normal();
                windowProbe.toggleFullscreen();checked=checked && !windowProbe.fullscreen_ && normal();
            }
            windowProbe.close();DestroyWindow(overlay);
            if(!checked) return 2;
        }
        if (!board.renderer_.init() || board.run_.lineup().size()<4) return 2;
        std::error_code ec;
        std::filesystem::create_directories(output,ec);
        if (ec) return 3;
        CLSID png{};
        if (FAILED(CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}",&png))) return 3;
        const auto snap=[&](const wchar_t* name) {
            Bitmap frame(1660,790,PixelFormat32bppPARGB);
            {Graphics canvas(&frame);board.draw(canvas,1660,790);canvas.Flush(FlushIntentionSync);}
            return frame.Save((output/name).c_str(),&png,nullptr)==Ok;
        };
        // The runtime window presents the exact DIB raster through a single BitBlt.
        // Check both its shared pixel buffer and resizing without opening an interactive app.
        {
            PaintBuffer a,b;
            if(!a.resize(nullptr,641,407) || !b.resize(nullptr,641,407)) return 3;
            {
                Graphics test(a.image.get());
                test.Clear(Color(255,19,83,171));test.Flush(FlushIntentionSync);
            }
            if(!BitBlt(b.dc,0,0,641,407,a.dc,0,0,SRCCOPY)) return 3;
            GdiFlush();
            Color at;
            if(b.image->GetPixel(320,210,&at)!=Ok || at.GetValue()!=Color(255,19,83,171).GetValue() ||
               !a.resize(nullptr,601,379) || a.image->GetWidth()!=601) return 3;
        }
        if (!snap(L"legion-deploy.png") || !board.bastion_ || !board.incoming_ || !board.crest_ || !board.sectorCard_ || !board.entryGate_ ||
            !board.entryFx_[0] || !board.entryFx_[1] || !board.entryFx_[2]) return 3;
        if(!board.speciesPaintings_ || board.speciesPaintings_->GetWidth()<1600) return 3;
        // Cycle every biome through every quadrant; render one cross-row swap as a visual check.
        const auto baseKeys=board.terrainKeys_;
        for(int step=1;step<=4;++step) {
            for(int lane=0;lane<3;++lane) board.run_.swapSlots(lane,lane+1);
            board.updateTerrain();
            for(int lane=0;lane<4;++lane)
                if(board.terrainKeys_[lane]!=baseKeys[(lane+step)%4]) return 3;
            if(step==2 && !snap(L"legion-terrain-cross-swapped.png")) return 3;
            if(step==3) {
                if(!snap(L"legion-boundary-energy-start.png")) return 3;
                const float before=board.clock_;
                board.clock_+=.91f;
                if(!snap(L"legion-boundary-energy.png")) return 3;
                Bitmap narrow(1120,650,PixelFormat32bppPARGB);
                {Graphics canvas(&narrow);board.draw(canvas,1120,650);canvas.Flush(FlushIntentionSync);}
                if(narrow.Save((output/L"legion-boundary-narrow.png").c_str(),&png,nullptr)!=Ok) return 3;
                const auto motion=output/L"boundary-motion";
                std::filesystem::create_directories(motion,ec);
                if(ec) return 3;
                Bitmap sample(1024,488,PixelFormat32bppPARGB);
                for(int f=0;f<28;++f) {
                    board.clock_=before+f*.12f;
                    {Graphics canvas(&sample);board.draw(canvas,1024,488);canvas.Flush(FlushIntentionSync);}
                    const auto index=(f<10?std::wstring(L"0"):std::wstring())+std::to_wstring(f);
                    if(sample.Save((motion/(index+L".png")).c_str(),&png,nullptr)!=Ok) return 3;
                }
                board.clock_=before;
            }
        }
        // All seven spawn spreads fit the guaranteed uncut road, including the anchor bend.
        for(int lane=0;lane<4;++lane) for(int order=0;order<7;++order)
            for(float outward=0.f;outward<=LegionDefense::entryX;outward+=24.f) {
                const auto road=LegionDefense::route(lane,0,outward);
                const auto foot=LegionDefense::route(lane,order,outward);
                const float x=foot.x-LegionDefense::center.x,y=foot.y-LegionDefense::center.y;
                const float nearest=std::abs(road.y-foot.y);
                const auto h=legionBoundary::shade(legionBoundary::fracture(x,false),y,x,nearest,1,2,0,false);
                const auto v=legionBoundary::shade(legionBoundary::fracture(y,true),x,y,nearest,3,4,0,true);
                if(h.cut || h.glow || v.cut || v.glow) return 3;
            }
        // Restore full-size click coordinates after the swapped narrow capture.
        {Bitmap full(1660,790,PixelFormat32bppPARGB);Graphics canvas(&full);board.draw(canvas,1660,790);}
        for(const auto& gate:board.themedGates_) if(!gate) return 3;
        for(const auto& vein:board.anchorVeins_) if(!vein) return 3;
        for(const auto& road:board.anchorRoads_) if(!road) return 3;
        for(const auto& art:board.terrainFxArt_) if(!art || art->GetWidth()!=624 || art->GetHeight()!=85) return 3;
        for(int skin=0;skin<4;++skin) for(int f=15;f<LegionDefense::hurricaneArtFrames;++f) {
            const auto& a=board.hurricaneArt_[skin][f];
            const auto& b=board.hurricaneMirrored_[skin][f];
            if(!a.image || !b.image || a.image->GetWidth()>192 || a.image->GetHeight()>186 ||
                a.image->GetWidth()!=b.image->GetWidth() || a.x+b.x+a.image->GetWidth()!=192) return 3;
        }
        // Exercise the same screen-space click entry point as the player, without touching their save.
        auto screenClick=[&](float x,float y) {board.click(board.offX_+x*board.zoom_,board.offY_+y*board.zoom_);};
        auto panelClick=[&](float x,float y) {screenClick(x+panelShift_,y);};
        const auto* dragon=board.run_.actor(board.run_.lineup()[0]);
        if(!dragon) return 3;
        screenClick(board.mapX_+dragon->pos.x*board.mapScale_,
                    board.mapY_+(dragon->pos.y-15.f)*board.mapScale_);
        if(board.selected_!=0) return 3;
        // Click another dragon by side panel, then toggle the first sector through the actual post button.
        for(const auto& [rect,slot]:board.chips_) if(slot==1) {panelClick(rect.X+5,rect.Y+5);break;}
        if(board.run_.lineup()[0]!=1 || board.selected_!=-1 || !snap(L"legion-swapped.png")) return 3;
        board.run_.swapSlots(0,1);
        panelClick(board.posts_[0].X+12,board.posts_[0].Y+7);
        if(board.run_.post(0)!=LegionDefense::Post::Hold || !snap(L"legion-post.png")) return 3;
        panelClick(board.posts_[0].X+12,board.posts_[0].Y+7);
        if(board.run_.post(0)!=LegionDefense::Post::Intercept || !snap(L"legion-stance-restored.png")) return 3;
        panelClick(board.details_[0].X+5,board.details_[0].Y+5);
        if(board.inspecting_!=0 || !snap(L"legion-intel-deploy.png") || board.inspectCount_<2) return 3;
        if(board.enemyTips_.empty()) return 3;
        const auto hoverRow=board.enemyTips_.front().hit;
        board.enemyHoverMove(board.offX_+(hoverRow.X+panelShift_+8.f)*board.zoom_,
                             board.offY_+(hoverRow.Y+4.f)*board.zoom_);
        if(!snap(L"legion-intel-enemy-tooltip.png") || !board.enemyTipDrawn_) return 3;
        board.enemyHoverLeave();
        if(!snap(L"legion-intel-enemy-tooltip-cleared.png") || board.enemyTipDrawn_) return 3;
        panelClick(board.inspectButtons_[2].X+6,board.inspectButtons_[2].Y+4);
        if(board.inspectDragon_!=1) return 3;
        panelClick(board.inspectButtons_[0].X+6,board.inspectButtons_[0].Y+4);
        if(board.inspecting_!=-1 || !board.run_.start()) return 3;
        // Interact with the actual shop click harness, scoped to a temporary inventory.
        std::vector<std::pair<size_t,float>> potionHp;
        for(const auto i:board.run_.lineup()) if(auto* d=board.run_.actor(i);d && d->alive) {
            potionHp.push_back({i,d->hp});d->hp=d->stats.maxHp*.55f;
        }
        if(potionHp.size()<4) return 3;
        const auto shopClick=[&](Gdiplus::RectF r){screenClick(r.X+r.Width*.5f,r.Y+r.Height*.5f);};
        shopClick(LegionPotionShop::button());
        if(!snap(L"legion-potion-shop.png")) return 3;
        shopClick(LegionPotionShop::buyButton(0));
        if(shopGame.save().potionSmall!=3 || shopGame.save().credits!=640-cfg::kPotionSmallPrice ||
           !snap(L"legion-potion-purchased.png")) return 3;
        shopClick(LegionPotionShop::useButton(0));
        if(shopGame.save().potionSmall!=2 || !snap(L"legion-potion-used.png")) return 3;
        for(const auto& [i,hp]:potionHp) {
            auto* d=board.run_.actor(i);
            if(!d || std::abs(d->hp-d->stats.maxHp*.85f)>.01f) return 3;
            d->hp=hp;
        }
        board.potionShop_.dismiss();
        bool capturedImpact=false,capturedTrailing=false;
        std::array<bool,4> themeImpact{};
        for (int i=0;i<390;++i) {
            board.stepBattle(1.f/60.f);board.clock_+=1.f/60.f;
            const wchar_t* impactNames[]={L"legion-gate-1-release.png",L"legion-gate-2-release.png",
                L"legion-gate-3-release.png",L"legion-gate-4-release.png"};
            for(int j=0;j<4;++j) {
                const auto& b=board.entryBursts_[j];
                if(!themeImpact[j] && b.order==0 && b.elapsed>=.10f && b.elapsed<.2f) {
                    if(!snap(impactNames[j])) return 4;
                    themeImpact[j]=true;
                }
            }
            if(i==31 && (board.run_.regions()[0].spawned!=0 || board.run_.nextIn(0)>.65f ||
                          !snap(L"legion-entry-charge.png"))) return 4;
            if(!capturedImpact && board.entryBursts_[0].order==0) {
                if(board.run_.regions()[0].spawned!=1 || !snap(L"legion-entry-spawn.png")) return 4;
                board.fullFx_=true;
                if(!snap(L"legion-entry-spawn-full.png")) return 4;
                board.fullFx_=false;
                capturedImpact=true;
            }
            if(!capturedTrailing && board.entryBursts_[0].order==0 && board.entryBursts_[0].elapsed>.23f) {
                if(!snap(L"legion-entry-trail.png")) return 4;
                capturedTrailing=true;
            }
        }
        if(!capturedImpact || !capturedTrailing) return 4;
        for(bool captured:themeImpact) if(!captured) return 4;
        for(const auto& burst:board.entryBursts_) if(burst.order<0) return 4;
        if (board.run_.phase()!=LegionDefense::Phase::Fighting || !snap(L"legion-combat.png")) return 4;
        // A smaller window must rebuild caches, then retain the same click targets when restored.
        {
            Bitmap resized(1120,650,PixelFormat32bppPARGB);
            {Graphics canvas(&resized);board.draw(canvas,1120,650);canvas.Flush(FlushIntentionSync);}
            if(resized.Save((output/L"legion-resized.png").c_str(),&png,nullptr)!=Ok ||
               !snap(L"legion-combat-restored-size.png")) return 4;
        }
        if(board.quickNext_[0].Width<=0.f || board.chips_.empty()) return 4;
        const int front=board.quickSlot_[0];
        panelClick(board.quickNext_[0].X+6,board.quickNext_[0].Y+4);
        if(board.quickSlot_[0]==front || board.inspecting_!=-1 || !snap(L"legion-quick-switch.png")) return 4;
        panelClick(board.quickNext_[0].X+6,board.quickNext_[0].Y+4);
        if(board.quickSlot_[0]!=front || !snap(L"legion-quick-restored.png")) return 4;
        const auto chip=board.chips_.front().first;
        panelClick(chip.X+5,chip.Y+5);
        if(board.inspecting_!=0 || !snap(L"legion-intel-combat.png")) return 4;
        panelClick(board.inspectButtons_[0].X+6,board.inspectButtons_[0].Y+4);
        if(board.inspecting_!=-1) return 4;
        board.fullFx_=true;
        if(!snap(L"legion-full-fx.png")) return 4;
        // A synthetic line blast proves the live renderer draws into the painted, non-walkable strip.
        const auto west=LegionDefense::route(2,0,LegionDefense::entryX);
        const auto effectPixel=[&]() {
            Bitmap frame(1660,790,PixelFormat32bppPARGB);
            {Graphics canvas(&frame);board.draw(canvas,1660,790);canvas.Flush(FlushIntentionSync);}
            Color pixel;
            frame.GetPixel(static_cast<int>(board.offX_+(board.mapX_-75.f*board.mapScale_)*board.zoom_),
                           static_cast<int>(board.offY_+(board.mapY_+west.y*board.mapScale_)*board.zoom_),&pixel);
            return pixel.GetValue();
        };
        const auto unlit=effectPixel();
        board.run_.world().addFx(FxType::LineBlast,{west.x+120.f,west.y},{-113.f,west.y},16.f,.3f,0xFF55EAEF);
        if(effectPixel()==unlit || !snap(L"legion-outboard-fx.png")) return 4;
        board.run_.world().updateFx(.5f);
        board.fullFx_=false;
        for(size_t idx:board.run_.regions()[1].members)
            if(auto* d=board.run_.actor(idx)) {d->alive=false;d->hp=0.f;}
        for (int i=0;i<7;++i) {board.stepBattle(1.f/60.f);board.clock_+=1.f/60.f;}
        if (!board.run_.regions()[1].broken || board.run_.owners()[2]!=0 ||
            board.run_.owners()[3]!=2 || !snap(L"legion-redistribution.png")) return 4;
        const auto measure=[&](const wchar_t* file) {
            // Hold the 30 Hz sample stride for comparable before/after scenes; excludes OS presentation.
            using Clock=std::chrono::steady_clock;
            Bitmap target(1660,790,PixelFormat32bppPARGB);
            std::vector<double> ms;
            std::array<std::vector<double>,10> stages;
            struct ActorSample {
                double actor,enemy,dragon;
                int frame,enemies,burning,outline,soul,fx;
            };
            std::vector<ActorSample> details;
            int peak=0;
            for(int i=0;i<100;++i) {
                const auto begin=Clock::now();
                board.stepBattle(1.f/60.f);board.stepBattle(1.f/60.f);board.clock_+=2.f/60.f;
                const auto simulated=Clock::now();
                PaintBreakdown breakdown;
                board.activeBreakdown_=&breakdown;
                auto drawn=simulated;
                {
                    Graphics canvas(&target);
                    board.draw(canvas,1660,790);
                    drawn=Clock::now();
                    canvas.Flush(FlushIntentionSync);
                }
                board.activeBreakdown_=nullptr;
                const auto done=Clock::now();
                if(i>=10) {
                    ms.push_back(std::chrono::duration<double,std::milli>(done-begin).count());
                    stages[0].push_back(std::chrono::duration<double,std::milli>(simulated-begin).count());
                    stages[1].push_back(breakdown.ground);
                    stages[2].push_back(breakdown.map);
                    stages[3].push_back(breakdown.actors);
                    stages[4].push_back(breakdown.mapFront);
                    stages[5].push_back(breakdown.hud);
                    stages[6].push_back(std::chrono::duration<double,std::milli>(done-drawn).count());
                    stages[7].push_back(breakdown.preview.enemies);
                    stages[8].push_back(breakdown.preview.dragons);
                    stages[9].push_back(std::max(0.0,breakdown.actors-breakdown.preview.enemies-breakdown.preview.dragons));
                    ActorSample detail{breakdown.actors,breakdown.preview.enemies,breakdown.preview.dragons,
                                       i,0,0,0,0,static_cast<int>(board.run_.world().fx().size())};
                    for(const auto& e:board.run_.world().enemies()) if(e.alive) {
                        ++detail.enemies;
                        detail.burning+=(e.wingBurnLeft>0.f || e.wingBurnPulse>0.f);
                        detail.outline+=e.riftboltFlash>0.f;
                        detail.soul+=e.soulfireHit.intensity>0.f;
                    }
                    details.push_back(detail);
                }
                peak=std::max(peak,board.run_.world().aliveEnemyCount());
            }
            std::sort(ms.begin(),ms.end());
            std::ofstream report(output/file);
            if(!report) return false;
            report<<"Windows offscreen 1660x790, two simulation ticks and one paint/flush; excludes OS display\n"
                  <<"samples="<<ms.size()<<"  actors="<<board.run_.roster().size()<<"  peakEnemies="<<peak
                  <<"  medianMs="<<ms[ms.size()/2]<<"  p95Ms="<<ms[85]<<"  maxMs="<<ms.back()
                  <<"  above33ms="<<std::count_if(ms.begin(),ms.end(),[](double t){return t>33.33;})<<'\n';
            const char* names[]={"simulation","ground","map_back","actors","map_front","hud","flush",
                                 "enemy_body+status","dragon_body","actor_fx_and_other"};
            for(size_t i=0;i<stages.size();++i) {
                auto& m=stages[i];
                std::sort(m.begin(),m.end());
                report<<names[i]<<" medianMs="<<m[m.size()/2]<<" p95Ms="<<m[85]<<" maxMs="<<m.back()<<'\n';
            }
            std::sort(details.begin(),details.end(),[](const auto& a,const auto& b){return a.actor>b.actor;});
            for(size_t i=0;i<std::min<size_t>(8,details.size());++i) {
                const auto& d=details[i];
                report<<"actorSpike sample="<<d.frame<<" actor_ms="<<d.actor
                      <<" enemy_ms="<<d.enemy<<" dragon_ms="<<d.dragon<<" enemies="<<d.enemies
                      <<" burning="<<d.burning<<" outline="<<d.outline<<" soul="<<d.soul<<" queued_fx="<<d.fx<<'\n';
            }
            return static_cast<bool>(report);
        };
        if(!measure(L"legion-render-qa.txt")) return 4;
        // Position a fresh read-only fixture at the actual terrain triggers for release captures.
        {
            board.run_.reset(roster);
            if(!board.run_.setPost(0,LegionDefense::Post::Hold) || !board.run_.start()) return 4;
            auto& w=board.run_.world();
            const auto spawn=[&](int lane,Vec2 at,EnemyKind kind) {
                auto& a=w.spawnEnemy(kind,10,at,false);a.defenseLane=lane;a.stun=4.f;
                a.hp=a.maxHp=950.f;
            };
            for(int i:{0,1,3}) spawn(i,LegionDefense::terrainAnchor(i),defaultMelee());
            spawn(1,LegionDefense::terrainAnchor(1,true),defaultMelee());
            EnemyKind shooter=defaultMelee();
            enemyFromKey("elite-goblin",shooter);
            spawn(3,LegionDefense::terrainAnchor(3,true),shooter);
            if(const auto* d=board.run_.actor(board.run_.lineup().front())) {
                AttackZone z;z.a=d->pos;z.radius=5.f;z.damage=20.f;
                w.debugResolveZone(z,CombatMode::Direct);
            }
            const int lanternIndex=board.run_.terrainIndex(2);
            if(lanternIndex<0) return 4;
            if(auto* target=board.run_.actor(static_cast<size_t>(lanternIndex))) target->hp*=.65f;
            auto& soul=w.spawnEnemy(defaultMelee(),1,LegionDefense::terrainAnchor(2,true),false);
            soul.defenseLane=2;w.debugDamageEnemy(soul,1.e6f);
            bool warned=false,burst=false,healed=false;
            for(int j=0;j<81;++j) {
                board.stepBattle(1.f/60.f);board.clock_+=1.f/60.f;
                if(j==9) warned=snap(L"legion-terrain-anticipation.png");
                if(j==30) burst=snap(L"legion-terrain-release.png");
                if(j==65) healed=snap(L"legion-terrain-lantern.png");
            }
            if(!warned || !burst || !healed) return 4;
        }
        board.run_.reset({roster.begin(),roster.begin()+4});
        if(!board.run_.start()) return 6;
        {
            auto& w=board.run_.world();
            for(int i=0;i<35;++i) {
                auto& e=w.spawnEnemy(defaultMelee(),1,LegionDefense::route(0,0,490.f),false);
                w.debugDamageEnemy(e,1.e6f);
            }
            for(int lane=0;lane<4;++lane) for(int i=0;i<3;++i) {
                auto& e=w.spawnEnemy(defaultMelee(),20,LegionDefense::route(lane,i,177.f+i*66.f),false);
                e.defenseLane=lane;e.stun=4.f;e.defenseLaneOffset=LegionDefense::entrySpread(i);e.maxHp=e.hp=1800.f;
            }
            board.stepBattle(1.f/60.f);
            if(!board.run_.hurricaneReady() || !snap(L"legion-hurricane-ready.png")) return 6;
            const auto r=board.hurricaneButton_;
            board.paused_=true;
            screenClick(r.X+20,r.Y+12);
            if(board.run_.hurricanePhase()!=LegionDefense::HurricanePhase::Idle) return 6;
            board.paused_=false;
            screenClick(r.X+20,r.Y+12);
            if(board.run_.hurricanePhase()!=LegionDefense::HurricanePhase::Gather) return 6;
            const int returnFrame=static_cast<int>((LegionDefense::hurricaneSurgeEnd+.18f)*60.f);
            for(int i=0;i<static_cast<int>((LegionDefense::hurricaneEnd+.20f)*60.f);++i) {
                board.stepBattle(1.f/60.f);board.clock_+=1.f/60.f;
                if(i==40 && !snap(L"legion-hurricane-rally.png")) return 6;
                for(const auto id:board.run_.lineup()) if(const auto* d=board.run_.actor(id);d && d->alive)
                    if(std::abs(d->pos.x-LegionDefense::center.x)>LegionDefense::dragonFront+.01f) return 6;
                if(i==static_cast<int>((LegionDefense::hurricaneGather+.83f*3.f)*60.f)) {
                    if(board.run_.hurricanePhase()!=LegionDefense::HurricanePhase::Surge ||
                        !snap(L"legion-hurricane-surge.png")) return 6;
                    const auto savedRun=board.run_;
                    const auto savedEntry=board.entryBursts_;
                    const auto savedClock=board.clock_;
                    if(!measure(L"legion-hurricane-render-qa.txt")) return 6;
                    board.run_=savedRun;board.entryBursts_=savedEntry;board.clock_=savedClock;
                }
                if(i==returnFrame && (board.run_.hurricanePhase()!=LegionDefense::HurricanePhase::Return ||
                    !snap(L"legion-hurricane-return.png"))) return 6;
            }
            if(board.run_.hurricanePhase()!=LegionDefense::HurricanePhase::Idle) return 6;
        }
        board.run_.reset(roster);
        bool denseTest=false,hunterForecast=false,hunterLive=false,siegeCaptured=false;
        for(int step=0;step<6*60*90;++step) {
            auto phase=board.run_.phase();
            if(phase==LegionDefense::Phase::Deploy) {
                if(board.run_.wave()==2) {
                    board.run_.setPost(board.run_.focusSector(),LegionDefense::Post::Hold);
                    if(!snap(L"legion-forecast.png") || !snap(L"legion-wave-growth.png")) return 5;
                }
                if(board.run_.wave()==LegionDefense::waves) {
                    if(!snap(L"legion-final-forecast.png") || board.enemyTips_.empty()) return 5;
                    const auto row=board.enemyTips_.front().hit;
                    board.enemyHoverMove(board.offX_+(row.X+panelShift_+8.f)*board.zoom_,
                                         board.offY_+(row.Y+4.f)*board.zoom_);
                    if(!snap(L"legion-final-threat-tooltip.png") || !board.enemyTipDrawn_) return 5;
                    board.enemyHoverLeave();
                }
                if(board.run_.wave()>=4 && !hunterForecast) {
                    if(!snap(L"legion-hunter-forecast.png")) return 5;
                    hunterForecast=true;
                }
                board.run_.start();
            } else if(phase!=LegionDefense::Phase::Fighting) {
                return board.run_.wave()>=2 && snap(L"legion-report.png")?0:5;
            } else if(!denseTest && board.run_.wave()>=4 && board.run_.world().aliveEnemyCount()>=16) {
                const auto untestedRun=board.run_;
                const auto untestedBursts=board.entryBursts_;
                const float untestedClock=board.clock_;
                if(!measure(L"legion-render-dense-qa.txt")) return 5;
                const auto testedRun=board.run_;
                const auto testedBursts=board.entryBursts_;
                const float testedClock=board.clock_;
                board.run_=untestedRun;board.entryBursts_=untestedBursts;board.clock_=untestedClock;
                board.fullFx_=true;
                if(!measure(L"legion-render-dense-full-qa.txt")) return 5;
                board.fullFx_=false;
                board.run_=testedRun;board.entryBursts_=testedBursts;board.clock_=testedClock;
                denseTest=true;
            }
            board.stepBattle(1.f/60.f);board.clock_+=1.f/60.f;
            if(!hunterLive && std::any_of(board.run_.world().zones().begin(),board.run_.world().zones().end(),
                                        [](const AttackZone& z){return z.defenseHunter;})) {
                if(!snap(L"legion-hunter-pursuit.png")) return 5;
                hunterLive=true;
            }
            if(!siegeCaptured && board.run_.wave()==LegionDefense::waves &&
               board.run_.nextSiegeShock()>=0.f && board.run_.nextSiegeShock()<=1.3f) {
                if(!snap(L"legion-final-siege.png")) return 5;
                siegeCaptured=true;
            }
        }
        return 5;
    }
    bool active() const { return hwnd_!=nullptr; }
    bool animating() const {
        return hwnd_ && !paused_ && !sizing_ && !IsIconic(hwnd_) && IsWindowVisible(hwnd_) &&
            run_.phase()==LegionDefense::Phase::Fighting;
    }
    void close() {if(hwnd_) DestroyWindow(hwnd_);}
    void tick(float dt) {
        if(!animating()) return;
        clock_+=dt;
        accumulator_+=std::clamp(dt,0.f,.10f);
        int steps=0;
        constexpr float tickStep=1.f/60.f;
        while (accumulator_+.000001f>=tickStep && steps++<6) {
            stepBattle(tickStep);accumulator_=std::max(0.f,accumulator_-tickStep);
        }
        // App::run owns the 60 Hz deadline. Don't independently drop alternate paints.
        // Input redraws and the latest simulation state still coalesce into one WM_PAINT.
        InvalidateRect(hwnd_,nullptr,FALSE);
    }
private:
    HWND hwnd_=nullptr;
    const Sprites* sprites_=nullptr;
    LegionPotionShop potionShop_;
    Renderer renderer_;
    LegionDefense run_;
    std::vector<DragonRecord> roster_;
    struct PaintBuffer {
        HDC dc=nullptr;
        HBITMAP bits=nullptr;
        HGDIOBJ previous=nullptr;
        std::unique_ptr<Gdiplus::Bitmap> image;
        ~PaintBuffer() { reset(); }
        void reset() {
            image.reset();
            if(previous) SelectObject(dc,previous);
            if(bits) DeleteObject(bits);
            if(dc) DeleteDC(dc);
            dc=nullptr;bits=nullptr;previous=nullptr;
        }
        bool resize(HDC reference,int w,int h) {
            using namespace Gdiplus;
            if(image && image->GetWidth()==static_cast<UINT>(w) &&
                image->GetHeight()==static_cast<UINT>(h)) return true;
            reset();
            BITMAPINFO info{};
            info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth=w;
            info.bmiHeader.biHeight=-h;
            info.bmiHeader.biPlanes=1;
            info.bmiHeader.biBitCount=32;
            info.bmiHeader.biCompression=BI_RGB;
            void* pixels=nullptr;
            dc=CreateCompatibleDC(reference);
            if(dc) bits=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
            if(!bits || !pixels) { reset(); return false; }
            auto old=SelectObject(dc,bits);
            if(!old || old==HGDI_ERROR) { reset(); return false; }
            previous=old;
            image=std::make_unique<Bitmap>(w,h,w*4,PixelFormat32bppPARGB,static_cast<BYTE*>(pixels));
            if(image->GetLastStatus()!=Ok) { reset(); return false; }
            return true;
        }
    };
    PaintBuffer back_;
    std::unique_ptr<Gdiplus::Bitmap> atlas_,terrain_,mapSample_,fieldPanel_;
    // Scale the large terrain only on resize or when the region owners / biomes change.
    std::unique_ptr<Gdiplus::Bitmap> terrainOnScreen_;
    int terrainSurfaceW_=0,terrainSurfaceH_=0;
    struct HudTile {
        Gdiplus::Bitmap* source=nullptr;
        int w=0,h=0;
        std::unique_ptr<Gdiplus::Bitmap> bitmap;
    };
    std::vector<HudTile> hudTiles_;
    std::unordered_map<std::wstring,std::unique_ptr<Gdiplus::Bitmap>> labelTiles_;
    bool hudLabel(Gdiplus::Graphics& g,const std::wstring& content,
                  float x,float y,float size,Gdiplus::Color ink,bool bold) {
        using namespace Gdiplus;
        if(content.empty()) return true;
        Matrix t;g.GetTransform(&t);
        REAL e[6];t.GetElements(e);
        if(e[0]<=0.f || e[3]<=0.f || e[1]!=0.f || e[2]!=0.f) return false;
        // Map labels and HUD use different scales. Keep capture/resize-specific rasterizations separate.
        const int scale10000=static_cast<int>(std::lround(e[0]*10000.f));
        auto key=std::to_wstring(scale10000)+L"/"+std::to_wstring(static_cast<int>(size)*2+bold)+L"/"+
            std::to_wstring(ink.GetValue())+L"/"+content;
        auto at=labelTiles_.find(key);
        if(at==labelTiles_.end()) {
            Font raster(fontFamily_.get(),size*e[0],bold?FontStyleBold:FontStyleRegular,UnitPixel);
            // The target currently has a scale; measure the physical font on an identity surface.
            Bitmap sample(1,1,PixelFormat32bppPARGB);
            Gdiplus::RectF area;
            { Graphics m(&sample); if(m.MeasureString(content.c_str(),static_cast<INT>(content.size()),
                    &raster,PointF(0,0),&area)!=Ok) return false; }
            const int w=static_cast<int>(std::ceil(area.GetRight()))+4;
            const int h=static_cast<int>(std::ceil(area.GetBottom()))+4;
            if(w<=0 || h<=0 || w>1536 || h>128) return false;
            auto bitmap=std::make_unique<Bitmap>(w,h,PixelFormat32bppPARGB);
            if(bitmap->GetLastStatus()!=Ok) return false;
            {
                Graphics tile(bitmap.get());
                tile.SetTextRenderingHint(TextRenderingHintAntiAlias);
                SolidBrush brush(ink);
                if(tile.DrawString(content.c_str(),static_cast<INT>(content.size()),&raster,PointF(0,0),&brush)!=Ok)
                    return false;
                tile.Flush(FlushIntentionSync);
            }
            if(labelTiles_.size()>=512) labelTiles_.clear();
            at=labelTiles_.emplace(std::move(key),std::move(bitmap)).first;
        }
        const int dx=static_cast<int>(std::lround(x*e[0]+e[4]));
        const int dy=static_cast<int>(std::lround(y*e[3]+e[5]));
        const int w=static_cast<int>(at->second->GetWidth()),h=static_cast<int>(at->second->GetHeight());
        const auto state=g.Save();
        g.ResetTransform();
        g.SetInterpolationMode(InterpolationModeNearestNeighbor);
        g.DrawImage(at->second.get(),Rect(dx,dy,w,h),0,0,w,h,UnitPixel);
        g.Restore(state);
        return true;
    }
    int hudW_=0,hudH_=0;
    uint64_t hudSpriteGeneration_=0;
    void hudImage(Gdiplus::Graphics& g,Gdiplus::Bitmap* image,const Gdiplus::RectF& r) {
        using namespace Gdiplus;
        if(!image) return;
        Matrix t;g.GetTransform(&t);
        REAL e[6];t.GetElements(e);
        if(e[0]<=0.f || e[3]<=0.f || e[1]!=0.f || e[2]!=0.f) {g.DrawImage(image,r);return;}
        const int w=std::max(1,static_cast<int>(std::lround(r.Width*e[0])));
        const int h=std::max(1,static_cast<int>(std::lround(r.Height*e[3])));
        const int x=static_cast<int>(std::lround(r.X*e[0]+e[4]));
        const int y=static_cast<int>(std::lround(r.Y*e[3]+e[5]));
        auto at=std::find_if(hudTiles_.begin(),hudTiles_.end(),[&](const HudTile& b) {
            return b.source==image && b.w==w && b.h==h;
        });
        if(at==hudTiles_.end()) {
            auto tile=std::make_unique<Bitmap>(w,h,PixelFormat32bppPARGB);
            if(tile->GetLastStatus()!=Ok) {g.DrawImage(image,r);return;}
            {
                Graphics prep(tile.get());
                prep.SetCompositingMode(CompositingModeSourceCopy);
                prep.SetInterpolationMode(InterpolationModeBilinear);
                if(prep.DrawImage(image,Rect(0,0,w,h))!=Ok) {g.DrawImage(image,r);return;}
                prep.Flush(FlushIntentionSync);
            }
            if(hudTiles_.size()>=192) hudTiles_.clear();
            hudTiles_.push_back({image,w,h,std::move(tile)});
            at=hudTiles_.end()-1;
        }
        const auto state=g.Save();
        g.ResetTransform();
        g.SetInterpolationMode(InterpolationModeNearestNeighbor);
        g.DrawImage(at->bitmap.get(),Rect(x,y,w,h),0,0,w,h,UnitPixel);
        g.Restore(state);
    }
    std::unique_ptr<Gdiplus::Bitmap> bastion_,incoming_,crest_,sectorCard_,speciesPaintings_,entryGate_;
    std::array<std::unique_ptr<Gdiplus::Bitmap>,3> entryFx_;
    std::array<std::unique_ptr<Gdiplus::Bitmap>,4> themedGates_;
    legionBoundary::Vents boundaryVents_;
    std::array<std::unique_ptr<Gdiplus::Bitmap>,5> anchorVeins_;
    std::array<std::unique_ptr<Gdiplus::Bitmap>,2> anchorRoads_;
    std::array<std::unique_ptr<Gdiplus::Bitmap>,2> terrainFxArt_;
    std::array<std::array<std::unique_ptr<Gdiplus::Bitmap>,8>,2> terrainFxTiles_;
    struct HurricaneTile { std::unique_ptr<Gdiplus::Bitmap> image; int x=0,y=0; };
    std::array<std::array<HurricaneTile,LegionDefense::hurricaneArtFrames>,4> hurricaneArt_,hurricaneMirrored_;

    static void loadHurricaneTiles(Gdiplus::Bitmap& sheet,int page,std::array<HurricaneTile,LegionDefense::hurricaneArtFrames>& normal,
                                   std::array<HurricaneTile,LegionDefense::hurricaneArtFrames>& mirrored) {
        using namespace Gdiplus;
        const Rect area(0,0,1728,930);
        BitmapData input{};
        if(sheet.LockBits(&area,ImageLockModeRead,PixelFormat32bppPARGB,&input)!=Ok) return;
        const auto* pixels=static_cast<const BYTE*>(input.Scan0);
        for(int cell=0;cell<45;++cell) {
            const int index=page*45+cell;
            if(index<15 || index>=LegionDefense::hurricaneArtFrames) continue;
            const int sx=cell%9*192,sy=cell/9*186;
            int minX=192,minY=186,maxX=-1,maxY=-1;
            for(int y=0;y<186;++y) {
                const auto* in=pixels+static_cast<std::ptrdiff_t>(sy+y)*input.Stride+sx*4;
                for(int x=0;x<192;++x) if(in[x*4+3]) {
                    minX=std::min(x,minX);maxX=std::max(x,maxX);
                    minY=std::min(y,minY);maxY=y;
                }
            }
            // The last authored frame is intentionally transparent. Keep a valid empty tile.
            if(maxY<0) minX=minY=maxX=maxY=0;
            minX=std::max(0,minX-1);minY=std::max(0,minY-1);
            maxX=std::min(191,maxX+1);maxY=std::min(185,maxY+1);
            const Rect rect(0,0,maxX-minX+1,maxY-minY+1);
            for(bool flip:{false,true}) {
                auto tile=std::make_unique<Bitmap>(rect.Width,rect.Height,PixelFormat32bppPARGB);
                BitmapData output{};
                if(tile->LockBits(&rect,ImageLockModeWrite,PixelFormat32bppPARGB,&output)!=Ok) continue;
                for(int y=0;y<rect.Height;++y) {
                    const auto* in=pixels+static_cast<std::ptrdiff_t>(sy+minY+y)*input.Stride+(sx+minX)*4;
                    auto* out=static_cast<BYTE*>(output.Scan0)+static_cast<std::ptrdiff_t>(y)*output.Stride;
                    if(!flip) std::memcpy(out,in,static_cast<size_t>(rect.Width)*4);
                    else for(int x=0;x<rect.Width;++x)
                        std::memcpy(out+x*4,in+(rect.Width-1-x)*4,4);
                }
                tile->UnlockBits(&output);
                (flip?mirrored:normal)[index]={std::move(tile),flip?191-maxX:minX,minY};
            }
        }
        sheet.UnlockBits(&input);
    }
    void drawHurricane(Gdiplus::Graphics& g) {
        using namespace Gdiplus;
        const int f=std::clamp(static_cast<int>(run_.hurricaneArtTime()*30.f),0,LegionDefense::hurricaneArtFrames-1);
        if(f<15) return;
        const auto& winds=run_.hurricaneWinds();
        const auto state=g.Save();
        // Upper-road wind is in front of the map, not cut by the terrain's top edge.
        // Keep that extra headroom inside the gap below the header and above the road.
        g.SetClip(Gdiplus::RectF(-edgeHall_,-100.f,LegionDefense::width+2.f*edgeHall_,
                                LegionDefense::height+100.f),CombineModeReplace);
        for(int lane:{2,3,1,0}) {
            const auto& wind=winds[lane];
            if(!wind.live) continue;
            const auto& tile=(lane==0 || lane==3?hurricaneArt_:hurricaneMirrored_)[wind.skin][f];
            if(!tile.image) continue;
            constexpr float width=302.f,k=width/192.f,height=186.f*k;
            const float x=wind.at.x-width*.5f+tile.x*k;
            const float y=wind.at.y+14.f-height*(225.f/248.f)+tile.y*k;
            renderer_.drawLegionBillboard(g,*tile.image,x,y,tile.image->GetWidth()*k,tile.image->GetHeight()*k);
        }
        g.Restore(state);
    }
    void drawTerrainEffects(Gdiplus::Graphics& g,bool front,bool fighting) {
        using namespace Gdiplus;
        using Cue=LegionDefense::TerrainCue;
        const auto drawSprite=[&](int stage,int id,Vec2 pos,float wide,float high,float alpha) {
            if(alpha<=0.f || id<0 || id>=8) return;
            auto* sprite=terrainFxTiles_[stage][id].get();
            if(!sprite) return;
            const float cell=static_cast<float>(sprite->GetWidth()),height=static_cast<float>(sprite->GetHeight());
            const ColorMatrix fade{{{1,0,0,0,0},{0,1,0,0,0},{0,0,1,0,0},{0,0,0,alpha,0},{0,0,0,0,1}}};
            ImageAttributes attributes;attributes.SetColorMatrix(&fade);
            g.DrawImage(sprite,Gdiplus::RectF(pos.x-wide*.5f,pos.y-high*.83f,wide,high),
                0.f,0.f,cell,height,UnitPixel,&attributes);
        };
        if(!front) for(int lane=0;lane<4;++lane) if(run_.terrainActive(lane)) {
            const int skin=run_.terrainSkin(lane)-1;
            if(skin!=2) drawSprite(1,skin,LegionDefense::terrainAnchor(lane),49.f,37.f,.48f);
            const bool primed=skin!=0 || !fighting || run_.world().defenseTerrainGuard(lane);
            drawSprite(1,skin+4,LegionDefense::terrainAnchor(lane,true),43.f,36.f,primed?.58f:.21f);
            if(skin==2) {
                const auto st=LegionDefense::terrainAnchor(lane,true);
                drawSprite(0,2,st-Vec2{0.f,9.f},38.f,48.f,.53f);
                for(int i=0;i<run_.terrainSouls(lane);++i) {
                    const float seed=i*LegionDefense::pi*.5f+clock_*2.6f;
                    drawSprite(1,6,st+Vec2{19.f*std::cos(seed),-14.f+8.f*std::sin(seed)},17.f,18.f,.63f);
                }
            }
        }
        if(!fighting) return;
        for(const auto& fx:run_.terrainEffects()) {
            if(fx.time<=0.f || (fx.cue!=Cue::Warning)!=front) continue;
            const float p=std::clamp(1.f-fx.time/fx.maxTime,0.f,1.f);
            if(fx.cue==Cue::Warning) {
                drawSprite(1,fx.sprite,fx.at,91.f+30.f*p,57.f+18.f*p,.32f+.55f*p);
            } else if(fx.cue==Cue::Flight) {
                for(int i=2;i>=0;--i) {
                    const float q=std::max(0.f,p-i*.085f);
                    const auto pos=fx.at+(fx.to-fx.at)*q-Vec2{0.f,48.f*q*(1.f-q)};
                    drawSprite(i?1:0,6,pos,24.f-i*4.f,26.f-i*5.f,.82f-i*.23f);
                }
            } else {
                const float reveal=std::min(1.f,p*9.f+.34f);
                const float ease=1.f-(1.f-p)*(1.f-p);
                const float alpha=reveal*(1.f-std::pow(p,1.8f))*.80f;
                const float wide=(fx.sprite==1 || fx.sprite==5 || fx.sprite==7?136.f:108.f);
                const float high=fx.sprite==0?155.f:fx.sprite==2 || fx.sprite==6?91.f:110.f;
                drawSprite(0,fx.sprite,fx.at,wide*(.88f+.16f*ease),high*(.62f+.43f*ease),alpha);
                if(p>.28f) {
                    const float tail=(p-.28f)/.72f;
                    drawSprite(1,fx.sprite,fx.at-Vec2{0.f,11.f*tail},wide*(.92f+.22f*tail),high*.60f,
                        .50f*std::sin(tail*LegionDefense::pi));
                }
            }
        }
    }

    void drawAnchorVeins(Gdiplus::Graphics& g) {
        using namespace Gdiplus;
        constexpr float facingX[]={1.f,-1.f,-1.f,1.f};
        constexpr float facingY[]={1.f,1.f,-1.f,-1.f};
        // The vein follows the living anchor of the sector. A breach leaves the dead link dark.
        const auto& owners=run_.owners();
        for(int i=0;i<4;++i) {
            const bool broken=run_.regions()[i].broken;
            const int sponsor=broken?owners[i*2]:i;
            const int skin=sponsor>=0?terrainKeys_[sponsor]:0;
            if(skin<0 || skin>=static_cast<int>(anchorVeins_.size()) || !anchorVeins_[skin]) continue;
            const auto begin=LegionDefense::center+Vec2{facingX[i]*44.f,facingY[i]*24.f};
            const auto tip=LegionDefense::center+Vec2{facingX[i]*356.f,facingY[i]*(i>=2?174.f:159.f)};
            const auto delta=tip-begin;
            const float len=delta.length();
            const auto state=g.Save();
            g.TranslateTransform(begin.x,begin.y);
            g.RotateTransform(std::atan2(delta.y,delta.x)*180.f/LegionDefense::pi);
            g.DrawImage(anchorVeins_[skin].get(),Gdiplus::RectF(0.f,-15.f,len*(broken?.72f:1.f),30.f));
            g.Restore(state);
        }
    }
    struct EntryBurst { int order=-1; float elapsed=1.f; };
    std::array<EntryBurst,LegionDefense::sectors> entryBursts_{};
    void stepBattle(float dt) {
        using Phase=LegionDefense::Phase;
        const auto phase=run_.phase();
        const auto wave=run_.wave();
        std::array<int,LegionDefense::sectors> before{};
        for(size_t i=0;i<before.size();++i) before[i]=run_.regions()[i].spawned;
        run_.tick(dt);
        if(phase!=Phase::Fighting || run_.phase()!=Phase::Fighting || run_.wave()!=wave) {
            entryBursts_={};return;
        }
        for(size_t i=0;i<before.size();++i) {
            auto& gate=entryBursts_[i];
            gate.elapsed=std::min(1.f,gate.elapsed+dt);
            if(run_.regions()[i].spawned>before[i])
                gate={run_.regions()[i].spawned-1,0.f};
        }
    }
    std::unique_ptr<Gdiplus::FontFamily> fontFamily_;
    std::array<std::unique_ptr<Gdiplus::Font>,64> fonts_{};
    std::array<int,4> terrainKeys_{};
    std::array<int,8> terrainOwners_{};
    bool artLoaded_=false;
    std::vector<std::pair<Gdiplus::RectF,int>> chips_;
    Gdiplus::RectF action_{},windowButton_{},hurricaneButton_{};
    std::array<Gdiplus::RectF,4> posts_{},details_{},quickNext_{};
    std::array<int,4> quickSlot_{{-1,-1,-1,-1}};
    std::array<Gdiplus::RectF,5> inspectButtons_{};
    int inspecting_=-1,inspectDragon_=0,inspectPage_=0;
    size_t inspectCount_=0,inspectPages_=0;
    enum class EnemyBadge { Regular, Swift, Heavy, Ranged, Leaper, Boss, Hunter, Siege, BrokenSiege };
    struct IntelMob { EnemyKind kind{}; EnemyBadge badge{}; int count=0; };
    struct EnemyTip {
        Gdiplus::RectF hit;
        std::wstring title;
        std::vector<std::wstring> lines;
        Gdiplus::Color ink;
    };
    Gdiplus::PointF enemyPointer_{};
    bool enemyPointerInside_=false, enemyTipDrawn_=false;
    std::vector<EnemyTip> enemyTips_;
    static EnemyBadge enemyBadge(EnemyKind kind) {
        const auto& def=enemyDef(kind);
        if(def.role==EnemyRole::Boss) return EnemyBadge::Boss;
        if(def.attack.kind==EnemyAttackKind::Shot) return EnemyBadge::Ranged;
        if(def.attack.kind==EnemyAttackKind::Lunge) return EnemyBadge::Leaper;
        if(def.key=="ogre") return EnemyBadge::Heavy;
        if(def.key=="goblin") return EnemyBadge::Swift;
        return EnemyBadge::Regular;
    }
    static int badgePriority(EnemyBadge badge) {
        return badge==EnemyBadge::Siege?12:badge==EnemyBadge::Hunter?11:
               badge==EnemyBadge::Boss?10:badge==EnemyBadge::BrokenSiege?4:static_cast<int>(badge);
    }
    static const wchar_t* badgeName(EnemyBadge badge) {
        switch(badge) {
        case EnemyBadge::Swift: return L"속공";
        case EnemyBadge::Heavy: return L"중장갑";
        case EnemyBadge::Ranged: return L"원거리";
        case EnemyBadge::Leaper: return L"도약";
        case EnemyBadge::Boss: return L"보스";
        case EnemyBadge::Hunter: return L"용 사냥꾼";
        case EnemyBadge::Siege: return L"공성 갑옷";
        case EnemyBadge::BrokenSiege: return L"갑옷 파괴";
        default: return L"일반";
        }
    }
    static const wchar_t* badgeDetail(EnemyBadge badge) {
        switch(badge) {
        case EnemyBadge::Swift: return L"빠르게 접근해 방어선에 압박을 가해.";
        case EnemyBadge::Heavy: return L"높은 체력으로 앞줄에서 피해를 버텨.";
        case EnemyBadge::Ranged: return L"거리를 두고 예고 후 투사체를 발사해.";
        case EnemyBadge::Leaper: return L"착지 지점을 예고한 뒤 뛰어들어 공격해.";
        case EnemyBadge::Boss: return L"끌어당길 수 없어. 돌파 시 거점 내구도 −5.";
        case EnemyBadge::Hunter: return L"거점 대신 드래곤을 추적해. 허리케인에 끌려가지 않아.";
        case EnemyBadge::Siege: return L"일반 피해를 크게 줄여. 허리케인으로 갑옷 파괴 · 돌파 시 −4.";
        case EnemyBadge::BrokenSiege: return L"갑옷이 파괴되어 피해 감소가 사라졌어. 돌파 시 −4.";
        default: return L"진입로를 따라서 중앙 거점으로 접근해.";
        }
    }
    static Gdiplus::Color badgeInk(EnemyBadge badge) {
        using Gdiplus::Color;
        switch(badge) {
        case EnemyBadge::Siege: return Color(255,255,184,88);
        case EnemyBadge::Boss: return Color(255,252,139,109);
        case EnemyBadge::Hunter: return Color(255,225,162,255);
        case EnemyBadge::BrokenSiege: return Color(255,194,164,128);
        case EnemyBadge::Heavy: return Color(255,210,188,143);
        case EnemyBadge::Ranged: return Color(255,143,216,243);
        case EnemyBadge::Leaper: return Color(255,145,228,194);
        case EnemyBadge::Swift: return Color(255,226,224,145);
        default: return Color(255,199,211,210);
        }
    }
    static std::wstring mobName(const IntelMob& m) {
        return m.badge==EnemyBadge::Hunter?std::wstring(L"용 사냥꾼"):widen(enemyDef(m.kind).name);
    }
    std::pair<std::vector<IntelMob>,std::vector<IntelMob>> collectEnemyIntel(int lane,bool deploy) const {
        std::pair<std::vector<IntelMob>,std::vector<IntelMob>> mobs;
        const auto add=[](std::vector<IntelMob>& list,EnemyKind kind,EnemyBadge badge) {
            auto at=std::find_if(list.begin(),list.end(),[&](const IntelMob& m){return m.kind==kind && m.badge==badge;});
            if(at==list.end()) list.push_back({kind,badge,1});
            else ++at->count;
        };
        if(!deploy) for(const auto& e:run_.world().enemies()) {
            if(!e.alive || (e.defenseLane>=0?e.defenseLane:World::defenseHalf(e.pos,LegionDefense::center)/2)!=lane) continue;
            const auto badge=e.defenseHunter?EnemyBadge::Hunter:e.defenseSiege?
                (e.defenseSiegeCracked?EnemyBadge::BrokenSiege:EnemyBadge::Siege):enemyBadge(e.kind);
            add(mobs.first,e.kind,badge);
        }
        const auto& sector=run_.regions()[lane];
        for(int j=deploy?0:sector.spawned;j<(deploy?run_.planned(lane):sector.quota);++j) {
            const auto kind=run_.arrivalKind(lane,j);
            const auto badge=run_.arrival(lane,j)==LegionDefense::Arrival::Hunter?EnemyBadge::Hunter:
                             run_.siegeArrival(lane,j)?EnemyBadge::Siege:enemyBadge(kind);
            add(mobs.second,kind,badge);
        }
        const auto sort=[](std::vector<IntelMob>& list) {
            std::stable_sort(list.begin(),list.end(),[](const IntelMob& a,const IntelMob& b){
                return badgePriority(a.badge)>badgePriority(b.badge);
            });
        };
        sort(mobs.first);sort(mobs.second);
        return mobs;
    }
    void enemyHoverMove(float x,float y) {
        const auto over=[&](const EnemyTip& t,Gdiplus::PointF pt) {
            return t.hit.Contains(Gdiplus::PointF((pt.X-offX_)/zoom_-panelShift_,(pt.Y-offY_)/zoom_));
        };
        const auto old=enemyPointer_;
        enemyPointer_={x,y};
        const bool wasInside=enemyPointerInside_;
        enemyPointerInside_=true;
        if(hwnd_ && !potionShop_.opened() && std::any_of(enemyTips_.begin(),enemyTips_.end(),
                [&](const EnemyTip& t){return over(t,enemyPointer_) || (wasInside && over(t,old));}))
            InvalidateRect(hwnd_,nullptr,FALSE);
    }
    void enemyHoverLeave() {
        enemyPointerInside_=false;
        if(hwnd_ && enemyTipDrawn_) InvalidateRect(hwnd_,nullptr,FALSE);
    }
    template<class Fill,class Label> void drawEnemyTip(Gdiplus::Graphics& g,const Fill& fill,const Label& label) {
        using namespace Gdiplus;
        enemyTipDrawn_=false;
        if(!enemyPointerInside_ || potionShop_.opened()) return;
        const PointF mouse((enemyPointer_.X-offX_)/zoom_-panelShift_,(enemyPointer_.Y-offY_)/zoom_);
        const auto tip=std::find_if(enemyTips_.begin(),enemyTips_.end(),[&](const EnemyTip& t){return t.hit.Contains(mouse);});
        if(tip==enemyTips_.end()) return;
        const EnemyTip& hovered=*tip;
        constexpr float w=300.f;
        std::vector<std::wstring> text;
        for(const auto& line:hovered.lines) {
            size_t start=0;
            while(start<line.size()) {
                size_t end=start;
                float units=0.f;
                for(;end<line.size();++end) {
                    units+=line[end]<128?.55f:1.f;
                    if(units>21.f) break;
                }
                if(end<line.size()) {
                    const auto gap=line.rfind(L' ',end);
                    if(gap!=std::wstring::npos && gap>start+8) end=gap;
                }
                text.push_back(line.substr(start,end-start));
                start=end;
                while(start<line.size() && line[start]==L' ') ++start;
            }
        }
        const float h=43.f+21.f*text.size();
        const float right=std::min(hovered.hit.X-9.f,691.f)+panelShift_;
        const float x=std::max(12.f,right-w);
        const float y=std::clamp(hovered.hit.Y,89.f,701.f-h);
        fill({x+4.f,y+5.f,w,h},Color(190,4,7,8));
        fill({x,y,w,h},Color(252,23,27,30));
        Pen border(Color(255,121,104,78),1.f);
        g.DrawRectangle(&border,Gdiplus::RectF(x,y,w,h));
        fill({x,y,3.f,h},hovered.ink);
        label(hovered.title,x+12.f,y+7.f,15,hovered.ink,true);
        fill({x+12.f,y+34.f,w-24.f,1.f},Color(140,125,108,83));
        for(size_t j=0;j<text.size();++j)
            label(text[j],x+12.f,y+38.f+21.f*j,12,Color(255,237,228,209));
        enemyTipDrawn_=true;
    }
    void openIntel(int sector,int slot=-1) {
        inspecting_=sector;inspectDragon_=inspectPage_=0;
        if(slot>=0) {
            for(int i=0;i<slot;++i) if(run_.slotSector(static_cast<size_t>(i))==sector) ++inspectDragon_;
        }
        if(hwnd_) InvalidateRect(hwnd_,nullptr,FALSE);
    }
    static constexpr float mapScale_=.65f, viewportX_=26.f, mapY_=147.f;
    static constexpr float edgeHall_=LegionDefense::presentationMargin;
    static constexpr float mapX_=viewportX_+edgeHall_*mapScale_;
    static constexpr float mapWidth_=(LegionDefense::width+2.f*edgeHall_)*mapScale_;
    static constexpr float panelShift_=mapWidth_-630.f;
    int selected_=-1;
    float accumulator_=0.f,clock_=0.f,zoom_=1.f,offX_=0.f,offY_=0.f;
    bool paused_=false,fullFx_=false,fullscreen_=false,sizing_=false;
    LONG_PTR windowedStyle_=0;
    WINDOWPLACEMENT windowedPlacement_{sizeof(WINDOWPLACEMENT)};
    void applyMinimumTrack(HWND window,MINMAXINFO& info) const {
        if(fullscreen_) return;
        // Use client minimums, not fixed frame sizes; a small screen can still fit the window.
        RECT size{0,0,1140,545};
        AdjustWindowRectEx(&size,static_cast<DWORD>(GetWindowLongPtrW(window,GWL_STYLE)),FALSE,
                           static_cast<DWORD>(GetWindowLongPtrW(window,GWL_EXSTYLE)));
        LONG w=size.right-size.left,h=size.bottom-size.top;
        MONITORINFO monitor{sizeof(MONITORINFO)};
        if(GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&monitor)) {
            w=std::min(w,monitor.rcWork.right-monitor.rcWork.left);
            h=std::min(h,monitor.rcWork.bottom-monitor.rcWork.top);
        }
        info.ptMinTrackSize.x=std::max(info.ptMinTrackSize.x,w);
        info.ptMinTrackSize.y=std::max(info.ptMinTrackSize.y,h);
    }
    void toggleFullscreen() {
        if(!hwnd_) return;
        if(!fullscreen_) {
            MONITORINFO monitor{sizeof(MONITORINFO)};
            WINDOWPLACEMENT placement{sizeof(WINDOWPLACEMENT)};
            if(!GetMonitorInfoW(MonitorFromWindow(hwnd_,MONITOR_DEFAULTTONEAREST),&monitor) ||
               !GetWindowPlacement(hwnd_,&placement)) return;
            // Visibility is preserved by style; min/max is restored by WINDOWPLACEMENT, not style bits.
            windowedStyle_=GetWindowLongPtrW(hwnd_,GWL_STYLE)&~static_cast<LONG_PTR>(WS_MINIMIZE|WS_MAXIMIZE);
            windowedPlacement_=placement;
            if(IsZoomed(hwnd_)) ShowWindow(hwnd_,SW_RESTORE);
            fullscreen_=true;
            const auto borderless=(windowedStyle_&~static_cast<LONG_PTR>(WS_OVERLAPPEDWINDOW))|
                                  static_cast<LONG_PTR>(WS_POPUP);
            SetWindowLongPtrW(hwnd_,GWL_STYLE,borderless);
            const RECT screen=monitor.rcMonitor;
            if(!SetWindowPos(hwnd_,HWND_TOP,screen.left,screen.top,screen.right-screen.left,
                             screen.bottom-screen.top,SWP_FRAMECHANGED|SWP_NOOWNERZORDER))
                restoreWindowMode();
        } else restoreWindowMode();
        InvalidateRect(hwnd_,nullptr,FALSE);
        UpdateWindow(hwnd_);
    }
    void restoreWindowMode() {
        fullscreen_=false;
        SetWindowLongPtrW(hwnd_,GWL_STYLE,windowedStyle_);
        SetWindowPlacement(hwnd_,&windowedPlacement_);
        SetWindowPos(hwnd_,nullptr,0,0,0,0,
                     SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOOWNERZORDER|SWP_FRAMECHANGED);
    }
    void pauseWhenHidden() {
        if(run_.phase()!=LegionDefense::Phase::Fighting) return;
        paused_=true;
        accumulator_=0.f;
    }
    static LRESULT CALLBACK proc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
        auto* self=reinterpret_cast<LegionDefenseWindow*>(GetWindowLongPtrW(h,GWLP_USERDATA));
        if(msg==WM_NCCREATE) {
            self=static_cast<LegionDefenseWindow*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));
            self->hwnd_=h;
        }
        if(!self) return DefWindowProcW(h,msg,wp,lp);
        switch(msg) {
            case WM_ERASEBKGND:return 1;
            case WM_GETMINMAXINFO:
                self->applyMinimumTrack(h,*reinterpret_cast<MINMAXINFO*>(lp));return 0;
            case WM_SIZE:
                if(wp==SIZE_MINIMIZED) self->pauseWhenHidden();
                InvalidateRect(h,nullptr,FALSE);return 0;
            case WM_SHOWWINDOW:
                if(!wp) self->pauseWhenHidden();
                break;
            case WM_ENTERSIZEMOVE:
                self->sizing_=true; self->accumulator_=0.f;return 0;
            case WM_EXITSIZEMOVE:
                self->sizing_=false;
                RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW);return 0;
            case WM_PAINT:self->paint(h);return 0;
            case WM_MOUSEMOVE: {
                if(!self->enemyPointerInside_) {
                    TRACKMOUSEEVENT track{sizeof(TRACKMOUSEEVENT),TME_LEAVE,h,0};
                    TrackMouseEvent(&track);
                }
                self->enemyHoverMove(static_cast<short>(LOWORD(lp)),static_cast<short>(HIWORD(lp)));return 0;
            }
            case WM_MOUSELEAVE:self->enemyHoverLeave();return 0;
            case WM_LBUTTONUP:
                self->click(static_cast<short>(LOWORD(lp)),static_cast<short>(HIWORD(lp)));return 0;
            case WM_KEYDOWN:
                if(lp & (1ll<<30)) return 0;
                if(wp==VK_ESCAPE && self->potionShop_.dismiss()) InvalidateRect(h,nullptr,FALSE);
                else if(wp==VK_ESCAPE) {
                    if(self->fullscreen_) self->toggleFullscreen(); else self->close();
                } else if(wp==VK_F11) self->toggleFullscreen();
                else if(wp==VK_SPACE) self->pressMain();
                else if(wp=='H') self->pressHurricane();
                else if(wp=='P' && self->potionShop_.toggle(self->run_)) InvalidateRect(h,nullptr,FALSE);
                else if(wp=='F') {self->fullFx_=!self->fullFx_;InvalidateRect(h,nullptr,FALSE);}
                return 0;
            case WM_NCDESTROY:
                self->hwnd_=nullptr;self->back_.reset();self->atlas_.reset();self->terrain_.reset();
                self->mapSample_.reset();self->fieldPanel_.reset();self->artLoaded_=false;
                self->boundaryVents_.reset();
                self->terrainOnScreen_.reset();self->hudTiles_.clear();self->labelTiles_.clear();self->anchorVeins_={};self->anchorRoads_={};self->terrainFxArt_={};
                self->bastion_.reset();self->incoming_.reset();self->crest_.reset();self->sectorCard_.reset();self->speciesPaintings_.reset();
                self->entryGate_.reset();self->themedGates_={};self->entryFx_={};self->entryBursts_={};
                self->hurricaneArt_={};self->hurricaneMirrored_={};self->terrainFxTiles_={};
                self->enemyPointerInside_=false;self->enemyTips_.clear();
                for(auto& f:self->fonts_) f.reset();self->fontFamily_.reset();self->renderer_.shutdown();self->sprites_=nullptr;self->potionShop_.reset();
                SetWindowLongPtrW(h,GWLP_USERDATA,0);
                return DefWindowProcW(h,msg,wp,lp);
        }
        return DefWindowProcW(h,msg,wp,lp);
    }
    void pressMain() {
        const auto p=run_.phase();
        if(p==LegionDefense::Phase::Deploy) {run_.start();selected_=-1;}
        else if(p==LegionDefense::Phase::Fighting) {
            paused_=!paused_;accumulator_=0.f;
        }
        else {run_.reset(roster_);selected_=-1;paused_=false;inspecting_=-1;quickSlot_.fill(-1);}
        InvalidateRect(hwnd_,nullptr,FALSE);
    }
    void pressHurricane() {
        if(!paused_ && !sizing_ && !potionShop_.opened() && run_.castHurricane())
            if(hwnd_) InvalidateRect(hwnd_,nullptr,FALSE);
    }
    void click(float x,float y) {
        const Gdiplus::PointF canvas((x-offX_)/zoom_,(y-offY_)/zoom_);
        const Gdiplus::PointF p(canvas.X-panelShift_,canvas.Y);
        if(potionShop_.click(run_,canvas)) {if(hwnd_) InvalidateRect(hwnd_,nullptr,FALSE);return;}
        if(windowButton_.Contains(canvas)) {toggleFullscreen();return;}
        if(action_.Contains(canvas)) {pressMain();return;}
        if(hurricaneButton_.Contains(canvas)) {pressHurricane();return;}
        const auto phase=run_.phase();
        const bool deploy=phase==LegionDefense::Phase::Deploy;
        if(!deploy && phase!=LegionDefense::Phase::Fighting) return;
        if(inspecting_>=0) {
            for(int i=0;i<5;++i) if(inspectButtons_[i].Contains(p)) {
                if(i==0) inspecting_=-1;
                if(i==1 || i==2) {
                    inspectDragon_=std::clamp(inspectDragon_+(i==1?-1:1),0,std::max(0,static_cast<int>(inspectCount_)-1));
                    inspectPage_=0;
                }
                if(i==3 || i==4) inspectPage_=std::clamp(inspectPage_+(i==3?-1:1),0,std::max(0,static_cast<int>(inspectPages_)-1));
                if(hwnd_) InvalidateRect(hwnd_,nullptr,FALSE);
                return;
            }
            return;
        }
        for(int i=0;i<4;++i) if(deploy && posts_[i].Contains(p)) {
            using P=LegionDefense::Post;
            run_.setPost(i,run_.post(i)==P::Hold?P::Intercept:P::Hold);
            selected_=-1;
            if(hwnd_) InvalidateRect(hwnd_,nullptr,FALSE);
            return;
        }
        if(!deploy) for(int sector=0;sector<4;++sector) if(quickNext_[sector].Contains(p)) {
            auto& pick=quickSlot_[sector];
            const int n=static_cast<int>(run_.lineup().size());
            for(int step=1;step<=n;++step) {
                const int next=(std::max(0,pick)+step)%n;
                if(run_.slotSector(static_cast<size_t>(next))!=sector) continue;
                pick=next;break;
            }
            if(hwnd_) InvalidateRect(hwnd_,nullptr,FALSE);
            return;
        }
        for(const auto& [rect,i]:chips_) if(rect.Contains(p)) {
            if(deploy) chooseDragon(i);
            else openIntel(run_.slotSector(static_cast<size_t>(i)),i);
            return;
        }
        for(int i=0;i<4;++i) if(details_[i].Contains(p)) {openIntel(i);return;}
        if(!deploy) return;
        const Vec2 board{(canvas.X-mapX_)/mapScale_,(canvas.Y-mapY_)/mapScale_};
        if(board.x<0.f || board.x>LegionDefense::width || board.y<0.f || board.y>LegionDefense::height) return;
        int nearest=-1;
        float reach=46.f;
        for(size_t slot=0;slot<run_.lineup().size();++slot) {
            const auto* actor=run_.actor(run_.lineup()[slot]);
            if(!actor || !actor->alive) continue;
            const float d=distance(board,actor->pos-Vec2{0.f,15.f});
            if(d<reach) {reach=d;nearest=static_cast<int>(slot);}
        }
        if(nearest>=0) chooseDragon(nearest);
    }
    void chooseDragon(int slot) {
        if(selected_<0) selected_=slot;
        else {
            if(selected_!=slot) run_.swapSlots(static_cast<size_t>(selected_),static_cast<size_t>(slot));
            selected_=-1;
        }
        if(hwnd_) InvalidateRect(hwnd_,nullptr,FALSE);
    }
    void paint(HWND h) {
        using namespace Gdiplus;
        PAINTSTRUCT ps{};HDC dc=BeginPaint(h,&ps);
        RECT rc{};GetClientRect(h,&rc);
        const int w=rc.right,hp=rc.bottom;
        if(w>0 && hp>0 && sprites_) {
            if(back_.resize(dc,w,hp)) {
                GdiFlush();  // A batched GDI blit may still reference the shared DIB pixels.
                {Graphics canvas(back_.image.get());draw(canvas,w,hp);canvas.Flush(FlushIntentionSync);}
                const auto& r=ps.rcPaint;
                BitBlt(dc,r.left,r.top,r.right-r.left,r.bottom-r.top,back_.dc,r.left,r.top,SRCCOPY);
            } else {
                // Resource-exhaustion fallback. Keep the normal path byte-for-byte software art.
                Graphics canvas(dc);draw(canvas,w,hp);
            }
        }
        EndPaint(h,&ps);
    }
    static int biome(const DragonRecord& r) {
        const auto& key=speciesDef(r.species).key;
        return key=="steel_dragon"?1:key=="demon"?2:key=="revenant"?3:key=="shadow"?4:0;
    }
    void updateTerrain() {
        using namespace Gdiplus;
        std::array<int,4> keys{};
        for(int i=0;i<4;++i) if(const int id=run_.terrainIndex(i);id>=0) keys[i]=biome(run_.roster()[id]);
        const auto& owners=run_.owners();
        if(terrain_ && keys==terrainKeys_ && owners==terrainOwners_) return;
        terrainKeys_=keys;terrainOwners_=owners;terrain_.reset();terrainOnScreen_.reset();
        if(!artLoaded_ && sprites_) {
            artLoaded_=true;
            boundaryVents_.prepare();
            atlas_=sprites_->loadLegionTerrain();
            speciesPaintings_=sprites_->loadLegionSpeciesPaintings();
            terrainFxArt_[0]=sprites_->loadLegionHud("terrain_active");
            terrainFxArt_[1]=sprites_->loadLegionHud("terrain_trace");
            for(int stage=0;stage<2;++stage) if(auto* sheet=terrainFxArt_[stage].get()) {
                const int w=static_cast<int>(sheet->GetWidth()/8),h=static_cast<int>(sheet->GetHeight());
                for(int i=0;i<8;++i) terrainFxTiles_[stage][i].reset(sheet->Clone(
                    Rect(i*w,0,w,h),PixelFormat32bppPARGB));
            }
            constexpr const char* hurricaneKeys[]={"steel_dragon","demon","revenant","shadow"};
            for(int i=0;i<4;++i) for(int page=0;page<(LegionDefense::hurricaneArtFrames+44)/45;++page) {
                auto sheet=sprites_->loadLegionHud("hurricane_"+std::string(hurricaneKeys[i])+
                                                 "_"+std::to_string(page+1));
                if(!sheet || sheet->GetWidth()!=1728 || sheet->GetHeight()!=930) continue;
                loadHurricaneTiles(*sheet,page,hurricaneArt_[i],hurricaneMirrored_[i]);
            }
            anchorRoads_[0]=sprites_->loadLegionHud("road_foundry");
            anchorRoads_[1]=sprites_->loadLegionHud("road_abyss");
            bastion_=sprites_->loadLegionHud("anchor_relic");
            if(!bastion_) bastion_=sprites_->loadLegionHud("bastion");
            if(auto vein=sprites_->loadLegionHud("anchor_vein")) {
                constexpr float rgb[][3]={{.65f,.56f,.42f},{1.f,.64f,.29f},
                    {1.f,.33f,.48f},{.33f,.90f,.74f},{.72f,.44f,1.f}};
                for(size_t i=0;i<anchorVeins_.size();++i) {
                    auto tile=std::make_unique<Bitmap>(256,48,PixelFormat32bppPARGB);
                    if(tile->GetLastStatus()!=Ok) continue;
                    Graphics painter(tile.get());
                    const ColorMatrix tint{{{rgb[i][0],0,0,0,0},{0,rgb[i][1],0,0,0},
                        {0,0,rgb[i][2],0,0},{0,0,0,.74f,0},{0,0,0,0,1}}};
                    ImageAttributes attrs;attrs.SetColorMatrix(&tint);
                    if(painter.DrawImage(vein.get(),Gdiplus::Rect(0,0,256,48),0,0,vein->GetWidth(),
                            vein->GetHeight(),UnitPixel,&attrs)==Ok) anchorVeins_[i]=std::move(tile);
                }
            }
            incoming_=sprites_->loadLegionHud("incoming");
            entryGate_=sprites_->loadLegionHud("entry_gate");
            const char* gateKeys[]={"entry_foundry","entry_abyss","entry_bone","entry_shadow"};
            for(int i=0;i<4;++i) themedGates_[i]=sprites_->loadLegionHud(gateKeys[i]);
            entryFx_[0]=sprites_->loadLegionHud("entry_charge");
            entryFx_[1]=sprites_->loadLegionHud("entry_flash");
            entryFx_[2]=sprites_->loadLegionHud("entry_embers");
            crest_=sprites_->loadLegionHud("anchor_crest");
            if(!crest_) crest_=sprites_->loadLegionHud("crest");
            if(auto card=sprites_->loadLegionHud("sector_card")) {
                sectorCard_=std::make_unique<Bitmap>(325,102,PixelFormat32bppPARGB);
                Graphics layer(sectorCard_.get());
                layer.SetInterpolationMode(InterpolationModeHighQualityBicubic);
                layer.DrawImage(card.get(),0,0,325,102);
            }
            if(auto panel=sprites_->loadLegionFieldPanel()) {
                fieldPanel_=std::make_unique<Bitmap>(376,617,PixelFormat32bppPARGB);
                Graphics layer(fieldPanel_.get());
                layer.SetInterpolationMode(InterpolationModeHighQualityBicubic);
                layer.DrawImage(panel.get(),0,0,376,617);
            }
            if(auto painting=sprites_->loadLegionMapPainting();painting && atlas_) {
                const int n=static_cast<int>(atlas_->GetHeight());
                mapSample_=std::make_unique<Bitmap>(n,n,PixelFormat32bppARGB);
                Graphics layer(mapSample_.get());
                layer.SetInterpolationMode(InterpolationModeHighQualityBicubic);
                const float size=static_cast<float>(std::min(painting->GetWidth(),painting->GetHeight()));
                layer.DrawImage(painting.get(),Gdiplus::RectF(0,0,float(n),float(n)),
                    (painting->GetWidth()-size)*.5f,(painting->GetHeight()-size)*.5f,size,size,UnitPixel);
            }
        }
        if(!atlas_) return;
        const int n=static_cast<int>(atlas_->GetHeight());
        if(n<32 || atlas_->GetWidth()!=static_cast<UINT>(n*5)) return;
        // Extend the painted terrain at the edges without changing the scale of the playable art.
        const int bodyWidth=n*2;
        const int apronPixels=std::max(1,static_cast<int>(n*edgeHall_/LegionDefense::height+.5f));
        const int rasterWidth=bodyWidth+2*apronPixels;
        auto dest=std::make_unique<Bitmap>(rasterWidth,n,PixelFormat32bppPARGB);
        Rect sourceRect(0,0,n*5,n),targetRect(0,0,rasterWidth,n),matteRect(0,0,n,n);
        BitmapData src{},dst{},art{},biomes{};
        struct RoadArt { BitmapData pixels{}; int w=0,h=0; bool locked=false; };
        std::array<RoadArt,2> joins{};
        if(atlas_->LockBits(&sourceRect,ImageLockModeRead,PixelFormat32bppARGB,&src)!=Ok) return;
        if(dest->LockBits(&targetRect,ImageLockModeWrite,PixelFormat32bppPARGB,&dst)!=Ok) {atlas_->UnlockBits(&src);return;}
        for(size_t i=0;i<joins.size();++i) if(auto* bitmap=anchorRoads_[i].get()) {
            auto& tile=joins[i];
            tile.w=static_cast<int>(bitmap->GetWidth());tile.h=static_cast<int>(bitmap->GetHeight());
            const Rect area(0,0,tile.w,tile.h);
            tile.locked=tile.w>1 && tile.h>1 &&
                bitmap->LockBits(&area,ImageLockModeRead,PixelFormat32bppARGB,&tile.pixels)==Ok;
        }
        const bool painted=mapSample_ && mapSample_->LockBits(&matteRect,ImageLockModeRead,PixelFormat32bppARGB,&art)==Ok;
        const int biomeW=speciesPaintings_?static_cast<int>(speciesPaintings_->GetWidth()/4):0;
        const int biomeH=speciesPaintings_?static_cast<int>(speciesPaintings_->GetHeight()):0;
        const Rect fullAtlas(0,0,4*biomeW,biomeH);
        const bool speciesArt=biomeW>1 && biomeH>1 &&
            speciesPaintings_->GetWidth()==static_cast<UINT>(4*biomeW) &&
            speciesPaintings_->LockBits(&fullAtlas,ImageLockModeRead,PixelFormat32bppARGB,&biomes)==Ok;
        // Atlas tiles share a horizontal road and the same outside-to-bastion coordinate convention.
        // These samples are the painted centerline at x=0, 25%, 50%, 75%, 100% of each tile.
        constexpr float paintedRoad[4][5]={
            {.459f,.460f,.459f,.456f,.455f}, {.458f,.457f,.455f,.455f,.457f},
            {.462f,.461f,.460f,.461f,.464f}, {.467f,.466f,.464f,.464f,.467f}
        };
        // The X knots align painted landmarks with LegionDefense::terrainAnchor.
        constexpr float paintedLandmarks[4][2]={
            {.462f,.785f}, {.457f,.843f}, {.443f,.833f}, {.370f,.790f}
        };
        constexpr float outerU=1.f-404.f/(LegionDefense::width*.5f);
        constexpr float innerU=1.f-158.f/(LegionDefense::width*.5f);
        constexpr float tint[5][3]={{0,0,0},{-16,0,30},{-9,-20,28},{8,16,-11},{25,3,-13}};
        constexpr float banners[4][3]={{64,154,243},{105,136,226},{171,195,105},{218,160,149}};
        // Project the authored lanes onto the simulation routes, cached until terrain changes.
        struct JoinColumn {
            float worldX=0.f,upper=0.f,lower=0.f,fade=0.f;
            int upperTheme=0,lowerTheme=0;
            legionBoundary::Seam seam{};
        };
        std::vector<JoinColumn> roads(rasterWidth);
        for(int x=0;x<rasterWidth;++x) {
            auto& col=roads[x];
            const float dx=(x-apronPixels+.5f)*2/bodyWidth-1.f;
            const bool right=dx>=0.f;
            const int upper=right?3:2,lower=right?0:1;
            const float outward=std::abs(dx)*LegionDefense::width*.5f;
            col.worldX=outward;
            col.seam=legionBoundary::fracture(dx*LegionDefense::width*.5f,false);
            col.upper=LegionDefense::route(upper,0,outward).y;
            col.lower=LegionDefense::route(lower,0,outward).y;
            col.upperTheme=keys[upper];col.lowerTheme=keys[lower];
            const float f=std::clamp((640.f-outward)/178.f,0.f,1.f);
            col.fade=f*f*(3.f-2.f*f);
        }
        for(int y=0;y<n;++y) {
            const float worldY=(y+.5f)*LegionDefense::height/n;
            const float seamY=worldY-LegionDefense::center.y;
            const auto uprift=legionBoundary::fracture(seamY,true);
            const auto* in=static_cast<const BYTE*>(src.Scan0)+y*src.Stride;
            const auto* matte=painted?static_cast<const BYTE*>(art.Scan0)+y*art.Stride:nullptr;
            auto* out=static_cast<BYTE*>(dst.Scan0)+y*dst.Stride;
            for(int x=0;x<rasterWidth;++x) {
                const float dx=(x-apronPixels+.5f)*2/bodyWidth-1.f,dy=(y+.5f)*2/n-1.f;
                const float artworkX=std::clamp(std::abs(dx)>1.f?(dx<0.f?-2.f-dx:2.f-dx):dx,-1.f,1.f);
                const int baseX=std::clamp(static_cast<int>((artworkX+1.f)*n*.5f),0,n-1);
                const float apron=std::clamp(std::max(0.f,std::abs(dx)-1.f)*LegionDefense::width*.5f/edgeHall_,0.f,1.f);
                const float outerX=(x+.5f)*2/rasterWidth-1.f;
                const float r=std::hypot(dx*1.45f,dy),angle=std::atan2(dy,dx);
                // A wind-cut irregular frontier, not a circular mask or a straight-edged crop.
                const float land=std::pow(std::pow(std::abs(outerX+.024f*std::sin(8.f*dy)),4.f)+
                    std::pow(std::abs(dy-.025f*std::sin(7.f*dx)),4.f),.25f);
                const float outline=1.006f+.036f*std::sin(angle*5.f+.6f)+.026f*std::sin(angle*9.f+1.5f)
                                           +.012f*std::sin(angle*19.f-1.1f);
                const float fx=1.f-std::clamp((land-outline+.115f)/.12f,0.f,1.f);
                const float alpha=fx*fx*(3.f-2.f*fx);
                if(alpha<=0.f) {for(int ch=0;ch<4;++ch) out[x*4+ch]=0;continue;}
                const float bend=.095f*std::sin(dx*9.f+dy*7.f)+.048f*std::sin(dx*21.f-dy*17.f);
                const float quadrant=angle/(LegionDefense::pi*.5f)+bend;
                const int edge=static_cast<int>(std::floor(quadrant+.5f));
                const float feather=.205f+.025f*std::sin(13.f*dx+9.f*dy);
                float t=std::clamp((quadrant-edge+feather)/(2*feather),0.f,1.f);
                t=t*t*(3-2*t);
                const int sectorA=(edge+7)%4,sectorB=(edge+8)%4;
                const int a=keys[sectorA],b=keys[sectorB];
                float neutral=1.f-std::clamp((r-.14f)*5.5f,0.f,1.f);
                neutral=neutral*neutral*(3.f-2.f*neutral);
                const float q=std::atan2(dy,dx*2.f)/(LegionDefense::pi*.25f);
                const int half=(static_cast<int>(std::floor(q))+8)%8,own=owners[half];
                const float local=q-std::floor(q);
                const float claim=own>=0 && own!=half/2?
                    .14f*std::clamp(std::min(local,1.f-local)*8.f,0.f,1.f)*(1-neutral):0.f;
                const auto& col=roads[x];
                const bool lower=worldY>=LegionDefense::center.y;
                const int roadTheme=lower?col.lowerTheme:col.upperTheme;
                const float roadY=lower?col.lower:col.upper;
                const bool right=dx>=0.f;
                const int roadSector=lower?(right?0:1):(right?3:2);
                // Keep the route's own tile visible across blends with the neighboring biome.
                // Taper just at the shared anchor courtyard; no static roads are blended across a lane.
                const float laneBlend=std::clamp((88.f-std::abs(worldY-roadY))/42.f,0.f,1.f)*
                    std::clamp((col.worldX-21.f)/72.f,0.f,1.f);
                // Remap art around the actual road. The same authored landmark set follows a slot swap.
                struct Sample {
                    const BYTE* row0=nullptr;const BYTE* row1=nullptr;
                    int x0=0,x1=0;float tx=0.f,ty=0.f;
                    float channel(int ch,float fallback) const {
                        if(!row0) return fallback;
                        const float top=row0[4*x0+ch]*(1-tx)+row0[4*x1+ch]*tx;
                        const float bottom=row1[4*x0+ch]*(1-tx)+row1[4*x1+ch]*tx;
                        return top*(1-ty)+bottom*ty;
                    }
                };
                const auto sample=[&](int sector,int key) -> Sample {
                    if(!speciesArt || key==0) return {};
                    const bool upper=sector>=2;
                    // Reflect a little texture across the feathered seam instead of stretching the edge pixel.
                    const float logicalU=1.f-std::abs(artworkX);
                    const auto& knots=paintedLandmarks[key-1];
                    const float u=logicalU<outerU?logicalU*knots[0]/outerU:
                        logicalU<innerU?knots[0]+(knots[1]-knots[0])*(logicalU-outerU)/(innerU-outerU):
                        knots[1]+(1.f-knots[1])*(logicalU-innerU)/(1.f-innerU);
                    const float road=(upper?col.upper:col.lower)/(LegionDefense::height*.5f)-(upper?0.f:1.f);
                    const float localY=1.f+dy-(upper?0.f:1.f);
                    const float yLocal=localY>1.f?2.f-localY:std::abs(localY);
                    const float marker=u*4.f;
                    const int i=std::min(3,static_cast<int>(marker));
                    const float w=marker-i;
                    const float vRoad=paintedRoad[key-1][i]*(1-w)+paintedRoad[key-1][i+1]*w;
                    // Map the centerline exactly while compressing the verges, not clipping or mirroring the road.
                    const float v=yLocal<road?vRoad*yLocal/road
                        :vRoad+(1.f-vRoad)*(yLocal-road)/(1.f-road);
                    const float px=u*(biomeW-1),py=std::clamp(v,0.f,1.f)*(biomeH-1);
                    const int nx=static_cast<int>(px),ny=static_cast<int>(py);
                    const int tile=(key-1)*biomeW;
                    const auto* rows=static_cast<const BYTE*>(biomes.Scan0);
                    return {rows+ny*biomes.Stride,rows+std::min(ny+1,biomeH-1)*biomes.Stride,
                        tile+nx,tile+std::min(nx+1,biomeW-1),px-nx,py-ny};
                };
                const auto lookA=sample(sectorA,a),lookB=sample(sectorB,b);
                const auto laneLook=roadSector==sectorA?lookA:roadSector==sectorB?lookB:
                    sample(roadSector,roadTheme);
                const BYTE* paving=nullptr;
                float pavingOpacity=0.f;
                // Match the width of the established approach road. Feather the edge into the existing rocks.
                const float verge=36.f+2.8f*std::sin(col.worldX*.043f)+1.8f*std::sin(col.worldX*.11f);
                const float cross=(worldY-roadY)/verge;
                if(!speciesArt && roadTheme>=1 && roadTheme<=2 && col.fade>0.f && std::abs(cross)<1.f) {
                    const auto& tile=joins[roadTheme-1];
                    if(tile.locked) {
                        const float u0=col.worldX/359.f;
                        const float u=1.f-std::abs(std::fmod(u0,2.f)-1.f);
                        const int sx=std::clamp(static_cast<int>(u*(tile.w-1)),0,tile.w-1);
                        const int sy=std::clamp(static_cast<int>((.5f+.5f*cross)*(tile.h-1)),0,tile.h-1);
                        paving=static_cast<const BYTE*>(tile.pixels.Scan0)+sy*tile.pixels.Stride+4*sx;
                        const float vergeFade=1.f-std::clamp((std::abs(cross)-.34f)/.66f,0.f,1.f);
                        pavingOpacity=(paving[3]/255.f)*col.fade*vergeFade*vergeFade*.73f;
                    }
                }
                const float seamX=dx*LegionDefense::width*.5f;
                // Split the biome boundaries, not the traversable lanes or the shared courtyard.
                // The cliff, bounce light, and narrow openings are baked with the rest of the ground.
                legionBoundary::Sample cut{};
                if(std::abs(seamY-col.seam.at)<col.seam.halfWidth+39.f ||
                   std::abs(seamX-uprift.at)<uprift.halfWidth+39.f) {
                    const float roadDistance=std::min(std::abs(worldY-col.upper),std::abs(worldY-col.lower));
                    const unsigned grain=static_cast<unsigned>(x+y*rasterWidth);
                    const auto horizontal=legionBoundary::shade(col.seam,seamY,seamX,roadDistance,
                        col.upperTheme,col.lowerTheme,grain,false);
                    const auto vertical=legionBoundary::shade(uprift,seamX,seamY,roadDistance,
                        keys[lower?1:2],keys[lower?0:3],grain,true);
                    cut=horizontal.cut+horizontal.glow>=vertical.cut+vertical.glow?horizontal:vertical;
                }
                for(int ch=0;ch<3;++ch) {
                    const auto v=[&](int k) {return static_cast<float>(in[(baseX+k*n)*4+ch]);};
                    const float old=(v(a)*(1-t)+v(b)*t)*(1-neutral)+neutral*v(0);
                    const float tone=(tint[a][ch]*(1-t)+tint[b][ch]*t)*(1-neutral);
                    float artValue=matte?(.70f*matte[baseX*4+ch]+.30f*old+tone):old;
                    if(lookA.row0 || lookB.row0 || laneLook.row0) {
                        const float paintedValue=lookA.channel(ch,artValue)*(1-t)+lookB.channel(ch,artValue)*t;
                        const float seam=1.f-std::clamp(std::min(std::abs(dx),std::abs(dy))*18.f,0.f,1.f);
                        const float paintedWeight=(.94f-.27f*seam)*(1-neutral);
                        artValue=artValue*(1-paintedWeight)+(paintedValue*1.06f+2.f)*paintedWeight;
                        if(laneLook.row0) artValue=artValue*(1.f-laneBlend)+laneLook.channel(ch,artValue)*laneBlend;
                    }
                    if(paving) artValue=artValue*(1.f-pavingOpacity)+paving[ch]*pavingOpacity;
                    artValue=artValue*(1.f-claim)+(own>=0?banners[own][ch]*claim:0.f);
                    if(cut.cut>0.f || cut.glow>0.f || cut.lip>0.f)
                        artValue=legionBoundary::apply(cut,ch,artValue);
                    // Darken only the scenery strip; beams and projectiles will draw above it.
                    artValue*=1.f-.26f*apron;
                    out[x*4+ch]=static_cast<BYTE>(std::clamp(artValue,0.f,255.f)*alpha);
                }
                out[x*4+3]=static_cast<BYTE>(255.f*alpha);
            }
        }
        for(size_t i=0;i<joins.size();++i) if(joins[i].locked) anchorRoads_[i]->UnlockBits(&joins[i].pixels);
        if(speciesArt) speciesPaintings_->UnlockBits(&biomes);
        if(painted) mapSample_->UnlockBits(&art);
        dest->UnlockBits(&dst);atlas_->UnlockBits(&src);
        terrain_=std::move(dest);
    }
    template<class Label>
    void drawFixedField(Gdiplus::Graphics& g,const Label& label,
                        const std::array<Gdiplus::Color,4>& tones,const Gdiplus::Color& light) {
        using namespace Gdiplus;
        constexpr float worldW=LegionDefense::width,cx=worldW*.5f;
        drawAnchorVeins(g);
        const auto& cover=run_.owners();
        // Cartographic notches, not a physical wall. On collapse the live map is retinted above.
        for(int half=0;half<8;++half) if(cover[half]>=0 && cover[half]!=half/2) {
            const float theta=(half+.52f)*LegionDefense::pi/4.f;
            const Vec2 ray{std::cos(theta),std::sin(theta)};
            const float m=std::min(690.f/std::max(.02f,std::abs(ray.x)),322.f/std::max(.02f,std::abs(ray.y)));
            const auto a=LegionDefense::center+ray*(m-50.f);
            const auto b=LegionDefense::center+ray*m;
            Pen mark(toneWithAlpha(tones[cover[half]],196),4.f);
            mark.SetStartCap(LineCapRound);mark.SetEndCap(LineCapRound);
            g.DrawLine(&mark,a.x,a.y,b.x,b.y);
        }
        const PointF compass[]={{70,34},{80,64},{91,75},{80,83},{70,107},{60,83},{49,75},{60,64}};
        SolidBrush north(Color(190,188,164,116));g.FillPolygon(&north,compass,8);
        Pen hair(Color(186,29,36,32),1.2f);g.DrawLines(&hair,compass,8);
        label(L"N",63,7,17,light,true);
        // Trace the same four approach roads enemy AI follows, not straight spawn-to-center spokes.
        for(int i=0;i<4;++i) {
            PointF road[32];
            for(int j=0;j<32;++j) {
                const auto p=LegionDefense::route(i,0,LegionDefense::entryX-j*(LegionDefense::entryX-49.f)/31.f);
                road[j]={p.x,p.y};
            }
            const bool paintedRoad=speciesPaintings_ && terrainKeys_[i]!=0;
            // Only use the old overdraw for legacy/fallback tiles. New artwork has its own road.
            if(!paintedRoad) {
                Pen cut(Color(87,37,30,26),22.f);cut.SetStartCap(LineCapRound);cut.SetEndCap(LineCapRound);
                Pen track(Color(67,205,168,111),14.f);track.SetStartCap(LineCapRound);track.SetEndCap(LineCapRound);
                g.DrawLines(&cut,road,32);g.DrawLines(&track,road,32);
            }
        }
        // The path continues into the scenery, but posts mark the physical entry at each end.
        for(int i=0;i<4;++i) {
            const auto entry=LegionDefense::route(i,0,LegionDefense::entryX);
            const bool right=entry.x>cx;
            const int theme=terrainKeys_[i];
            if(!speciesPaintings_ || theme==0) {
                const float end=right?worldW+edgeHall_*.65f:-edgeHall_*.65f;
                Pen approach(Color(51,184,151,112),12.f);approach.SetEndCap(LineCapRound);
                g.DrawLine(&approach,entry.x,entry.y,end,entry.y);
            }
            auto* gateSprite=theme>0?themedGates_[theme-1].get():nullptr;
            if(gateSprite || entryGate_) {
                // The arch is scenery behind the combat line; its mouth matches the scheduled spawn.
                const auto placed=g.Save();
                g.TranslateTransform(entry.x,entry.y);
                if(right) g.ScaleTransform(-1.f,1.f);
                if(gateSprite) {
                    // Width, height and base line use the silhouette of each structure.
                    constexpr float widths[]={117.f,112.f,111.f,108.f};
                    constexpr float heights[]={74.f,119.f,98.f,113.f};
                    const float w=widths[theme-1],h=heights[theme-1];
                    g.DrawImage(gateSprite,Gdiplus::RectF(-w*.5f,-h+13.f,w,h));
                } else g.DrawImage(entryGate_.get(),Gdiplus::RectF(-73.f,-83.f,120.f,115.f));
                g.Restore(placed);
            } else {
                const float edge=right?worldW-28.f:28.f;
                Pen lintel(Color(134,211,179,116),2.4f);lintel.SetDashStyle(DashStyleDash);
                g.DrawLine(&lintel,edge,entry.y-34.f,edge,entry.y+34.f);
                SolidBrush post(Color(220,168,140,94));
                g.FillEllipse(&post,edge-4.f,entry.y-37.f,8.f,8.f);
                g.FillEllipse(&post,edge-4.f,entry.y+29.f,8.f,8.f);
            }
        }
    }
    using PaintClock=std::chrono::steady_clock;
    struct PaintBreakdown {
        double ground=0, map=0, actors=0, mapFront=0, hud=0;
        Renderer::PreviewTiming preview;
    };
    PaintBreakdown* activeBreakdown_=nullptr;
    void draw(Gdiplus::Graphics& g,int w,int h) {
        using namespace Gdiplus;
        auto split=activeBreakdown_?PaintClock::now():PaintClock::time_point{};
        const auto stampPaint=[&](double PaintBreakdown::*stage) {
            if(!activeBreakdown_) return;
            const auto now=PaintClock::now();
            activeBreakdown_->*stage=std::chrono::duration<double,std::milli>(now-split).count();
            split=now;
        };
        auto fill=[&](const Gdiplus::RectF& r,const Color& c){SolidBrush b(c);g.FillRectangle(&b,r);};
        if(!fontFamily_) fontFamily_=std::make_unique<FontFamily>(L"Malgun Gothic");
        auto label=[&](const std::wstring& s,float x,float y,float size,const Color& c,bool bold=false){
            SolidBrush b(c);
            auto& font=fonts_[2*std::clamp(static_cast<int>(size),1,31)+bold];
            if(!font) font=std::make_unique<Font>(fontFamily_.get(),size,bold?FontStyleBold:FontStyleRegular,UnitPixel);
            if(!hudLabel(g,s,x,y,size,c,bold))
                g.DrawString(s.c_str(),static_cast<INT>(s.size()),font.get(),PointF(x,y),&b);
        };
        const Color light(255,241,223,188),soft(255,168,176,183),gold(255,237,185,103);
        const std::array<Color,4> tones{Color(255,235,147,78),Color(255,215,139,108),
                                        Color(255,133,207,176),Color(255,152,168,226)};
        const auto spriteGeneration=sprites_?sprites_->generation():0;
        if(hudW_!=w || hudH_!=h || spriteGeneration!=hudSpriteGeneration_) {
            hudTiles_.clear();labelTiles_.clear();hudW_=w;hudH_=h;hudSpriteGeneration_=spriteGeneration;
        }
        g.Clear(Color(255,23,25,23));
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAlias);
        g.SetInterpolationMode(InterpolationModeBilinear);
        constexpr float designW=1080.f+panelShift_,designH=760.f;
        zoom_=std::max(.02f,std::min(w/designW,h/designH));
        offX_=(w-designW*zoom_)*.5f;offY_=(h-designH*zoom_)*.5f;
        const auto page=g.Save();
        g.TranslateTransform(offX_,offY_);g.ScaleTransform(zoom_,zoom_);
        const auto phase=run_.phase();
        const bool deploy=phase==LegionDefense::Phase::Deploy;
        const bool fighting=phase==LegionDefense::Phase::Fighting;
        label(L"네 땅의 닻",31,14,29,light,true);
        label(L"용군단 방어전   ·   "+std::to_wstring(run_.roster().size())+L"마리 출전",34,54,14,soft);
        label(L"웨이브  "+std::to_wstring(run_.wave())+L" / 6",524+panelShift_*.5f,28,19,gold,true);
        label(fullFx_?L"원본 연출 [F]":L"전술 표식 [F]",881+panelShift_,32,15,soft);
        fill({28,77,1024+panelShift_,1},Color(255,63,58,48));
        hurricaneButton_={499.f,17.f,245.f,48.f};
        using Hurricane=LegionDefense::HurricanePhase;
        if(deploy || fighting) {
            const auto h=run_.hurricanePhase();
            const bool ready=run_.hurricaneReady() && !paused_ && !potionShop_.opened();
            const int charge=std::clamp(static_cast<int>(run_.hurricaneGauge()),0,100);
            const auto r=hurricaneButton_;
            fill(r,ready?Color(255,103,71,38):Color(255,47,41,35));
            Pen rim(ready?gold:Color(255,102,83,57),1.f);
            g.DrawRectangle(&rim,r);
            label(L"합동기 · 닻의 허리케인 [H]",r.X+12,r.Y+4,15,ready?gold:light,true);
            const std::wstring status=h==Hurricane::Gather?L"집결":h==Hurricane::Surge?L"진격":
                h==Hurricane::Return?L"복귀":ready?L"발동 가능":
                run_.hurricaneDefenders()<2?L"생존 2마리 필요":std::to_wstring(charge)+L"%";
            fill({r.X+12,r.Y+33,132,6},Color(255,30,26,22));
            fill({r.X+12,r.Y+33,132*charge/100.f,6},ready?gold:Color(255,187,129,64));
            label(status,r.X+151,r.Y+25,13,ready?gold:soft,true);
        } else hurricaneButton_={};

        constexpr float worldW=LegionDefense::width,worldH=LegionDefense::height;
        const auto map=g.Save();
        g.TranslateTransform(mapX_,mapY_);g.ScaleTransform(mapScale_,mapScale_);
        const Gdiplus::RectF view(-edgeHall_,0,worldW+2.f*edgeHall_,worldH);
        g.SetClip(view,CombineModeIntersect);
        constexpr float cx=worldW*.5f,cy=worldH*.5f;
        updateTerrain();
        bool fixedFieldDrawn=false;
        if(terrain_) {
            const float dx=offX_+viewportX_*zoom_,dy=offY_+mapY_*zoom_;
            // Keep the original subpixel map placement inside a pixel-aligned cache.
            const int x0=static_cast<int>(std::floor(dx)),y0=static_cast<int>(std::floor(dy));
            const int bw=std::max(1,static_cast<int>(std::ceil(dx+view.Width*mapScale_*zoom_))-x0);
            const int bh=std::max(1,static_cast<int>(std::ceil(dy+view.Height*mapScale_*zoom_))-y0);
            if(!terrainOnScreen_ || terrainSurfaceW_!=w || terrainSurfaceH_!=h) {
                auto staged=std::make_unique<Bitmap>(bw,bh,PixelFormat32bppPARGB);
                if(staged->GetLastStatus()==Ok) {
                    Graphics canvas(staged.get());
                    canvas.Clear(Color(255,23,25,23));
                    canvas.SetInterpolationMode(InterpolationModeBilinear);
                    canvas.DrawImage(terrain_.get(),Gdiplus::RectF(dx-x0,dy-y0,view.Width*mapScale_*zoom_,
                        view.Height*mapScale_*zoom_));
                    canvas.SetSmoothingMode(SmoothingModeAntiAlias);
                    canvas.SetTextRenderingHint(TextRenderingHintAntiAlias);
                    canvas.TranslateTransform(offX_+mapX_*zoom_-x0,offY_+mapY_*zoom_-y0);
                    canvas.ScaleTransform(mapScale_*zoom_,mapScale_*zoom_);
                    const auto bakeLabel=[&](const std::wstring& s,float x,float y,float size,const Color& ink,bool bold) {
                        Font font(fontFamily_.get(),size,bold?FontStyleBold:FontStyleRegular,UnitPixel);
                        SolidBrush brush(ink);
                        canvas.DrawString(s.c_str(),static_cast<INT>(s.size()),&font,PointF(x,y),&brush);
                    };
                    drawFixedField(canvas,bakeLabel,tones,light);
                    canvas.Flush(FlushIntentionSync);
                    terrainOnScreen_=std::move(staged);terrainSurfaceW_=w;terrainSurfaceH_=h;
                }
            }
            if(terrainOnScreen_ && terrainSurfaceW_==w && terrainSurfaceH_==h) {
                const auto paintState=g.Save();
                g.ResetTransform();
                g.SetInterpolationMode(InterpolationModeNearestNeighbor);
                g.SetCompositingMode(CompositingModeSourceCopy);
                g.DrawImage(terrainOnScreen_.get(),Gdiplus::Rect(x0,y0,bw,bh),0,0,bw,bh,UnitPixel);
                g.Restore(paintState);
                fixedFieldDrawn=true;
            } else g.DrawImage(terrain_.get(),view);
        } else fill(view,Color(255,48,54,50));
        if(terrain_) boundaryVents_.paint(clock_,[&](Bitmap& tile,float x,float y,float w,float h) {
            renderer_.drawLegionBillboard(g,tile,x,y,w,h);
        });
        stampPaint(&PaintBreakdown::ground);
        if(!fixedFieldDrawn) drawFixedField(g,label,tones,light);
        const auto& cover=run_.owners();
        const auto& regions=run_.regions();
        for(int i=0;i<4;++i) drawEntryActivity(g,i,fighting);
        // Both arrival arrows and forecast route use their scheduled road and spread.
        using Arrival=LegionDefense::Arrival;
        const Color hunterInk(255,254,205,94);
        for(int i=0;i<4;++i) {
            const int order=deploy?0:regions[i].spawned;
            if((!deploy && !fighting) || order>=(deploy?run_.planned(i):regions[i].quota)) continue;
            const float until=deploy?0.f:run_.nextIn(i);
            if(!deploy && until>1.05f) continue;
            const float x=LegionDefense::entryX-4.f;
            const auto kind=run_.arrival(i,order);
            const bool focus=run_.wave()>1 && i==run_.focusSector();
            const Color ink=kind==Arrival::Hunter?hunterInk:kind==Arrival::Boss?Color(255,255,111,90):
                kind==Arrival::Ranged?Color(255,183,171,246):kind==Arrival::Skirmisher?Color(255,140,215,192):
                focus?Color(255,248,177,104):Color(255,214,143,113);
            const float power=deploy?(focus?.9f:.62f):.59f+(1.f-until/1.05f)*.46f;
            const int n=focus || kind==Arrival::Boss?3:2;
            for(int k=0;k<n;++k) {
                const float base=x-22.f*k;
                const auto tip=LegionDefense::route(i,order,base-16.f);
                const auto tail=LegionDefense::route(i,order,base);
                const Vec2 a=tail+Vec2{0.f,-9.f},b=tail+Vec2{0.f,9.f};
                PointF chevron[]={{a.x,a.y},{tip.x,tip.y},{b.x,b.y}};
                if(incoming_) {
                    // Engraved road signs point at the actual planned spawn-to-bastion bearing.
                    const float fromX=(a.x+b.x)*.5f,fromY=(a.y+b.y)*.5f;
                    const auto turn=g.Save();
                    g.TranslateTransform((tip.x+fromX)*.5f,(tip.y+fromY)*.5f);
                    g.RotateTransform(std::atan2(tip.y-fromY,tip.x-fromX)*180.f/LegionDefense::pi+135.f);
                    const ColorMatrix tint{{
                        {.60f+ink.GetR()/650.f,0,0,0,0},
                        {0,.40f+ink.GetG()/520.f,0,0,0},
                        {0,0,.45f+ink.GetB()/480.f,0,0},
                        {0,0,0,std::clamp(power+.24f-.10f*k,0.f,1.f),0},
                        {0,0,0,0,1}}};
                    ImageAttributes sign;
                    sign.SetColorMatrix(&tint);
                    const float width=(kind==Arrival::Boss || kind==Arrival::Hunter)?25.f:21.f;
                    g.DrawImage(incoming_.get(),Gdiplus::RectF(-width*.5f,-width*.5f,width,width),0,0,
                        static_cast<float>(incoming_->GetWidth()),static_cast<float>(incoming_->GetHeight()),UnitPixel,&sign);
                    g.Restore(turn);
                } else {
                    Pen arrival(toneWithAlpha(ink,static_cast<BYTE>(255.f*power-36.f*k)),3.4f);
                    g.DrawLines(&arrival,chevron,3);
                }
            }
            PointF path[24];
            const float start=x-n*22.f-6.f,end=deploy?61.f:x-132.f;
            for(int j=0;j<24;++j) {
                const auto p=LegionDefense::route(i,order,start+(end-start)*j/23.f);
                path[j]={p.x,p.y};
            }
            Pen route(toneWithAlpha(ink,static_cast<BYTE>(power*135.f)),1.8f);
            route.SetDashStyle(DashStyleDash);
            g.DrawLines(&route,path,24);
        }
        const auto gate=[&](float gr) {return Gdiplus::RectF(cx-gr,cy-gr,gr*2,gr*2);};
        if(bastion_) {
            // Artwork is a fixed landmark, not a collision mask. The gate logic keeps its exact radius.
            hudImage(g,bastion_.get(),Gdiplus::RectF(cx-93.f,cy-96.f,186.f,157.f));
            const float integrity=run_.integrity()/static_cast<float>(LegionDefense::maxIntegrity);
            if(integrity>.0f) {
                const float pulse=fighting?.82f+std::sin(clock_*3.4f)*.18f:1.f;
                const float a=(17.f+42.f*integrity)*pulse;
                SolidBrush lightHalo(Color(static_cast<BYTE>(a),255,161,47));
                g.FillEllipse(&lightHalo,cx-16.f,cy-43.f,32.f,38.f);
            }
        } else {
            SolidBrush moat(Color(185,31,29,24));g.FillEllipse(&moat,gate(78.f));
            SolidBrush stone(Color(242,125,110,78));g.FillEllipse(&stone,gate(64.f));
            SolidBrush inner(Color(255,37,42,38));g.FillEllipse(&inner,gate(52.f));
            Pen gateLine(Color(255,236,182,93),2.5f);g.DrawEllipse(&gateLine,gate(60.f));
            for(int i=0;i<12;++i) {
                const auto pt=LegionDefense::point(i*LegionDefense::pi/6.f,60.f);
                SolidBrush node(Color(255,219,184,114));g.FillEllipse(&node,pt.x-2.f,pt.y-2.f,4.f,4.f);
            }
            const float pulse=fighting?std::sin(clock_*3.4f)*.15f+.85f:1.f;
            SolidBrush glow(Color(static_cast<BYTE>(120*pulse),218,136,61));
            g.FillEllipse(&glow,gate(26.f));
            PointF crystal[]={{cx,cy-29},{cx+17,cy-1},{cx,cy+15},{cx-17,cy-1}};
            SolidBrush beacon(Color(255,255,198,92));g.FillPolygon(&beacon,crystal,4);
        }

        if(deploy || fighting) drawTerrainEffects(g,false,fighting);
        if(fighting) drawHurricane(g);
        stampPaint(&PaintBreakdown::map);
        if(sprites_ && (deploy || fighting)) {
            if(fighting && !fullFx_) drawTacticalFx(g,run_.world());
            renderer_.drawAnimationPreview(g,run_.world(),*sprites_,clock_,true,fighting && fullFx_,1.f,true,
                                          false,false,{},true,activeBreakdown_?&activeBreakdown_->preview:nullptr);
        }
        stampPaint(&PaintBreakdown::actors);
        if(fighting) {
            drawTerrainEffects(g,true,true);
            const auto& world=run_.world();
            for(const auto& e:world.enemies()) if(e.alive && e.defenseSiege && !e.defenseSiegeCracked) {
                // Readable even in tactical FX mode, distinct from the hunter diamond.
                const float yy=e.pos.y-std::max(21.f,e.radius)-10.f;
                Pen stripe(Color(244,255,163,80),2.5f);
                g.DrawLine(&stripe,e.pos.x-9.f,yy,e.pos.x-2.f,yy);
                g.DrawLine(&stripe,e.pos.x+2.f,yy,e.pos.x+9.f,yy);
            }
            for(const auto& e:world.enemies()) if(e.alive && e.defenseHunter) {
                const float r=std::max(18.f,e.radius*.73f);
                Pen halo(Color(212,243,174,64),2.8f);
                g.DrawEllipse(&halo,e.pos.x-r,e.pos.y-r+8.f,2*r,2*r);
                const float x=e.pos.x,y=e.pos.y-r-26.f;
                PointF jewel[]={{x,y-9},{x+8,y},{x,y+9},{x-8,y}};
                SolidBrush badge(hunterInk);
                g.FillPolygon(&badge,jewel,4);
                if(e.defenseVictim>=-1) {
                    const auto& target=e.defenseVictim<0?world.dragon():world.party()[static_cast<size_t>(e.defenseVictim)].actor;
                    if(target.alive) {
                        Pen tether(Color(132,251,177,71),2.f);tether.SetDashStyle(DashStyleDash);
                        g.DrawLine(&tether,e.pos.x,e.pos.y,target.pos.x,target.pos.y);
                        g.DrawEllipse(&tether,target.pos.x-38.f,target.pos.y-32.f,76.f,58.f);
                    }
                }
                label(L"사냥꾼",x-35.f,y-30.f,17,hunterInk,true);
            }
            for(const auto& z:world.zones()) if(z.defenseHunter) {
                const float q=std::clamp(z.t/z.windup,0.f,1.f);
                SolidBrush wash(Color(static_cast<BYTE>(39+64*q),232,91,43));
                Pen border(Color(247,255,186,73),3.5f);
                g.FillEllipse(&wash,z.a.x-z.radius,z.a.y-z.radius,2*z.radius,2*z.radius);
                g.DrawArc(&border,z.a.x-z.radius,z.a.y-z.radius,2*z.radius,2*z.radius,-90.f,359.f*q);
            }
        }
        if(!bastion_) {
            Pen gateOverlay(Color(153,240,194,112),1.5f);
            g.DrawEllipse(&gateOverlay,gate(60.f));
        }
        using Alert=LegionDefense::AlertKind;
        const auto& alarm=run_.alert();
        if(fighting && alarm.kind==Alert::Breach && alarm.elapsed<.80f) {
            const float progress=alarm.elapsed/.80f;
            Pen hit(Color(static_cast<BYTE>((1.f-progress)*230),252,91,65),4.f);
            const auto entry=LegionDefense::route(alarm.sector,0,28.f);
            const float angle=std::atan2(entry.y-cy,entry.x-cx)*180.f/LegionDefense::pi;
            g.DrawArc(&hit,gate(68.f+progress*38.f),angle-36.f,72.f);
        }
        if(fighting && alarm.kind==Alert::Collapse && alarm.elapsed<2.f) {
            const auto at=LegionDefense::route(alarm.sector,0,415.f);
            const float progress=alarm.elapsed/2.f;
            Pen hit(Color(static_cast<BYTE>((1.f-progress)*210),252,123,92),3.f);
            const float rr=31.f+progress*48.f;
            g.DrawEllipse(&hit,at.x-rr,at.y-rr,rr*2,rr*2);
        }
        fill({cx-39.f,cy+62.f,78.f,24.f},Color(224,26,23,21));
        label(L"중앙의 닻",cx-34.f,cy+63.f,16,light,true);
        for(int i=0;i<4;++i) {
            const auto name=LegionDefense::route(i,0,535.f)+Vec2{0.f,i>=2?-69.f:69.f};
            const auto tint=regions[i].broken?Color(255,196,134,122):tones[i];
            label(L"0"+std::to_wstring(i+1)+(regions[i].broken?L"  분담":L""),name.x-17,name.y-11,19,tint,true);
            for(size_t ix:regions[i].members) {
                const auto* d=run_.actor(ix);
                if(!d || !d->alive) continue;
                const float x=d->pos.x,y=d->pos.y+17.f;
                fill({x-31,y,62,5},Color(230,26,24,30));
                fill({x-31,y,62.f*std::clamp(d->hp/std::max(1.f,d->stats.maxHp),0.f,1.f),5},tones[i]);
                if(deploy && selected_>=0 && run_.lineup()[static_cast<size_t>(selected_)]==ix) {
                    const auto pos=d->pos;
                    Pen pick(gold,2.5f);g.DrawEllipse(&pick,pos.x-44,pos.y-35,88.f,63.f);
                }
            }
        }
        g.Restore(map);
        stampPaint(&PaintBreakdown::mapFront);
        const auto panel=g.Save();
        g.TranslateTransform(panelShift_,0);

        if(fieldPanel_) {
            hudImage(g,fieldPanel_.get(),Gdiplus::RectF(672,87,376,617));
            fill({688,102,343,588},Color(75,17,18,16));
        } else {
            fill({676,98,365,604},Color(255,32,31,25));
            fill({676,98,365,1},Color(255,114,89,51));
        }
        if(crest_) hudImage(g,crest_.get(),Gdiplus::RectF(700,108,34,34));
        label(L"중앙의 닻",crest_?742.f:702.f,113,19,light,true);
        const int integrity=run_.integrity();
        const Color gateInk=integrity*3<=LegionDefense::maxIntegrity?Color(255,246,113,75):gold;
        label(std::to_wstring(integrity)+L" / "+std::to_wstring(LegionDefense::maxIntegrity),949,116,16,gateInk,true);
        constexpr float cell=316.f/LegionDefense::maxIntegrity;
        for(int segment=0;segment<LegionDefense::maxIntegrity;++segment) {
            const float x=700.f+segment*cell;
            fill({x,150,cell-1.2f,8},segment<integrity?gateInk:Color(255,62,49,43));
            if(segment<integrity) fill({x,150,cell-1.2f,1},Color(166,255,222,164));
        }
        if(fighting) label(L"남은 시간   "+std::to_wstring(std::max(0,static_cast<int>(std::ceil(LegionDefense::timeLimit-run_.age()))))+L"초",698,168,14,soft);
        else if(deploy && run_.wave()==LegionDefense::waves)
            label(L"최종 공성 · 물약 [P]과 허리케인 [H] 준비",698,168,14,gold,true);
        else if(deploy && !run_.reports().empty()) {
            const auto& last=run_.reports().back();
            label(last.repaired>0?L"생존 드래곤 회복 · 거점 +"+std::to_wstring(last.repaired):L"생존 드래곤 회복 · 배치 변경 가능",
                  698,168,14,soft);
        } else label(deploy?L"드래곤 표기 두 개를 눌러 배치 교환":L"이번 방어전이 종료됐어",698,168,14,soft);
        if((deploy || fighting) && run_.resolve()>0)
            label(L"전열 결속 "+std::to_wstring(run_.resolve())+L"단계 · 공격 +"+
                  std::to_wstring(run_.resolve()*3)+L"% / 체력 +"+std::to_wstring(run_.resolve()*4)+L"%",
                  698,188,12,gold,true);
        chips_.clear();posts_={};details_={};quickNext_={};inspectButtons_={};enemyTips_.clear();
        if(!deploy && !fighting) inspecting_=-1;
        if(!deploy && !fighting) {
            label(L"웨이브 기록",699,209,18,gold,true);
            int row=0;
            for(const auto& report:run_.reports()) {
                const float y=248.f+58.f*row++;
                fill({697,y,324,48},Color(255,31,39,42));
                label(L"0"+std::to_wstring(report.reached)+L"   손실 "+std::to_wstring(report.lost)+
                      L"  정비 "+std::to_wstring(report.repaired)+L"  전투불능 "+std::to_wstring(report.fell)+
                      L"  ·  "+std::to_wstring(static_cast<int>(report.seconds))+L"초",
                      709,y+13,14,light,true);
            }
            int worst=-1,leaks=0;
            for(int i=0;i<4;++i) if(regions[i].leaked>leaks) {leaks=regions[i].leaked;worst=i;}
            if(worst>=0) label(L"가장 많이 뚫린 곳   "+std::to_wstring(worst+1)+L"구역  ·  "+std::to_wstring(leaks)+L"마리",700,625,15,soft);
            label(L"생존 드래곤   "+std::to_wstring(run_.liveDefenders())+L" / "+std::to_wstring(run_.roster().size()),
                  700,654,14,soft);
        }
        if(inspecting_>=0) {
            const int i=inspecting_;
            const auto button=[&](int id,Gdiplus::RectF rect,const wchar_t* name,bool enabled=true) {
                if(enabled) inspectButtons_[id]=rect;
                fill(rect,enabled?Color(255,78,61,44):Color(255,41,38,32));
                label(name,rect.X+6,rect.Y+3,12,enabled?light:soft,true);
            };
            const auto available=[&](int v){return std::to_wstring(std::max(0,v));};
            const auto stamp=[&](float value) {
                const int t=static_cast<int>(std::ceil(std::clamp(value,0.f,9999.f)*10.f));
                return std::to_wstring(t/10)+L"."+std::to_wstring(t%10)+L"초";
            };
            const auto shortName=[](std::wstring name,size_t maxChars) {
                if(name.size()>maxChars) {name.resize(maxChars-1);name+=L"…";}
                return name;
            };
            const auto countText=[&](int count){return std::to_wstring(count)+L"마리";};
            const auto strip=[&](float y){fill({706,y,308,1},Color(130,179,147,100));};
            if(sectorCard_) hudImage(g,sectorCard_.get(),Gdiplus::RectF(695,205,327,43));
            label(L"0"+std::to_wstring(i+1)+L" 구역 전황",710,216,19,tones[i],true);
            button(0,{962,214,47,22},L"목록");

            auto [field,queued]=collectEnemyIntel(i,deploy);
            const auto& world=run_.world();
            const auto tally=[](const std::vector<IntelMob>& list) {
                int n=0;for(const auto& m:list) n+=m.count;return n;
            };
            const int order=deploy?0:regions[i].spawned;
            const int total=deploy?run_.planned(i):regions[i].quota;
            const auto readMobs=[&](const std::vector<IntelMob>& list,float x,bool future) {
                if(list.empty()) label(L"없음",x,274,12,soft);
                for(size_t j=0;j<list.size() && j<6;++j) {
                    const Gdiplus::RectF row(x,273.f+15.f*j,145.f,14.f);
                    if(j==5 && list.size()>6) {
                        label(L"외 "+std::to_wstring(list.size()-j)+L"종",x+5.f,row.Y,11,soft,true);
                        std::vector<std::wstring> more;
                        for(size_t k=j;k<list.size();++k)
                            more.push_back(mobName(list[k])+L"  ["+badgeName(list[k].badge)+L"]  ×"+std::to_wstring(list[k].count));
                        enemyTips_.push_back({row,L"그 밖의 적",std::move(more),soft});break;
                    }
                    const auto& m=list[j];
                    const Color ink=badgeInk(m.badge);
                    fill(row,Color(225,45,40,34));
                    fill({x,row.Y,2.f,row.Height},ink);
                    if(sprites_) {
                        const auto icon=sprites_->sheet("enemy:"+enemyDef(m.kind).key,AnimState::Idle);
                        if(icon.bmp && icon.frameW>0 && icon.frameH>0)
                            g.DrawImage(icon.bmp,Gdiplus::RectF(x+2.f,row.Y-1.f,17.f,16.f),0.f,0.f,
                                      static_cast<float>(icon.frameW),static_cast<float>(icon.frameH),UnitPixel);
                    }
                    label(shortName(mobName(m),7),x+21.f,row.Y-1.f,12,ink,true);
                    label(L"×"+std::to_wstring(m.count),x+115.f,row.Y-1.f,12,light,true);
                    enemyTips_.push_back({row,mobName(m),{
                        std::wstring(badgeName(m.badge))+L"  ·  "+(future?L"증원 대기 ":L"전장 ")+countText(m.count),
                        badgeDetail(m.badge)},ink});
                }
            };
            label(L"전장  "+countText(tally(field)),711,252,14,light,true);
            label(L"남은 증원  "+countText(tally(queued)),861,252,14,light,true);
            readMobs(field,711,false);readMobs(queued,861,true);
            if(order<total) {
                const auto kind=run_.arrivalKind(i,order);
                const auto nextBadge=run_.arrival(i,order)==LegionDefense::Arrival::Hunter?EnemyBadge::Hunter:
                    run_.siegeArrival(i,order)?EnemyBadge::Siege:enemyBadge(kind);
                const auto next=mobName({kind,nextBadge,1});
                const auto eta=deploy?std::wstring(L"웨이브 시작 후"):stamp(run_.nextIn(i));
                label(L"다음  "+shortName(next,11)+L" · "+eta,710,366,12,badgeInk(nextBadge),true);
                enemyTips_.push_back({{709,365,296,15},L"다음 증원 · "+next,
                    {std::wstring(badgeName(nextBadge))+L"  ·  "+eta,badgeDetail(nextBadge)},badgeInk(nextBadge)});
            } else label(L"이 구역 증원 종료",710,366,12,soft);
            const int theme=run_.terrainSkin(i);
            if(theme) {
                const wchar_t* names[]={L"",L"열기 분출 · 슬래그 방벽",L"균열 집결 · 봉인의 문",
                    L"영혼 수집 · 등불 회복/공격",L"월광 매복 · 잿빛 장막"};
                std::wstring terrain=run_.terrainActive(i)?names[theme]:L"지형 기믹 정지";
                if(fighting && run_.terrainActive(i)) {
                    if(theme==3) terrain+=L"  "+std::to_wstring(run_.terrainSouls(i))+L"/4";
                    if(theme==1) terrain+=run_.world().defenseTerrainGuard(i)?L"  방벽 준비":L"  방벽 소진";
                }
                label(terrain,710,381,10,tones[i],true);
            }
            strip(394.f);

            std::vector<size_t> defenders;
            for(size_t slot=0;slot<run_.lineup().size();++slot)
                if(run_.slotSector(slot)==i) defenders.push_back(run_.lineup()[slot]);
            inspectCount_=defenders.size(); inspectPages_=0;
            inspectDragon_=std::clamp(inspectDragon_,0,std::max(0,static_cast<int>(inspectCount_)-1));
            if(!inspectCount_) label(L"배치된 드래곤 없음",710,408,15,soft,true);
            else {
                const auto index=defenders[static_cast<size_t>(inspectDragon_)];
                const auto& rec=run_.roster()[index];
                const auto& sp=speciesDef(rec.species);
                const auto* d=run_.actor(index);
                const bool alive=d && d->alive;
                label(shortName(widen(sp.name),9)+L"  Lv."+std::to_wstring(rec.level),710,399,15,light,true);
                button(1,{932,397,24,22},L"‹",inspectDragon_>0);
                label(std::to_wstring(inspectDragon_+1)+L"/"+std::to_wstring(inspectCount_),958,402,11,light);
                button(2,{986,397,24,22},L"›",inspectDragon_+1<static_cast<int>(inspectCount_));
                const auto hp=d?available(static_cast<int>(std::ceil(d->hp)))+L" / "+available(static_cast<int>(std::ceil(d->stats.maxHp))):L"0";
                label(alive?L"체력  "+hp:L"전투불능",710,425,13,alive?light:Color(255,240,140,111),true);
                const double actual=std::clamp(run_.damageDone(index),0.0,9.0e15);
                label(L"누적 피해  "+std::to_wstring(static_cast<long long>(std::llround(actual))),865,425,13,gold,true);
                label(L"현재 방어전에서 적 체력을 실제로 깎은 양",710,445,11,soft);
                strip(469.f);
                label(L"스킬",710,476,12,light,true);
                label(deploy?L"기본 재사용 시간":L"남은 재사용 시간",900,476,12,light,true);
                constexpr size_t rows=5;
                inspectPages_=(sp.skills.size()+rows-1)/rows;
                inspectPage_=std::clamp(inspectPage_,0,std::max(0,static_cast<int>(inspectPages_)-1));
                for(size_t r=0;r<rows;++r) {
                    const size_t j=static_cast<size_t>(inspectPage_)*rows+r;
                    if(j>=sp.skills.size()) break;
                    const auto& skill=sp.skills[j];
                    const bool unlocked=skillUnlockedAt(sp,static_cast<int>(j),rec.level);
                    const float y=496.f+29.f*r;
                    fill({707,y,306,26},Color(200,38,33,27));
                    if(sprites_) if(auto* icon=sprites_->get("skillicon_"+sp.key+"_"+std::to_string(j+1))) {
                        hudImage(g,icon,Gdiplus::RectF(711,y+2,22,22));
                        if(!unlocked) fill({711,y+2,22,22},Color(122,22,18,15));
                    }
                    label(shortName(widen(skill.name),11),740,y+4,13,unlocked?light:soft);
                    std::wstring status;
                    Color state=soft;
                    if(!unlocked) status=L"Lv."+std::to_wstring(skill.unlockLevel)+L" 해금";
                    else if(!alive) status=L"—";
                    else if(skillIsPassive(skill.kind)) status=L"패시브";
                    else if(deploy) { status=stamp(skill.cooldown);state=light; }
                    else {
                        const float cd=j<d->skillCd.size()?d->skillCd[j]:0.f;
                        if(cd>0.f) {status=stamp(cd);state=light;}
                        else if(skill.ultimateUsesSouls && d->souls<kUltimateSoulCost)
                            status=L"영혼 "+std::to_wstring(d->souls)+L"/"+std::to_wstring(kUltimateSoulCost);
                        else if(skill.demonRedLaw && !d->abyssLedger.full())
                            status=L"심연 각인 부족";
                        else {status=L"대기 없음";state=tones[i];}
                    }
                    label(status,916,y+4,12,state);
                }
                if(inspectPages_>1) {
                    button(3,{854,646,29,22},L"‹",inspectPage_>0);
                    button(4,{959,646,29,22},L"›",inspectPage_+1<static_cast<int>(inspectPages_));
                    label(std::to_wstring(inspectPage_+1)+L" / "+std::to_wstring(inspectPages_),900,650,12,light);
                }
            }
        }
        for(int i=0;inspecting_<0 && i<4 && (deploy || fighting);++i) {
            const float y=208.f+115.f*i;
            const Color ink=tones[i];
            const Gdiplus::PointF card[]={{703,y},{1015,y},{1021,y+7},{1021,y+96},{1015,y+102},
                                           {703,y+102},{696,y+96},{696,y+7}};
            if(sectorCard_) hudImage(g,sectorCard_.get(),Gdiplus::RectF(696,y,325,102));
            else {
                SolidBrush recess(Color(155,20,23,20));g.FillPolygon(&recess,card,8);
                Pen engraving(Color(125,155,130,85),1.f);g.DrawPolygon(&engraving,card,8);
            }
            const Color band=regions[i].broken?Color(255,204,120,104):ink;
            fill({716,y+36,2,36},toneWithAlpha(band,194));
            fill({721,y+74,282,1},toneWithAlpha(band,111));
            fill({724,y+13,24,17},toneWithAlpha(band,216));
            label(L"0"+std::to_wstring(i+1),727,y+12,12,Color(255,33,25,25),true);
            auto text=std::wstring(L"구역");
            if(regions[i].broken) {
                const int a=cover[i*2],b=cover[i*2+1];
                if(a>=0) text+=L"   ·   "+std::to_wstring(a+1)+(b>=0 && b!=a?L" / "+std::to_wstring(b+1):L"")+L"구역 분담";
                else text+=L"   ·   수비 없음";
            } else if(!deploy) text+=L"   ·   돌파 "+std::to_wstring(regions[i].leaked);
            label(text,754,y+10,14,light,true);
            if(deploy && !regions[i].broken) {
                const bool hold=run_.post(i)==LegionDefense::Post::Hold;
                const Gdiplus::RectF post(925.f,y+9.f,80.f,23.f);
                posts_[i]=post;
                fill(post,hold?Color(255,65,91,98):Color(255,98,69,48));
                label(hold?L"거점 수비":L"전진 요격",post.X+7,post.Y+4,12,light,true);
            }
            if(fighting) {
                // Live highlights sit on the card, so reading health or cooldowns never hides the fight.
                int slot=-1,shown=0;
                for(size_t at=0;at<run_.lineup().size();++at) {
                    if(run_.slotSector(at)!=i) continue;
                    ++shown;
                    const auto* candidate=run_.actor(run_.lineup()[at]);
                    if(slot<0 || (candidate && candidate->alive &&
                        (!run_.actor(run_.lineup()[slot]) || !run_.actor(run_.lineup()[slot])->alive)))
                        slot=static_cast<int>(at);
                }
                if(slot>=0) {
                    const int pick=quickSlot_[i];
                    if(pick>=0 && static_cast<size_t>(pick)<run_.lineup().size() && run_.slotSector(pick)==i) slot=pick;
                    if(shown>1) {
                        quickSlot_[i]=slot;
                        const Gdiplus::RectF next(947,y+11,56,18);
                        quickNext_[i]=next;
                        fill(next,Color(204,59,49,36));
                        label(L"교대 보기 ›",954,y+12,10,gold,true);
                    }
                    const auto index=run_.lineup()[slot];
                    const auto& rec=run_.roster()[index];
                    const auto& sp=speciesDef(rec.species);
                    const auto* actor=run_.actor(index);
                    const bool alive=actor && actor->alive;
                    const Gdiplus::RectF mini(722,y+32,283,23);
                    fill(mini,Color(218,42,37,30));
                    chips_.push_back({mini,slot});
                    auto name=widen(sp.name);
                    if(name.size()>5) name.resize(5);
                    if(shown>1) name+=L" +"+std::to_wstring(shown-1);
                    label(name,728,y+35,12,light,true);
                    if(alive) {
                        const float fraction=std::clamp(actor->hp/std::max(1.f,actor->stats.maxHp),0.f,1.f);
                        fill({808,y+48,77,2},Color(255,67,53,42));
                        fill({808,y+48,77*fraction,2},ink);
                        label(L"HP "+std::to_wstring(static_cast<int>(std::ceil(actor->hp)))+L"/"+
                              std::to_wstring(static_cast<int>(std::ceil(actor->stats.maxHp))),806,y+32,10,light);
                    } else label(L"전투불능",806,y+34,10,band,true);
                    auto damage=run_.damageDone(index);
                    const auto number=damage<100000.0?std::to_wstring(static_cast<long long>(std::llround(damage))):
                    std::to_wstring(static_cast<long long>(std::llround(damage/1000.0)))+L"k";
                    label(L"피해 "+number,915,y+35,11,gold,true);
                    if(alive) {
                        int column=0;
                        for(size_t k=0;k<sp.skills.size() && column<12;++k) {
                            const auto& skill=sp.skills[k];
                            if(!skillUnlockedAt(sp,static_cast<int>(k),rec.level)) continue;
                            const float x=724.f+23.f*column++;
                            fill({x,y+56,19.f,17.f},Color(220,57,48,40));
                            if(sprites_) if(auto* icon=sprites_->get("skillicon_"+sp.key+"_"+std::to_string(k+1)))
                                hudImage(g,icon,Gdiplus::RectF(x,y+55,18,18));
                            const float cd=k<actor->skillCd.size()?actor->skillCd[k]:0.f;
                            const bool gated=(skill.ultimateUsesSouls && actor->souls<kUltimateSoulCost) ||
                                             (skill.demonRedLaw && !actor->abyssLedger.full());
                            if(cd>.02f || gated) {
                                fill({x,y+55,18.f,18.f},Color(160,15,12,10));
                                label(gated && cd<=.02f?L"·":std::to_wstring(std::min(99,static_cast<int>(std::ceil(cd)))),
                                      x+2.f,y+55,11,light,true);
                            }
                        }
                    }
                } else label(L"배치된 드래곤 없음",727,y+40,12,soft);
            }
            int n=0;
            for(size_t slot=0;deploy && slot<run_.lineup().size() && n<8;++slot) {
                if(run_.slotSector(slot)!=i) continue;
                const size_t index=run_.lineup()[slot];
                const auto& rec=run_.roster()[index];const auto* actor=run_.actor(index);
                const Gdiplus::RectF chip(722.f+71.f*(n%4),y+33.f+20.f*(n/4),67,19);
                ++n;
                const bool pick=static_cast<int>(slot)==selected_;
                const bool dead=!actor || !actor->alive;
                fill(chip,pick?Color(240,108,75,42):dead?Color(218,48,35,31):Color(209,49,44,38));
                Pen filigree(pick?gold:dead?Color(162,153,99,82):Color(168,151,123,81),1.f);
                g.DrawRectangle(&filigree,chip);
                auto name=widen(speciesDef(rec.species).name);
                if(name.size()>5) name.resize(5);
                label(name,chip.X+7,chip.Y+1,12,dead?soft:light);
                chips_.push_back({chip,static_cast<int>(slot)});
            }
            {
                const auto [field,queued]=collectEnemyIntel(i,deploy);
                const auto tally=[](const std::vector<IntelMob>& list) {
                    int n=0;for(const auto& m:list) n+=m.count;return n;
                };
                const Gdiplus::RectF row(722.f,y+76.f,236.f,17.f);
                fill(row,Color(241,34,35,33));
                const auto& primary=!field.empty() && (queued.empty() || badgePriority(field.front().badge)>=badgePriority(queued.front().badge))?
                    field:queued;
                const bool focus=deploy && run_.wave()>1 && i==run_.focusSector();
                label(deploy?(focus?L"주공 ":L"진입 ")+std::to_wstring(tally(queued)):
                      L"전장 "+std::to_wstring(tally(field))+L"  ·  증원 "+std::to_wstring(tally(queued)),
                      726,y+76.f,12,focus?gold:light,true);
                if(!primary.empty()) {
                    const auto& m=primary.front();
                    fill({831.f,y+77.f,2.f,12.f},badgeInk(m.badge));
                    auto threat=std::wstring(m.badge==EnemyBadge::Regular?mobName(m):badgeName(m.badge));
                    if(threat.size()>7) threat=threat.substr(0,6)+L"…";
                    int threatCount=0;
                    for(const auto& entry:primary) if(entry.badge==m.badge &&
                        (m.badge!=EnemyBadge::Regular || entry.kind==m.kind)) threatCount+=entry.count;
                    label(threat+L" "+std::to_wstring(threatCount),836,y+76.f,12,badgeInk(m.badge),true);
                }
                EnemyTip brief{row,std::to_wstring(i+1)+L"구역 · 적 전황",{},primary.empty()?soft:badgeInk(primary.front().badge)};
                const auto append=[&](const std::vector<IntelMob>& list,const wchar_t* name) {
                    for(const auto& m:list)
                        brief.lines.push_back(std::wstring(name)+L"  "+mobName(m)+L"  ×"+
                            std::to_wstring(m.count)+L"  ·  "+badgeName(m.badge));
                };
                append(field,L"전장");append(queued,L"증원");
                if(brief.lines.empty()) brief.lines.push_back(L"이 진입로에 남은 적이 없어.");
                else if(!primary.empty()) brief.lines.insert(brief.lines.begin(),badgeDetail(primary.front().badge));
                enemyTips_.push_back(std::move(brief));
            }
            const Gdiplus::RectF detail(966.f,y+75.f,40.f,17.f);
            details_[i]=detail;
            fill(detail,Color(240,68,54,40));
            label(L"상세",detail.X+6,detail.Y,11,gold,true);
        }
        g.Restore(panel);
        std::wstring info=deploy?L"드래곤 둘을 눌러 교환 · 구역 버튼으로 전진 요격 / 거점 수비 선택":fighting?
            (paused_?L"일시정지":L"구역이 비면 양옆 드래곤이 빈 방어선을 이어받아."):
            phase==LegionDefense::Phase::Victory?L"방어 성공  ·  수호 거점을 지켰어.":L"방어 실패  ·  기존 저장에는 영향을 주지 않아.";
        if(fighting && !paused_ && run_.wave()==LegionDefense::waves)
            info=L"주황 표식은 공성 갑옷 · 몰려올 때 허리케인 [H]으로 파괴";
        if(fighting && !paused_ && run_.nextSiegeShock()>=0.f && run_.nextSiegeShock()<=2.6f)
            info=L"공성 충격 "+std::to_wstring(static_cast<int>(std::ceil(run_.nextSiegeShock())))+
                 L"초 전 · 수호 물약 [P]으로 대비";
        if(fighting && !paused_ && alarm.elapsed<2.f && alarm.kind!=Alert::None)
            info=std::to_wstring(alarm.sector+1)+(alarm.kind==Alert::Breach?
                 L"구역에서 돌파  ·  거점 −"+std::to_wstring(alarm.loss):L"구역 수비 붕괴  ·  인접 방어선 확장");
        label(info,34,717,15,fighting && alarm.elapsed<2.f && alarm.kind!=Alert::None?gold:light,true);
        windowButton_={700,712,151,32};
        fill(windowButton_,Color(235,53,48,39));
        label(fullscreen_?L"창 모드 [F11]":L"전체 화면 [F11]",710,717,13,light,true);
        action_={850+panelShift_,710,191,36};
        fill(action_,Color(255,115,81,49));
        label(deploy?L"웨이브 시작  [Space]":fighting?(paused_?L"재개  [Space]":L"일시정지  [Space]"):L"다시 배치  [Space]",865+panelShift_,717,14,light,true);
        drawEnemyTip(g,fill,label);
        potionShop_.draw(g,run_,fill,label);
        g.Restore(page);
        stampPaint(&PaintBreakdown::hud);
    }
    // These accents share the entrance clock, not the geometry or motion.
    static void drawThemedEntrance(Gdiplus::Graphics& g,int theme,Vec2 at,int side,float q,float power,bool release) {
        using namespace Gdiplus;
        if(power<=0.f) return;
        const auto ink=[&](int a,int r,int gr,int b) {
            return Color(static_cast<BYTE>(std::clamp(a*power,0.f,255.f)),r,gr,b);
        };
        const float x=at.x,y=at.y-22.f;
        if(theme==1) {
            // Furnace: horizontal vents light in succession, then throw hot sparks into the road.
            for(int j=0;j<3;++j) {
                const float row=y+9.f*j-12.f, span=release?16.f+31.f*q:9.f+8.f*q+j*3.f;
                if(!release && q<j*.18f) continue;
                Pen stain(ink(82,255,82,16),6.f),light(ink(227,255,184,76),2.f);
                g.DrawLine(&stain,x-span,row,x+span,row);
                g.DrawLine(&light,x-span*.72f,row,x+span*.72f,row);
            }
            if(release) for(int j=0;j<7;++j) {
                const float px=x+side*(6.f+q*(33.f+5.f*j));
                const float py=y+6.f*(j-3)-17.f*q+24.f*q*q;
                Pen spark(ink(227,255,218,124),1.5f);
                g.DrawLine(&spark,px-side*(5.f+q*6.f),py+2.f,px,py);
            }
        } else if(theme==2) {
            // Abyss: the red cut forks and separates vertically, leaving torn edges.
            for(int j=-1;j<=1;j+=2) {
                const float open=(release?6.f+11.f*q:2.f+6.f*q)*j;
                PointF tear[]={{x+open-3.f,y-39.f},{x+open+8.f,y-22.f},{x+open-6.f,y-8.f},
                    {x+open+3.f,y+9.f},{x+open-4.f,y+21.f}};
                Pen glow(ink(115,255,25,32),7.f),core(ink(250,255,97,83),2.f);
                g.DrawLines(&glow,tear,5);g.DrawLines(&core,tear,5);
            }
        } else if(theme==3) {
            // Bone: wisps spiral upwards around the arch, then drift down the lane.
            for(int j=0;j<5;++j) {
                const float a=q*(release?3.3f:4.5f)+j*1.256637f;
                const float px=x+std::sin(a)*(22.f+12.f*q)+(release?side*25.f*q:0.f);
                const float py=y+std::cos(a)*11.f-(release?8.f+25.f*q:21.f*q);
                Pen wisp(ink(177,79,226,190),3.3f);
                g.DrawArc(&wisp,px-6.f,py-6.f,12.f,12.f,30.f+j*51.f,135.f);
                SolidBrush head(ink(246,184,255,226));g.FillEllipse(&head,px-1.8f,py-4.f,3.6f,3.6f);
            }
        } else if(theme==4) {
            // Shadow: alternating smoke curls fold into the slit, then unravel along the ground.
            for(int j=0;j<4;++j) {
                const float spread=release?9.f+34.f*q:32.f-21.f*q;
                const float lean=(j%2?1.f:-1.f)*spread+(release?side*19.f*q:0.f);
                const float dy=j*9.f-11.f;
                Pen soot(ink(169,28,21,52),9.f),edge(ink(172,151,121,233),2.1f);
                soot.SetStartCap(LineCapRound);soot.SetEndCap(LineCapRound);
                for(Pen* pen:{&soot,&edge})
                    g.DrawBezier(pen,x+lean,y+dy+16.f,x+lean*1.32f,y+dy-10.f,
                        x-lean*.22f,y+dy+5.f,x+lean*.13f,y+dy-8.f);
            }
        }
    }
    void drawEntryActivity(Gdiplus::Graphics& g,int sector,bool fighting) {
        using namespace Gdiplus;
        if(!fighting) return;
        const auto& region=run_.regions()[sector];
        const auto& burst=entryBursts_[sector];
        const auto draw=[&](int frame,Vec2 at,float wide,float high,float alpha) {
            auto* sprite=entryFx_[frame].get();
            if(!sprite || alpha<=0.f) return;
            const ColorMatrix fade{{{1,0,0,0,0},{0,1,0,0,0},{0,0,1,0,0},
                                    {0,0,0,alpha,0},{0,0,0,0,1}}};
            ImageAttributes opacity;opacity.SetColorMatrix(&fade);
            g.DrawImage(sprite,Gdiplus::RectF(at.x-wide*.5f,at.y-high*.66f,wide,high),0,0,
                static_cast<float>(sprite->GetWidth()),static_cast<float>(sprite->GetHeight()),UnitPixel,&opacity);
        };
        const int theme=terrainKeys_[sector];
        const int side=LegionDefense::route(sector,0,LegionDefense::entryX).x>
            LegionDefense::route(sector,0,LegionDefense::entryX-1.f).x?-1:1;
        constexpr float warning=.62f;
        const float remaining=run_.nextIn(sector);
        if(region.spawned<region.quota && remaining<warning) {
            // If the global cap delays an entrance, keep the window charged without playing a false release.
            const float charge=1.f-remaining/warning;
            const float pulse=.88f+.12f*std::sin(static_cast<float>(run_.age())*16.f);
            const auto at=LegionDefense::route(sector,region.spawned,LegionDefense::entryX);
            if(theme) drawThemedEntrance(g,theme,at,side,charge,(.23f+.66f*charge)*pulse,false);
            else draw(0,at,52.f+17.f*charge,66.f+22.f*charge,(.23f+.66f*charge)*pulse);
        }
        if(burst.order<0 || burst.elapsed>=.46f) return;
        const auto at=LegionDefense::route(sector,burst.order,LegionDefense::entryX);
        const auto type=run_.arrival(sector,burst.order);
        const float scale=type==LegionDefense::Arrival::Boss?1.36f:type==LegionDefense::Arrival::Hunter?1.14f:1.f;
        const float t=burst.elapsed;
        if(theme) {
            const float q=t/.46f;
            drawThemedEntrance(g,theme,at,side,q,std::min(1.f,scale*(1.f-q*q)),true);
            return;
        }
        if(t<.22f) {
            const float q=t/.22f;
            draw(1,at,(80.f+29.f*q)*scale,(102.f+18.f*q)*scale,1.f-q*q);
        }
        if(t>.10f) {
            const float q=(t-.10f)/.36f;
            draw(2,at,(90.f+39.f*q)*scale,(92.f+17.f*q)*scale,.90f*(1.f-q));
        }
    }
    static void drawTacticalFx(Gdiplus::Graphics& g,const World& world) {
        using namespace Gdiplus;
        const auto ring=[&](Vec2 p,float r,const Color& c) {
            SolidBrush fill(toneWithAlpha(c,32));Pen edge(c,2.f);
            g.FillEllipse(&fill,p.x-r,p.y-r,2*r,2*r);
            g.DrawEllipse(&edge,p.x-r,p.y-r,2*r,2*r);
        };
        const auto ray=[&](Vec2 a,Vec2 b,float width,const Color& c) {
            Pen spill(toneWithAlpha(c,55),width);spill.SetStartCap(LineCapRound);spill.SetEndCap(LineCapRound);
            Pen core(c,std::max(1.5f,width*.25f));
            g.DrawLine(&spill,a.x,a.y,b.x,b.y);g.DrawLine(&core,a.x,a.y,b.x,b.y);
        };
        const auto dragon=[&](const DragonActor& d) {
            if(!d.alive) return;
            const Color color(speciesDef(d.species).color|0xFF000000);
            if(d.breath && speciesDef(d.species).key!="shadow") {
                const auto& b=*d.breath;
                const Vec2 origin=b.origin;
                ray(origin,origin+b.aim*b.range,std::clamp(b.radius*.35f,8.f,38.f),color);
            }
            if(d.reforge) ring(d.pos,52.f,Color(145,255,145,74));
            if(d.emberSweep) ray(d.pos,d.pos+Vec2{d.emberSweep->left?-103.f:103.f,32.f},11.f,color);
        };
        dragon(world.dragon());
        for(const auto& member:world.party()) dragon(member.actor);
        for(const auto& z:world.dots()) if(!z.shadowSmoke) ring(z.pos,std::clamp(z.radius*.58f,14.f,86.f),
                                              z.bloodseal?Color(180,231,67,60):Color(128,114,194,179));
        for(const auto& z:world.skyRifts()) {
            ring(z.center,std::clamp(z.radius*.65f,20.f,67.f),Color(190,242,71,63));
            ray(z.center-Vec2{0.f,108.f},z.center,17.f,Color(239,253,106,91));
        }
        for(const auto& z:world.zones()) {
            if(z.defenseHunter) continue;
            const Color tell(171,240,119,78);
            if(z.shape==ZoneShape::Circle) ring(z.a,std::clamp(z.radius,16.f,102.f),tell);
            else ray(z.a,z.b,std::clamp(z.radius*.4f,8.f,36.f),tell);
        }
        for(const auto& f:world.fx()) {
            if(f.casterSpecies && speciesDef(*f.casterSpecies).key=="shadow") continue;
            if(f.t<0.f || f.t>std::min(.32f,f.duration)) continue;
            const Color ink((f.color&0xFFFFFF)|0xAC000000);
            if(f.type==FxType::RiftboltLink || f.type==FxType::Dash || f.type==FxType::LineBlast)
                ray(f.a,f.b,11.f,ink);
            else if(f.type==FxType::Hit || f.type==FxType::Ring)
                ring(f.a,std::clamp(f.radius*.40f+40.f*f.t,10.f,52.f),ink);
        }
        for(const auto& p:world.projectiles()) {
            if(!p.alive || (p.casterSpecies && speciesDef(*p.casterSpecies).key=="shadow")) continue;
            const Color color(p.casterSpecies?speciesDef(*p.casterSpecies).color|0xFF000000:0xFFD3C9A2);
            SolidBrush mark(color);g.FillEllipse(&mark,p.pos.x-5.f,p.pos.y-5.f,10.f,10.f);
        }
    }
    static Gdiplus::Color toneWithAlpha(Gdiplus::Color c,BYTE alpha) {
        return {alpha,c.GetR(),c.GetG(),c.GetB()};
    }
};

} // namespace dt::win
