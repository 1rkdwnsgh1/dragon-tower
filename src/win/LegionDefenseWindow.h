#pragma once
#include "Renderer.h"
#include "Sprites.h"
#include "WinCommon.h"
#include "Platform.h"
#include "core/LegionDefense.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace dt::win {

class LegionDefenseWindow {
public:
    bool open(HINSTANCE instance,HWND owner,const std::vector<DragonRecord>& stable,
              const DragonRecord& active,const Sprites& sprites) {
        if (hwnd_) {SetForegroundWindow(hwnd_);return true;}
        roster_=stable;
        const auto current=std::find_if(roster_.begin(),roster_.end(),
            [&](const DragonRecord& d){return d.id==active.id;});
        if (current!=roster_.end()) *current=active;
        else if (active.alive) roster_.push_back(active);
        if (roster_.empty()) return false;
        run_.reset(roster_); selected_=-1; accumulator_=clock_=drawBudget_=0.f;paused_=false;
        sprites_=&sprites;
        if (!renderer_.init()) return false;
        WNDCLASSW wc{};
        wc.lpfnWndProc=proc;wc.hInstance=instance;wc.lpszClassName=L"DragonTowerLegionDefense";
        wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        if (!RegisterClassW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return false;
        HWND window=CreateWindowExW(0,wc.lpszClassName,L"Dragon Tower | 용군단 방어전",
            WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,CW_USEDEFAULT,CW_USEDEFAULT,1120,800,
            owner,nullptr,instance,this);
        if (!window) {renderer_.shutdown();return false;}
        ShowWindow(window,SW_SHOWNORMAL);
        UpdateWindow(window);
        return true;
    }
    static int capture(const std::filesystem::path& output,const Sprites& sprites,
                       const std::vector<DragonRecord>& roster) {
        using namespace Gdiplus;
        LegionDefenseWindow board;
        board.run_.reset(roster); board.sprites_=&sprites;
        if (!board.renderer_.init() || board.run_.laneCount()!=4) return 2;
        std::error_code ec;
        std::filesystem::create_directories(output,ec);
        if (ec) return 3;
        CLSID png{};
        if (FAILED(CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}",&png))) return 3;
        const auto snap=[&](const wchar_t* name) {
            Bitmap frame(1120,790,PixelFormat32bppPARGB);
            {Graphics canvas(&frame);board.draw(canvas,1120,790);canvas.Flush(FlushIntentionSync);}
            return frame.Save((output/name).c_str(),&png,nullptr)==Ok;
        };
        if (!snap(L"legion-deploy.png") || !board.run_.start()) return 3;
        for (int i=0;i<515;++i) {board.run_.tick(1.f/60.f);board.clock_+=1.f/60.f;}
        if (!snap(L"legion-combat.png") || board.run_.phase()!=LegionDefense::Phase::Fighting) return 4;
        auto& failed=board.run_.lanes()[1].world;
        failed.dragon().alive=false;failed.dragon().hp=0.f;
        for(auto& ally:failed.party()) {ally.actor.alive=false;ally.actor.hp=0.f;}
        for (int i=0;i<12;++i) {board.run_.tick(1.f/60.f);board.clock_+=1.f/60.f;}
        const auto& l=board.run_.lanes()[1];
        if (!l.broken || l.left<0 || l.right<0 || !snap(L"legion-redistribution.png")) return 4;
        return 0;
    }
    bool active() const { return hwnd_!=nullptr; }
    void close() {if(hwnd_) DestroyWindow(hwnd_);}
    void tick(float dt) {
        if (!hwnd_ || paused_ || IsIconic(hwnd_) || run_.phase()!=LegionDefense::Phase::Fighting) return;
        clock_+=dt;
        accumulator_+=std::clamp(dt,0.f,.10f);
        int steps=0;
        while (accumulator_>=1.f/60.f && steps++<6) {
            run_.tick(1.f/60.f); accumulator_-=1.f/60.f;
        }
        // All lanes are redrawn in one bounded pass, not four layered Windows surfaces.
        drawBudget_+=dt;
        if (drawBudget_>=.031f || run_.phase()!=LegionDefense::Phase::Fighting) {drawBudget_=0.f;InvalidateRect(hwnd_,nullptr,FALSE);}
    }
private:
    HWND hwnd_=nullptr;
    const Sprites* sprites_=nullptr;
    Renderer renderer_;
    LegionDefense run_;
    std::vector<DragonRecord> roster_;
    std::unique_ptr<Gdiplus::Bitmap> back_;
    std::vector<std::pair<Gdiplus::RectF,int>> chips_;
    Gdiplus::RectF action_{};
    int selected_=-1;
    float accumulator_=0.f,clock_=0.f,drawBudget_=0.f,zoom_=1.f,offX_=0.f,offY_=0.f;
    bool paused_=false;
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
            case WM_SIZE:InvalidateRect(h,nullptr,FALSE);return 0;
            case WM_PAINT:self->paint(h);return 0;
            case WM_LBUTTONUP:
                self->click(static_cast<short>(LOWORD(lp)),static_cast<short>(HIWORD(lp)));return 0;
            case WM_KEYDOWN:
                if(wp==VK_ESCAPE) self->close();
                else if(wp==VK_SPACE && !(lp & (1ll<<30))) self->pressMain();
                return 0;
            case WM_NCDESTROY:
                self->hwnd_=nullptr;self->back_.reset();self->renderer_.shutdown();self->sprites_=nullptr;
                SetWindowLongPtrW(h,GWLP_USERDATA,0);
                return DefWindowProcW(h,msg,wp,lp);
        }
        return DefWindowProcW(h,msg,wp,lp);
    }
    void pressMain() {
        const auto p=run_.phase();
        if(p==LegionDefense::Phase::Deploy) {run_.start();selected_=-1;}
        else if(p==LegionDefense::Phase::Fighting) paused_=!paused_;
        else {run_.reset(roster_);selected_=-1;paused_=false;}
        InvalidateRect(hwnd_,nullptr,FALSE);
    }
    void click(float x,float y) {
        const Gdiplus::PointF p((x-offX_)/zoom_,(y-offY_)/zoom_);
        if(action_.Contains(p)) {pressMain();return;}
        if(run_.phase()!=LegionDefense::Phase::Deploy) return;
        for(const auto& [rect,i]:chips_) if(rect.Contains(p)) {
            if(selected_<0) selected_=i;
            else {
                if(selected_!=i) run_.swapSlots(static_cast<size_t>(selected_),static_cast<size_t>(i));
                selected_=-1;
            }
            InvalidateRect(hwnd_,nullptr,FALSE);
            return;
        }
    }
    void paint(HWND h) {
        using namespace Gdiplus;
        PAINTSTRUCT ps{};HDC dc=BeginPaint(h,&ps);
        RECT rc{};GetClientRect(h,&rc);
        const int w=rc.right,hp=rc.bottom;
        if(w>0 && hp>0 && sprites_) {
            if(!back_ || back_->GetWidth()!=static_cast<UINT>(w) || back_->GetHeight()!=static_cast<UINT>(hp))
                back_=std::make_unique<Bitmap>(w,hp,PixelFormat32bppPARGB);
            if(back_->GetLastStatus()==Ok) {
                {Graphics canvas(back_.get());draw(canvas,w,hp);canvas.Flush(FlushIntentionSync);}
                Graphics front(dc);front.DrawImage(back_.get(),0,0,w,hp);
            }
        }
        EndPaint(h,&ps);
    }
    void draw(Gdiplus::Graphics& g,int w,int h) {
        using namespace Gdiplus;
        auto fill=[&](const Gdiplus::RectF& r,const Color& c){SolidBrush b(c);g.FillRectangle(&b,r);};
        FontFamily family(L"Malgun Gothic");
        auto label=[&](const std::wstring& s,float x,float y,float size,const Color& c,bool bold=false){
            SolidBrush b(c); Font font(&family,size,bold?FontStyleBold:FontStyleRegular,UnitPixel);
            g.DrawString(s.c_str(),static_cast<INT>(s.size()),&font,PointF(x,y),&b);
        };
        const Color light(255,237,222,190), soft(255,157,171,190), gold(255,231,162,77);
        g.Clear(Color(255,13,18,25));
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAlias);
        g.SetInterpolationMode(InterpolationModeBilinear);
        const float designW=1080.f, designH=145.f+154.f*static_cast<float>(std::max(1,run_.laneCount()));
        zoom_=std::max(.02f,std::min(w/designW,h/designH));
        offX_=(w-designW*zoom_)*.5f;offY_=(h-designH*zoom_)*.5f;
        auto page=g.Save();
        g.TranslateTransform(offX_,offY_);g.ScaleTransform(zoom_,zoom_);
        const auto phase=run_.phase();
        const bool deploy=phase==LegionDefense::Phase::Deploy;
        const bool fighting=phase==LegionDefense::Phase::Fighting;
        label(L"용군단 방어전",20,12,27,light,true);
        label(L"웨이브 "+std::to_wstring(run_.wave())+L" / 6  ·  출전 "+std::to_wstring(run_.roster().size())+L"마리",22,50,15,soft);
        label(L"거점 내구도  "+std::to_wstring(run_.integrity())+L" / "+std::to_wstring(LegionDefense::maxIntegrity),760,17,17,light,true);
        fill({762,46,280,8},Color(255,50,61,73));
        fill({762,46,280.f*run_.integrity()/LegionDefense::maxIntegrity,8},gold);
        if(fighting) label(L"남은 시간 "+std::to_wstring(std::max(0,static_cast<int>(std::ceil(LegionDefense::timeLimit-run_.age()))))+L"초",760,59,13,soft);
        chips_.clear();
        for(int i=0;i<run_.laneCount();++i) {
            const auto& lane=run_.lanes()[i];
            const float y=83.f+154.f*i;
            const Gdiplus::RectF panel(20,y,1040,143);
            fill(panel,lane.broken?Color(255,53,29,37):Color(255,25,34,47));
            fill({20,y+114,1040,29},lane.broken?Color(255,68,34,44):Color(255,32,44,59));
            fill({71,y+31,2,111},lane.broken?Color(255,175,88,85):Color(255,204,142,71));
            fill({1029,y+31,4,111},Color(255,90,107,130));
            label(L"0"+std::to_wstring(i+1)+L"  통로",29,y+6,15,light,true);
            label(deploy?run_.threat(i):lane.broken?L"붕괴 · 양옆으로 전선 확장":run_.threat(i),
                  125,y+6,14,lane.broken?Color(255,255,134,117):soft);
            if(!lane.broken && sprites_) {
                const auto st=g.Save();
                g.SetClip(Gdiplus::RectF(20,y+29,1040,114),CombineModeIntersect);
                g.TranslateTransform(20.f,y);
                renderer_.drawAnimationPreview(g,lane.world,*sprites_,clock_,true,true,1.f,true,false,false,{},true);
                g.Restore(st);
            } else if(fighting && lane.broken) {
                // The band changes ownership, and upcoming enemies flow to those lanes.
                const auto name=[](int n){return n<0?std::wstring():std::to_wstring(n+1)+L"번 통로";};
                const bool both=lane.left>=0 && lane.right>=0;
                if(lane.left>=0) fill({23,y+40,both?514.f:1034.f,64},Color(255,66,45,59));
                if(lane.right>=0) fill({both?540.f:23.f,y+40,both?514.f:1034.f,64},Color(255,47,58,73));
                if(lane.left>=0) label(L"←  "+name(lane.left)+L"가 이어서 수비",153,y+61,16,light,true);
                if(lane.right>=0) label(name(lane.right)+L"가 이어서 수비  →",both?686.f:420.f,y+61,16,light,true);
            }
            if(deploy) {
                int n=0;
                for (size_t slot=static_cast<size_t>(i);slot<run_.lineup().size();slot+=static_cast<size_t>(run_.laneCount())) {
                    const size_t index=run_.lineup()[slot];const auto& rec=run_.roster()[index];
                    const Gdiplus::RectF chip(579.f+static_cast<float>(n++)*150.f,y+6,143,29);
                    fill(chip,static_cast<int>(slot)==selected_?Color(255,116,81,48):Color(255,46,58,74));
                    label(widen(speciesDef(rec.species).name)+(run_.hp(index)==0.f?L" · 전투불능":L" "+std::to_wstring(rec.level)),chip.X+7,y+10,13,light);
                    chips_.push_back({chip,static_cast<int>(slot)});
                }
            } else {
                float xx=408.f;
                for(size_t j=0;j<lane.members.size();++j) {
                    const auto& a=j==0?lane.world.dragon():lane.world.party()[j-1].actor;
                    label(widen(speciesDef(a.species).name),xx,y+7,12,soft);
                    fill({xx,y+26,83,4},Color(255,67,67,78));
                    fill({xx,y+26,83.f*std::clamp(a.hp/std::max(1.f,a.stats.maxHp),0.f,1.f),4},Color(255,97,191,134));
                    xx+=120.f;
                }
                label(L"분담 "+std::to_wstring(lane.received)+L"  ·  돌파 "+std::to_wstring(lane.leaked),887,y+7,13,light);
            }
        }
        const float footer=88.f+154.f*std::max(1,run_.laneCount());
        const wchar_t* info=deploy?L"드래곤 표시를 두 번 선택해 자리를 교환 · 전투 중에는 자동 전투":
            fighting?(paused_?L"일시정지됨":L"적이 통과하면 거점 내구도가 줄어들어. 쓰러진 구역은 인접 구역이 분담해."):
            phase==LegionDefense::Phase::Victory?L"방어 성공 · 통로별 돌파 수로 배치를 돌아봐.":L"방어 실패 · 이번 전투는 보유 목록에 영향을 주지 않아.";
        label(info,21,footer+9.f,15,light,true);
        action_={850,footer,209,40};
        fill(action_,Color(255,112,75,47));
        label(deploy?L"웨이브 시작  [Space]":fighting?(paused_?L"계속  [Space]":L"일시정지  [Space]"):L"다시 배치  [Space]",
              872,footer+9.f,15,light,true);
        g.Restore(page);
    }
};

} // namespace dt::win
