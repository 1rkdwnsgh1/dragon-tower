#pragma once
#include "core/Game.h"
#include "core/LegionDefense.h"
#include "Sprites.h"
#include "Platform.h"
#include "WinCommon.h"

namespace dt::win {

// Overlay in the Legion design coordinate space. Its controls do not pause the battle.
class LegionPotionShop {
    using Phase=LegionDefense::Phase;
public:
    void bind(Game& game, const Sprites& sprites) {
        game_=&game; opened_=false;
        emblem_=sprites.loadLegionHud("anchor_potion");
        // Legion uses the same account inventory and item artwork as the main shop.
        static constexpr const char* keys[kPotionKinds]={
            "shop_icon_potion_small","shop_icon_potion_large","shop_icon_potion_fury",
            "shop_icon_potion_guard","shop_icon_potion_swift"
        };
        for(int i=0;i<kPotionKinds;++i) {
            const auto idx=static_cast<size_t>(i);
            icons_[idx].reset();
            const auto src=sprites.ui("default",keys[idx]);
            if(!src.valid()) continue;
            auto tile=std::make_unique<Gdiplus::Bitmap>(64,64,PixelFormat32bppPARGB);
            if(tile->GetLastStatus()!=Gdiplus::Ok) continue;
            {
                Gdiplus::Graphics canvas(tile.get());
                canvas.Clear(Gdiplus::Color(0,0,0,0));
                canvas.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
                canvas.DrawImage(src.bmp,0,0,64,64);
                canvas.Flush(Gdiplus::FlushIntentionSync);
            }
            icons_[idx]=std::move(tile);
        }
    }
    void reset() { game_=nullptr; opened_=false; emblem_.reset(); for(auto& icon:icons_) icon.reset(); }
    bool opened() const {return opened_;}
    bool dismiss() {
        if (!opened_) return false;
        opened_=false;
        return true;
    }
    bool toggle(const LegionDefense& run) {
        if (!game_ || (run.phase()!=Phase::Deploy && run.phase()!=Phase::Fighting)) return false;
        opened_=!opened_; message_.clear();
        return true;
    }
    bool click(LegionDefense& run,Gdiplus::PointF at) {
        if (!game_ || (run.phase()!=Phase::Deploy && run.phase()!=Phase::Fighting)) return false;
        if (button().Contains(at)) return toggle(run);
        if (!opened_ || !card().Contains(at)) return false;
        if (closeButton().Contains(at)) { dismiss(); return true; }
        for (int row=0;row<kPotionKinds;++row) {
            const auto potion=static_cast<PotionKind>(row);
            const auto item=shopItem(row);
            if (buyButton(row).Contains(at)) {
                const char* why=game_->shopBlockedReason(item);
                message_=why?widen(why):game_->buy(item)?L"배낭에 1개를 넣었어.":L"구매하지 못했어.";
                return true;
            }
            if (useButton(row).Contains(at)) {
                const char* why=game_->legionPotionBlockedReason(run,potion);
                message_=why?widen(why):game_->drinkLegionPotion(run,potion)?
                    L"생존한 출전 드래곤 모두에게 적용했어.":L"물약 사용에 실패했어.";
                return true;
            }
        }
        return true;
    }
    static Gdiplus::RectF button() {return {280.f,22.f,195.f,37.f};}
    static Gdiplus::RectF buyButton(int row) {return {365.f,236.f+46.f*row,85.f,30.f};}
    static Gdiplus::RectF useButton(int row) {return {458.f,236.f+46.f*row,81.f,30.f};}

    template<typename Fill,typename Label>
    void draw(Gdiplus::Graphics& g, const LegionDefense& run,const Fill& fill,const Label& label) const {
        using namespace Gdiplus;
        if (!game_ || (run.phase()!=Phase::Deploy && run.phase()!=Phase::Fighting)) return;
        const Color light(255,241,223,188), soft(255,177,174,168), gold(255,239,188,109);
        const auto boxed=[&](const Gdiplus::RectF& r,Color base,Color rim) {
            fill(r,base); Pen stroke(rim,1.f); g.DrawRectangle(&stroke,r);
        };
        const Color ink(255,43,38,29), edge(255,119,92,56), faint(255,77,70,57);
        boxed(button(),opened_?Color(255,97,70,43):ink,edge);
        const float nameX=emblem_?312.f:290.f;
        if(emblem_) g.DrawImage(emblem_.get(),Gdiplus::RectF(284.f,25.f,27.f,27.f));
        label(L"물약 상점 [P]",nameX,30.f,14.f,light,true);
        label(std::to_wstring(game_->save().credits)+L" C",421.f,32.f,11.f,gold,true);
        if (!opened_) return;
        const auto view=card();
        fill({view.X+5,view.Y+7,view.Width,view.Height},Color(145,5,8,9));
        boxed(view,Color(252,32,31,26),edge);
        label(L"전장 보급  ·  개인 배낭",66.f,164.f,21.f,light,true);
        label(std::to_wstring(game_->save().credits)+L" 크레딧",65.f,191.f,13.f,gold,true);
        boxed(closeButton(),ink,faint);
        label(L"닫기",498.f,163.f,13.f,soft,true);
        label(L"전원 적용 · "+std::to_wstring(run.liveDefenders())+L"마리",395.f,192.f,13.f,gold,true);
        label(run.phase()==Phase::Fighting?
            L"물약 1병이 생존한 출전 드래곤 모두에게 적용돼.":
            L"배치 중에는 구매만 가능. 물약은 전투가 시작된 뒤 사용할 수 있어.",66.f,212.f,13.f,soft,false);
        static const wchar_t* names[]={L"회복 물약 (소)",L"회복 물약 (대)",L"분노 물약",L"수호 물약",L"신속 물약"};
        static const wchar_t* stats[]={L"최대 체력 30%",L"최대 체력 60%",L"공격력 상승 · 20초",L"피해 감소 · 15초",L"쿨타임 가속 · 20초"};
        const Color tints[]={Color(255,221,102,111),Color(255,245,126,153),Color(255,235,146,83),
                             Color(255,105,181,155),Color(255,136,163,231)};
        for (int row=0;row<kPotionKinds;++row) {
            const float y=236.f+46.f*row;
            const PotionKind potion=static_cast<PotionKind>(row);
            const ShopItem item=shopItem(row);
            fill({63.f,y-3.f,477.f,39.f},row%2?Color(255,43,39,31):Color(255,39,36,30));
            if(auto* icon=icons_[static_cast<size_t>(row)].get()) {
                g.DrawImage(icon,Gdiplus::RectF(64.f,y-3.f,39.f,39.f));
            } else {
                SolidBrush glass(tints[row]);
                Pen trim(light,1.f);
                g.FillRectangle(&glass,78.f,y+8.f,12.f,15.f); g.DrawRectangle(&trim,78.f,y+8.f,12.f,15.f);
                g.DrawLine(&trim,81.f,y+5.f,87.f,y+5.f);
            }
            label(names[row],106.f,y+0.f,13.f,light,true);
            label(stats[row],106.f,y+17.f,11.f,soft,false);
            const int stock=potion==PotionKind::Guard?run.finalGuardStock():0;
            const auto count=std::to_wstring(game_->save().potion(potion));
            label(stock?L"보유 "+count+L" +보급":L"보유 "+count,269.f,y+8.f,13.f,gold,true);
            const bool canBuy=!game_->shopBlockedReason(item);
            const bool canUse=!game_->legionPotionBlockedReason(run,potion);
            boxed(buyButton(row),canBuy?Color(255,88,64,38):ink,canBuy?edge:faint);
            boxed(useButton(row),canUse?Color(255,58,86,69):ink,canUse?Color(255,101,144,115):faint);
            label(std::to_wstring(game_->shopPrice(item))+L" C 구매",371.f,y+7.f,12.f,canBuy?gold:soft,true);
            label(L"사용",483.f,y+6.f,13.f,canUse?light:soft,true);
        }
        label(message_.empty()?L"물약과 크레딧은 원래 저장의 배낭과 함께 써.":message_,67.f,477.f,13.f,gold,true);
    }
private:
    Game* game_=nullptr;
    bool opened_=false;
    std::wstring message_;
    std::unique_ptr<Gdiplus::Bitmap> emblem_;
    std::array<std::unique_ptr<Gdiplus::Bitmap>,kPotionKinds> icons_{};
    static Gdiplus::RectF card(){return {48.f,151.f,508.f,354.f};}
    static Gdiplus::RectF closeButton(){return {489.f,158.f,52.f,25.f};}
    static ShopItem shopItem(int row) {
        return static_cast<ShopItem>(static_cast<int>(ShopItem::PotionSmall)+row);
    }

};
} // namespace dt::win
