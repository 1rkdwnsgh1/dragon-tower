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
        if (!board.renderer_.init() || board.run_.lineup().size()<4) return 2;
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
        if (!snap(L"legion-deploy.png") || !board.run_.swapSlots(1,2) ||
            !snap(L"legion-swapped.png") || !board.run_.swapSlots(1,2) || !board.run_.start()) return 3;
        for (int i=0;i<390;++i) {board.run_.tick(1.f/60.f);board.clock_+=1.f/60.f;}
        if (board.run_.phase()!=LegionDefense::Phase::Fighting || !snap(L"legion-combat.png")) return 4;
        for(size_t idx:board.run_.regions()[1].members)
            if(auto* d=board.run_.actor(idx)) {d->alive=false;d->hp=0.f;}
        for (int i=0;i<7;++i) {board.run_.tick(1.f/60.f);board.clock_+=1.f/60.f;}
        if (!board.run_.regions()[1].broken || board.run_.owners()[2]!=0 ||
            board.run_.owners()[3]!=2 || !snap(L"legion-redistribution.png")) return 4;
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
    std::unique_ptr<Gdiplus::Bitmap> back_,atlas_,terrain_;
    std::array<int,4> terrainKeys_{};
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
                self->hwnd_=nullptr;self->back_.reset();self->atlas_.reset();self->terrain_.reset();self->renderer_.shutdown();self->sprites_=nullptr;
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
    static int biome(const DragonRecord& r) {
        const auto& key=speciesDef(r.species).key;
        return key=="steel_dragon"?1:key=="demon"?2:key=="revenant"?3:key=="shadow"?4:0;
    }
    void updateTerrain() {
        using namespace Gdiplus;
        std::array<int,4> keys{};
        for(int i=0;i<4;++i) if(const int id=run_.terrainIndex(i);id>=0) keys[i]=biome(run_.roster()[id]);
        if(terrain_ && keys==terrainKeys_) return;
        terrainKeys_=keys;terrain_.reset();
        if(!atlas_ && sprites_) atlas_=sprites_->loadLegionTerrain();
        if(!atlas_) return;
        const int n=static_cast<int>(atlas_->GetHeight());
        if(n<32 || atlas_->GetWidth()!=static_cast<UINT>(n*5)) return;
        auto dest=std::make_unique<Bitmap>(n,n,PixelFormat32bppPARGB);
        Rect sourceRect(0,0,n*5,n),targetRect(0,0,n,n);
        BitmapData src{},dst{};
        if(atlas_->LockBits(&sourceRect,ImageLockModeRead,PixelFormat32bppARGB,&src)!=Ok) return;
        if(dest->LockBits(&targetRect,ImageLockModeWrite,PixelFormat32bppPARGB,&dst)!=Ok) {atlas_->UnlockBits(&src);return;}
        for(int y=0;y<n;++y) {
            const auto* in=static_cast<const BYTE*>(src.Scan0)+y*src.Stride;
            auto* out=static_cast<BYTE*>(dst.Scan0)+y*dst.Stride;
            for(int x=0;x<n;++x) {
                const float dx=(x+.5f)*2/n-1.f,dy=(y+.5f)*2/n-1.f;
                const float r=std::hypot(dx,dy);
                const float alpha=std::clamp((.951f-r)*n*.55f,0.f,1.f);
                if(alpha<=0.f) {for(int ch=0;ch<4;++ch) out[x*4+ch]=0;continue;}
                // Small irregular deviations align transitions with the shared relief.
                float quadrant=std::atan2(dy,dx)/(LegionDefense::pi*.5f)+
                    .05f*std::sin(dx*14.f+dy*7.f)+.022f*std::sin(dy*31.f-dx*11.f);
                const int edge=static_cast<int>(std::floor(quadrant+.5f));
                const float blend=.135f;
                float t=std::clamp((quadrant-edge+blend)/(2*blend),0.f,1.f);
                t=t*t*(3-2*t);
                const int a=keys[(edge+7)%4],b=keys[(edge+8)%4];
                const float neutral=1.f-std::clamp((r-.15f)*7.f,0.f,1.f);
                for(int ch=0;ch<3;++ch) {
                    const auto v=[&](int k) {return static_cast<float>(in[(x+k*n)*4+ch]);};
                    out[x*4+ch]=static_cast<BYTE>(((v(a)*(1-t)+v(b)*t)*(1-neutral)+neutral*v(0))*alpha);
                }
                out[x*4+3]=static_cast<BYTE>(255.f*alpha);
            }
        }
        dest->UnlockBits(&dst);atlas_->UnlockBits(&src);
        terrain_=std::move(dest);
    }
    void draw(Gdiplus::Graphics& g,int w,int h) {
        using namespace Gdiplus;
        auto fill=[&](const Gdiplus::RectF& r,const Color& c){SolidBrush b(c);g.FillRectangle(&b,r);};
        FontFamily family(L"Malgun Gothic");
        auto label=[&](const std::wstring& s,float x,float y,float size,const Color& c,bool bold=false){
            SolidBrush b(c);Font font(&family,size,bold?FontStyleBold:FontStyleRegular,UnitPixel);
            g.DrawString(s.c_str(),static_cast<INT>(s.size()),&font,PointF(x,y),&b);
        };
        const Color light(255,241,223,188),soft(255,168,176,183),gold(255,237,185,103);
        const std::array<Color,4> tones{Color(255,235,147,78),Color(255,215,139,108),
                                        Color(255,133,207,176),Color(255,152,168,226)};
        g.Clear(Color(255,14,19,23));
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAlias);
        g.SetInterpolationMode(InterpolationModeBilinear);
        constexpr float designW=1080.f,designH=760.f;
        zoom_=std::max(.02f,std::min(w/designW,h/designH));
        offX_=(w-designW*zoom_)*.5f;offY_=(h-designH*zoom_)*.5f;
        const auto page=g.Save();
        g.TranslateTransform(offX_,offY_);g.ScaleTransform(zoom_,zoom_);
        const auto phase=run_.phase();
        const bool deploy=phase==LegionDefense::Phase::Deploy;
        const bool fighting=phase==LegionDefense::Phase::Fighting;
        label(L"용군단 방어전",31,14,29,light,true);
        label(L"원형 방어 지도  /  "+std::to_wstring(run_.roster().size())+L"마리 출전",34,54,14,soft);
        label(L"웨이브  "+std::to_wstring(run_.wave())+L" / 6",524,28,19,gold,true);
        fill({28,77,1024,1},Color(255,63,58,48));

        constexpr float mx=26.f,my=79.f,side=630.f,worldSize=LegionDefense::size;
        const auto map=g.Save();
        g.TranslateTransform(mx,my);g.ScaleTransform(side/worldSize,side/worldSize);
        g.SetClip(Gdiplus::RectF(0,0,worldSize,worldSize),CombineModeIntersect);
        constexpr float c=worldSize*.5f,r=LegionDefense::radius;
        SolidBrush outer(Color(255,27,32,34));g.FillEllipse(&outer,c-r-7,c-r-7,2*r+14,2*r+14);
        updateTerrain();
        const Gdiplus::RectF arena(c-r,c-r,2*r,2*r);
        if(terrain_) g.DrawImage(terrain_.get(),Gdiplus::RectF(0,0,worldSize,worldSize));
        else {SolidBrush floor(Color(255,57,63,61));g.FillEllipse(&floor,arena);}
        Pen rim(Color(220,109,101,70),2.f);g.DrawEllipse(&rim,arena);
        const auto& cover=run_.owners();
        const auto& regions=run_.regions();
        for(int half=0;half<8;++half) {
            const int original=half/2,owner=cover[half];
            if(owner>=0 && owner!=original) {
                const auto shade=tones[owner];
                SolidBrush expansion(Color(51,shade.GetR(),shade.GetG(),shade.GetB()));
                g.FillPie(&expansion,arena.X,arena.Y,arena.Width,arena.Height,45.f*half,45.f);
                Pen mark(toneWithAlpha(shade,192),8.f);
                g.DrawArc(&mark,arena,45.f*half+2.f,41.f);
            }
            if(owner!=cover[(half+7)%8]) {
                const auto a=LegionDefense::point(half*LegionDefense::pi/4,76.f);
                const auto b=LegionDefense::point(half*LegionDefense::pi/4,r-8.f);
                Pen boundary(Color(132,214,207,169),2.f);boundary.SetDashStyle(DashStyleDash);
                g.DrawLine(&boundary,a.x,a.y,b.x,b.y);
            }
        }
        // Small inward-pointing chevrons identify the exterior openings without boxing the zones in.
        for(int half=0;half<8;++half) {
            const float bearing=(static_cast<float>(half)+.5f)*LegionDefense::pi/4.f;
            const auto tip=LegionDefense::point(bearing,r-16.f);
            const auto a=LegionDefense::point(bearing-.012f,r-1.f);
            const auto b=LegionDefense::point(bearing+.012f,r-1.f);
            PointF chevron[]={{a.x,a.y},{tip.x,tip.y},{b.x,b.y}};
            Pen arrival(Color(150,215,125,105),2.5f);
            g.DrawLines(&arrival,chevron,3);
        }
        const auto gate=[&](float gr) {return Gdiplus::RectF(c-gr,c-gr,gr*2,gr*2);};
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
        PointF crystal[]={{c,c-29},{c+17,c-1},{c,c+15},{c-17,c-1}};
        SolidBrush beacon(Color(255,255,198,92));g.FillPolygon(&beacon,crystal,4);

        if(sprites_) renderer_.drawAnimationPreview(g,run_.world(),*sprites_,clock_,true,true,1.f,true,false,false,{},true);
        Pen gateOverlay(Color(153,240,194,112),1.5f);
        g.DrawEllipse(&gateOverlay,gate(60.f));
        fill({c-45.f,c+24.f,90.f,25.f},Color(175,25,24,21));
        label(L"수호 거점",c-42.f,c+25.f,17,light,true);
        for(int i=0;i<4;++i) {
            const auto name=LegionDefense::point((i+.5f)*LegionDefense::pi*.5f,408.f);
            const auto tint=regions[i].broken?Color(255,196,134,122):tones[i];
            label(L"0"+std::to_wstring(i+1)+(regions[i].broken?L"  분담":L""),name.x-17,name.y-11,19,tint,true);
            for(size_t ix:regions[i].members) {
                const auto* d=run_.actor(ix);
                if(!d || !d->alive) continue;
                const float x=d->pos.x,y=d->pos.y+17.f;
                fill({x-31,y,62,5},Color(230,26,24,30));
                fill({x-31,y,62.f*std::clamp(d->hp/std::max(1.f,d->stats.maxHp),0.f,1.f),5},tones[i]);
            }
        }
        g.Restore(map);

        fill({676,98,365,604},Color(255,22,28,32));
        fill({676,98,365,1},Color(255,93,79,54));
        label(L"수호 거점",698,114,19,light,true);
        label(std::to_wstring(run_.integrity())+L" / "+std::to_wstring(LegionDefense::maxIntegrity),950,115,16,gold,true);
        fill({700,150,316,7},Color(255,49,54,56));
        fill({700,150,316.f*run_.integrity()/LegionDefense::maxIntegrity,7},gold);
        if(fighting) label(L"남은 시간   "+std::to_wstring(std::max(0,static_cast<int>(std::ceil(LegionDefense::timeLimit-run_.age()))))+L"초",698,168,14,soft);
        else label(deploy?L"드래곤 표기 두 개를 눌러 배치 교환":L"이번 방어전이 종료됐어",698,168,14,soft);
        chips_.clear();
        for(int i=0;i<4;++i) {
            const float y=208.f+115.f*i;
            fill({696,y,325,102},Color(255,29,37,41));
            fill({696,y,3,102},tones[i]);
            auto text=L"0"+std::to_wstring(i+1)+L" 구역";
            if(regions[i].broken) {
                const int a=cover[i*2],b=cover[i*2+1];
                if(a>=0) text+=L"   ·   "+std::to_wstring(a+1)+(b>=0 && b!=a?L" / "+std::to_wstring(b+1):L"")+L"구역 분담";
                else text+=L"   ·   수비 없음";
            } else if(!deploy) text+=L"   ·   돌파 "+std::to_wstring(regions[i].leaked);
            label(text,710,y+7,14,light,true);
            int n=0;
            for(size_t slot=0;slot<run_.lineup().size() && n<8;++slot) {
                if(run_.slotSector(slot)!=i) continue;
                const size_t index=run_.lineup()[slot];
                const auto& rec=run_.roster()[index];const auto* actor=run_.actor(index);
                const Gdiplus::RectF chip(708.f+76.f*(n%4),y+33.f+29.f*(n/4),73,24);
                ++n;
                fill(chip,static_cast<int>(slot)==selected_?Color(255,119,78,44):Color(255,49,57,61));
                const bool dead=!actor || !actor->alive;
                auto name=widen(speciesDef(rec.species).name);
                if(name.size()>5) name.resize(5);
                label(name,chip.X+5,chip.Y+3,12,dead?soft:light);
                if(!dead && !deploy) fill({chip.X+3,chip.Y+21,67.f*std::clamp(actor->hp/std::max(1.f,actor->stats.maxHp),0.f,1.f),2},tones[i]);
                if(deploy) chips_.push_back({chip,static_cast<int>(slot)});
            }
        }
        const wchar_t* info=deploy?L"외곽에서 진입하는 적을 막고 중앙 거점을 지켜.":fighting?
            (paused_?L"일시정지":L"구역이 비면 양옆 드래곤이 빈 방어선을 이어받아."):
            phase==LegionDefense::Phase::Victory?L"방어 성공  ·  수호 거점을 지켰어.":L"방어 실패  ·  기존 저장에는 영향을 주지 않아.";
        label(info,34,717,15,light,true);
        action_={850,710,191,36};
        fill(action_,Color(255,115,81,49));
        label(deploy?L"웨이브 시작  [Space]":fighting?(paused_?L"재개  [Space]":L"일시정지  [Space]"):L"다시 배치  [Space]",865,717,14,light,true);
        g.Restore(page);
    }
    static Gdiplus::Color toneWithAlpha(Gdiplus::Color c,BYTE alpha) {
        return {alpha,c.GetR(),c.GetG(),c.GetB()};
    }
};

} // namespace dt::win
