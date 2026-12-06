#pragma once
#include "core/World.h"
#include <algorithm>
#include <array>
#include <vector>

namespace dt {

// An isolated battle per lane. There is no route from this run to Game or its save writer.
class LegionDefense {
public:
    enum class Phase { Deploy, Fighting, Victory, Defeat };
    struct Lane {
        World world;
        std::vector<size_t> members;
        int spawned=0, quota=0, leaked=0;
        float nextSpawn=0.f;
        bool broken=false, evacuated=false;
        int left=-1,right=-1,received=0,sent=0;
        bool takeRight=false;
    };
    static constexpr int waves=6, maxIntegrity=22, maxEnemies=24;
    static constexpr float width=1040.f, height=143.f, ground=108.f, gateX=52.f;
    static constexpr float timeLimit=85.f;
    void reset(const std::vector<DragonRecord>& roster) {
        roster_.clear();
        for (const auto& d:roster) if (d.alive) roster_.push_back(d);
        hp_.assign(roster_.size(),-1.f);
        lineup_.resize(roster_.size());
        for (size_t i=0;i<lineup_.size();++i) lineup_[i]=i;
        laneCount_=std::min(4,static_cast<int>(roster_.size()));
        phase_=Phase::Deploy; wave_=1; integrity_=maxIntegrity; age_=0.f;
        lanes_={};
        for (auto& l:lanes_) l.leaked=0;
        makeLanes();
    }
    Phase phase() const { return phase_; }
    int laneCount() const { return laneCount_; }
    int wave() const { return wave_; }
    int integrity() const { return integrity_; }
    float age() const { return age_; }
    const auto& lanes() const { return lanes_; }
    auto& lanes() { return lanes_; }
    const auto& roster() const { return roster_; }
    const auto& lineup() const { return lineup_; }
    float hp(size_t i) const { return hp_[i]; }
    bool swapSlots(size_t a,size_t b) {
        if (phase_!=Phase::Deploy || a>=lineup_.size() || b>=lineup_.size()) return false;
        std::swap(lineup_[a],lineup_[b]); makeLanes(); return true;
    }
    int focusLane() const { return (wave_-1)%std::max(1,laneCount_); }
    const wchar_t* threat(int lane) const {
        if (wave_==6) return lane==focusLane()?L"보스 + 잔몹":L"잔몹 증원";
        if (wave_==2) return L"빠른 돌파병";
        if (wave_==3) return L"중장갑";
        if (wave_==4) return lane==focusLane()?L"집중 돌파":L"혼합 병력";
        if (wave_==5) return L"전 구역 압박";
        return L"잔몹 떼";
    }
    bool start() {
        if (phase_!=Phase::Deploy || laneCount_==0) return false;
        age_=0.f;
        for (int i=0;i<laneCount_;++i) {
            auto& l=lanes_[i]; l.spawned=0; l.quota=quota(i); l.nextSpawn=.9f+.22f*i;
        }
        phase_=Phase::Fighting; return true;
    }
    void tick(float dt) {
        if (phase_!=Phase::Fighting || dt<=0.f) return;
        dt=std::min(dt,.05f);
        age_+=dt;
        int alive=0, inField=0;
        for (int i=0;i<laneCount_;++i) inField+=lanes_[i].world.aliveEnemyCount();
        for (int i=0;i<laneCount_;++i) {
            auto& l=lanes_[i]; auto& w=l.world;
            if (!l.broken) {
                const int before=w.aliveEnemyCount();
                w.setDefenseSpawnSlots(std::max(0,maxEnemies-inField));
                w.updateCombat(dt,CombatMode::Auto,{});
                w.updateFx(dt);
                w.takeEvents(); // no permanent HP, XP, rewards or grave entries
                for (auto& e:w.enemiesMutable()) {
                    if (!e.alive || e.pos.x>gateX) continue;
                    e.alive=false; ++l.leaked;
                    integrity_=std::max(0,integrity_-(enemyDef(e.kind).role==EnemyRole::Boss?5:1));
                }
                inField+=w.aliveEnemyCount()-before;
                if (!hasDefender(l)) l.broken=true;
            }
            alive+=!l.broken;
        }
        if (!alive || !integrity_) {phase_=Phase::Defeat;return;}
        for (int i=0;i<laneCount_;++i) {
            auto& l=lanes_[i];
            if (!l.broken) continue;
            l.left=l.right=-1;
            for (int j=i-1;j>=0;--j) if (!lanes_[j].broken) {l.left=j;break;}
            for (int j=i+1;j<laneCount_;++j) if (!lanes_[j].broken) {l.right=j;break;}
            if (!l.evacuated) for (auto& e:l.world.enemiesMutable()) if (e.alive) {
                const int dest=route(i);
                lanes_[dest].world.receiveDefenseEnemy(e,{std::clamp(e.pos.x,115.f,width-38.f),ground});
                ++lanes_[dest].received; ++l.sent; e.alive=false;
            }
            if (!l.evacuated) {l.world.clearEnemies(false);l.evacuated=true;}
        }
        int onBoard=0; bool queued=false;
        for (int i=0;i<laneCount_;++i) onBoard+=lanes_[i].world.aliveEnemyCount();
        // A failed lane uses its original queue cadence, alternating its two nearest survivors.
        for (int i=0;i<laneCount_;++i) {
            auto& l=lanes_[i];
            if (l.spawned<l.quota && age_>=l.nextSpawn && onBoard<maxEnemies) {
                int dest=l.broken?route(i):i;
                if (lanes_[dest].world.aliveEnemyCount()<13) {
                    spawn(lanes_[dest].world,i,l.spawned);
                    if (dest!=i) {++lanes_[dest].received;++l.sent;}
                    ++l.spawned;++onBoard;
                    l.nextSpawn=age_+(wave_>=5?1.40f:1.85f);
                } else if (l.broken && l.left>=0 && l.right>=0) {
                    l.takeRight=!l.takeRight;
                }
            }
            queued|=l.spawned<l.quota || l.world.defenseHasQueuedSplits();
        }
        if (age_>=timeLimit) {
            // A stuck/heavily shielded enemy cannot hold the game open forever.
            for (int i=0;i<laneCount_;++i) {
                auto& l=lanes_[i];
                l.leaked+=l.world.aliveEnemyCount()+l.quota-l.spawned;
                integrity_-=l.world.aliveEnemyCount()+l.quota-l.spawned;
                l.world.clearEnemies(false); l.spawned=l.quota;
            }
            integrity_=std::max(0,integrity_);
            if (!integrity_) phase_=Phase::Defeat;
            else finishWave();
        } else if (!queued && !onBoard) finishWave();
    }
private:
    std::array<Lane,4> lanes_{};
    std::vector<DragonRecord> roster_;
    std::vector<size_t> lineup_;
    std::vector<float> hp_;
    int laneCount_=0,wave_=1,integrity_=maxIntegrity;
    Phase phase_=Phase::Deploy;
    float age_=0.f;
    static bool hasDefender(const Lane& l) {
        return l.world.dragon().alive || l.world.aliveAllyCount()>0;
    }
    int route(int lane) {
        auto& l=lanes_[lane];
        if (l.left<0) return l.right;
        if (l.right<0) return l.left;
        const int to=l.takeRight?l.right:l.left;
        l.takeRight=!l.takeRight;
        return to;
    }
    int quota(int lane) const {
        const int normal[]={0,7,9,8,11,15,12};
        return normal[wave_]+(wave_==4 && lane==focusLane()?5:0);
    }
    void makeLanes() {
        for (int i=0;i<laneCount_;++i) {
            auto& l=lanes_[i]; const int leaks=l.leaked;
            l=Lane{};l.leaked=leaks;
            auto& w=l.world;
            w.setBounds({0.f,0.f,width,height});
            w.setProjectileViewport({0.f,0.f,width,height});
            w.setDefenseCombat(true); w.seed(970213u+static_cast<unsigned>(wave_*51+i));
            // Draw members in their assigned order; 5+ dragons have rear positions.
            for (size_t slot=static_cast<size_t>(i);slot<lineup_.size();slot+=static_cast<size_t>(laneCount_)) {
                size_t idx=lineup_[slot]; const auto& rec=roster_[idx];
                if (hp_[idx]==0.f) continue;
                const float x=310.f-51.f*static_cast<float>(l.members.size());
                if (l.members.empty()) {
                    w.setupDragon(rec.species,rec.level,hp_[idx],{x,ground});
                    w.dragon().awakened=rec.awakened;
                    w.setSlots({-1,-1,-1,-1});
                } else {
                    w.addAlly(rec.species,rec.level,hp_[idx],{x,ground},{-1,-1,-1,-1},rec.id);
                    w.party().back().actor.awakened=rec.awakened;
                }
                l.members.push_back(idx);
            }
            if (l.members.empty()) w.dragon().alive=false;
            l.broken=l.members.empty();
        }
    }
    void finishWave() {
        for (int i=0;i<laneCount_;++i) {
            auto& l=lanes_[i]; const auto& w=l.world;
            for (size_t j=0;j<l.members.size();++j) {
                const auto& d=j==0?w.dragon():w.party()[j-1].actor;
                hp_[l.members[j]]=d.alive?d.hp:0.f;
            }
        }
        if (wave_==waves) {phase_=Phase::Victory;return;}
        ++wave_; phase_=Phase::Deploy; makeLanes();
    }
    void spawn(World& w,int source,int order) {
        const bool boss=wave_==6 && source==focusLane() && order==0;
        const bool fast=!boss && (wave_==2 || (wave_>=4 && order%4==2));
        const bool heavy=!boss && (wave_==3 || (wave_>=4 && order%5==3));
        EnemyKind kind=defaultMelee();
        enemyFromKey(boss?"slime-king":heavy?"ogre":fast?"goblin":order%3==2?"lich":"slime",kind);
        int maxLevel=1;
        for (const auto& d:roster_) maxLevel=std::max(maxLevel,d.level);
        const int lev=std::clamp(maxLevel/2+wave_-2,1,26);
        Enemy& e=w.spawnEnemy(kind,lev,{width-34.f,ground+9.f*static_cast<float>(order%3-1)},true);
        const float mh=boss?1.12f:heavy?.90f:.66f;
        e.hp=e.maxHp*=mh;
        e.atk*=boss?.68f:.57f;
        if (fast) {e.defenseRush=true;e.speed=std::max(115.f,e.speed*1.26f);}
    }
};
} // namespace dt
