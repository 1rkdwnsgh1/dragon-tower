#pragma once
#include "core/World.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>
#include <utility>

namespace dt {

// One continuous combat world. Sector assignment changes AI responsibility, never entity coordinates.
class LegionDefense {
public:
    enum class Phase { Deploy, Fighting, Victory, Defeat };
    struct Sector {
        std::vector<size_t> members;
        int spawned=0, quota=0, leaked=0;
        float nextSpawn=0.f;
        bool broken=true;
    };
    static constexpr int waves=6, maxIntegrity=22, maxEnemies=24, sectors=4;
    static constexpr float size=1040.f, radius=492.f, gate=61.f, timeLimit=85.f;
    inline static const Vec2 center{size*.5f,size*.5f};
    static constexpr float pi=3.1415926536f;
    static Vec2 point(float angle,float radius) {
        return center+Vec2{std::cos(angle),std::sin(angle)}*radius;
    }
    void reset(const std::vector<DragonRecord>& roster) {
        roster_.clear();
        for (const auto& d:roster) if (d.alive) roster_.push_back(d);
        hp_.assign(roster_.size(),-1.f);
        lineup_.resize(roster_.size());
        for (size_t i=0;i<lineup_.size();++i) lineup_[i]=i;
        phase_=Phase::Deploy; wave_=1; integrity_=maxIntegrity; age_=0.f;
        sectors_={};
        makeWorld();
    }
    Phase phase() const {return phase_;}
    int wave() const {return wave_;}
    int integrity() const {return integrity_;}
    float age() const {return age_;}
    const auto& regions() const {return sectors_;}
    const auto& owners() const {return owners_;}
    const auto& roster() const {return roster_;}
    const auto& lineup() const {return lineup_;}
    float hp(size_t i) const {return hp_[i];}
    World& world() {return world_;}
    const World& world() const {return world_;}
    int slotSector(size_t slot) const {
        // With two defenders their starts are opposite; with four, use clockwise roster order.
        if (lineup_.size()<4 && slot>0) return slot==1?2:1;
        return static_cast<int>(slot%sectors);
    }
    int terrainIndex(int sector) const {
        for (size_t slot=0;slot<lineup_.size();++slot)
            if (slotSector(slot)==sector) return static_cast<int>(lineup_[slot]);
        return -1;
    }
    const DragonActor* actor(size_t index) const {
        for(size_t j=0;j<active_.size();++j)
            if(active_[j]==index) return j==0?&world_.dragon():&world_.party()[j-1].actor;
        return nullptr;
    }
    DragonActor* actor(size_t index) {
        return const_cast<DragonActor*>(std::as_const(*this).actor(index));
    }
    bool swapSlots(size_t a,size_t b) {
        if (phase_!=Phase::Deploy || a>=lineup_.size() || b>=lineup_.size()) return false;
        std::swap(lineup_[a],lineup_[b]); makeWorld(); return true;
    }
    int focusSector() const {return (wave_-1)%sectors;}
    bool start() {
        if (phase_!=Phase::Deploy || active_.empty()) return false;
        age_=0.f;
        const int normal[]={0,7,9,8,11,15,12};
        const float force=.42f+.58f*std::min<size_t>(4,active_.size())/4.f;
        for (int i=0;i<sectors;++i) {
            auto& s=sectors_[i];s.spawned=0;
            s.quota=std::max(2,static_cast<int>(std::round(normal[wave_]*force)))+
                    (wave_==4 && i==focusSector()?5:0);
            s.nextSpawn=.9f+.22f*i;
        }
        phase_=Phase::Fighting; return true;
    }
    void tick(float dt) {
        if (phase_!=Phase::Fighting || !(dt>0.f)) return;
        dt=std::min(dt,.05f); age_+=dt;
        world_.setDefenseSpawnSlots(std::max(0,maxEnemies-world_.aliveEnemyCount()));
        world_.updateCombat(dt,CombatMode::Auto,{});
        world_.updateFx(dt);
        world_.takeEvents();
        for(auto& e:world_.enemiesMutable()) {
            if(!e.alive || distance(e.pos,center)>gate) continue;
            e.alive=false;
            ++sectors_[World::defenseHalf(e.pos,center)/2].leaked;
            integrity_=std::max(0,integrity_-leakCost(e));
        }
        refreshCoverage();
        if (!integrity_ || owners_[0]<0) {phase_=Phase::Defeat;return;}
        int onBoard=world_.aliveEnemyCount();
        bool queued=world_.defenseHasQueuedSplits();
        // Round robin when nearly full so the same outer arc cannot monopolize the cap.
        for(int step=0;step<sectors;++step) {
            const int i=(firstSpawn_+step)%sectors; auto& s=sectors_[i];
            if(s.spawned<s.quota && age_>=s.nextSpawn && onBoard<maxEnemies) {
                spawn(i,s.spawned++); ++onBoard;
                s.nextSpawn=age_+(wave_>=5?1.40f:1.85f);
            }
            queued|=s.spawned<s.quota;
        }
        firstSpawn_=(firstSpawn_+1)%sectors;
        if(age_>=timeLimit) {
            int penalty=0;
            for(const auto& e:world_.enemies()) if(e.alive) {
                penalty+=leakCost(e);++sectors_[World::defenseHalf(e.pos,center)/2].leaked;
            }
            for(auto& s:sectors_) {s.leaked+=s.quota-s.spawned;penalty+=s.quota-s.spawned;}
            integrity_=std::max(0,integrity_-penalty);
            world_.clearEnemies(false);
            if(!integrity_) phase_=Phase::Defeat;
            else finishWave();
        } else if(!queued && !onBoard) finishWave();
    }
private:
    World world_;
    std::array<Sector,sectors> sectors_{};
    std::array<int,8> owners_{};
    std::vector<DragonRecord> roster_;
    std::vector<size_t> lineup_,active_;
    std::vector<float> hp_;
    int wave_=1,integrity_=maxIntegrity,firstSpawn_=0;
    Phase phase_=Phase::Deploy;
    float age_=0.f;
    static int leakCost(const Enemy& e) {return enemyDef(e.kind).role==EnemyRole::Boss?5:1;}
    void refreshCoverage() {
        for(auto& s:sectors_) {
            s.broken=true;
            for(size_t i:s.members) {const auto* d=actor(i);if(d && d->alive){s.broken=false;break;}}
        }
        for(int half=0;half<8;++half) {
            const int sector=half/2;
            if(!sectors_[sector].broken) {owners_[half]=sector;continue;}
            int best=-1, delta=9;
            // Measure circular distance from half-sector center to each living quadrant center.
            for(int i=0;i<sectors;++i) if(!sectors_[i].broken) {
                int d=std::abs((half*2+1)-(i*4+2));d=std::min(d,16-d);
                if(d<delta) {delta=d;best=i;}
            }
            owners_[half]=best;
        }
        world_.setDefenseArena(center,radius,gate,owners_);
    }
    void makeWorld() {
        world_=World{};active_.clear();firstSpawn_=0;
        world_.setBounds({0,0,size,size});
        world_.setProjectileViewport({0,0,size,size});
        world_.setDefenseCombat(true);
        world_.seed(970213u+static_cast<unsigned>(wave_*51));
        for(auto& s:sectors_) s.members.clear();
        for(size_t slot=0;slot<lineup_.size();++slot) {
            const auto i=lineup_[slot];const auto& rec=roster_[i];const int sector=slotSector(slot);
            if(hp_[i]==0.f) continue;
            auto& members=sectors_[sector].members;
            const size_t n=members.size();
            const Vec2 pos=point((sector+.5f)*pi*.5f+static_cast<float>(int(n%3))*.17f,
                                 std::max(125.f,309.f-46.f*static_cast<float>(n)));
            DragonActor* actor=nullptr;
            if(active_.empty()) {
                world_.setupDragon(rec.species,rec.level,hp_[i],pos);
                world_.setSlots({-1,-1,-1,-1});actor=&world_.dragon();
            } else {
                world_.addAlly(rec.species,rec.level,hp_[i],pos,{-1,-1,-1,-1},rec.id);
                actor=&world_.party().back().actor;
            }
            actor->awakened=rec.awakened;actor->defenseSector=sector;actor->defenseAnchor=pos;
            actor->facing={pos.x<center.x?-1.f:1.f,0.f};
            active_.push_back(i);members.push_back(i);
        }
        if(active_.empty()) world_.dragon().alive=false;
        refreshCoverage();
    }
    void finishWave() {
        for(size_t i:active_) {const auto* d=actor(i); hp_[i]=d->alive?d->hp:0.f;}
        if(wave_==waves) {phase_=Phase::Victory;return;}
        ++wave_;phase_=Phase::Deploy;makeWorld();
    }
    void spawn(int source,int order) {
        const bool boss=wave_==6 && source==focusSector() && order==0;
        const bool fast=!boss && ((wave_==2 && order%3!=0) || (wave_>=4 && order%4==2));
        const bool heavy=!boss && (wave_==3 || (wave_>=4 && order%5==3));
        EnemyKind kind=defaultMelee();
        enemyFromKey(boss?"slime-king":heavy?"ogre":fast?"goblin":order%3==2?"lich":"slime",kind);
        int maxLevel=1;
        for(const auto& d:roster_) maxLevel=std::max(maxLevel,d.level);
        const int lev=std::clamp(maxLevel/2+wave_-2,1,26);
        constexpr float openings[]={.20f,.71f,.43f,.82f,.32f,.59f,.13f};
        Enemy& e=world_.spawnEnemy(kind,lev,point((source+openings[order%7])*pi*.5f,radius-9.f),false);
        e.hp=e.maxHp*=boss?1.12f:heavy?.90f:.66f;
        e.atk*=boss?.68f:.57f;
        if(fast) {e.defenseRush=true;e.speed=std::max(97.f,e.speed*1.12f);}
    }
};
} // namespace dt
