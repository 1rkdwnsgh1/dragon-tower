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
    enum class Post { Intercept, Hold };
    enum class Arrival { Regular, Runner, Heavy, Boss, Hunter, Ranged, Skirmisher };
    enum class AlertKind { None, Breach, Collapse };
    struct Alert { AlertKind kind=AlertKind::None; int sector=-1; float elapsed=0.f; int loss=0; };
    struct Report { int reached=0, lost=0, fell=0, repaired=0; float seconds=0.f; };
    struct Sector {
        std::vector<size_t> members;
        int spawned=0, quota=0, leaked=0;
        float nextSpawn=0.f;
        bool broken=true;
    };
    static constexpr int waves=6, maxIntegrity=22, maxEnemies=24, sectors=4;
    static constexpr float width=1520.f, height=760.f, radius=width*.5f-28.f, gate=61.f, timeLimit=85.f;
    // Side scenery and projectile tails only. Actors use width/height without this margin.
    static constexpr float presentationMargin=150.f;
    inline static const Vec2 center{width*.5f,height*.5f};
    static constexpr float pi=3.1415926536f;
    static Vec2 point(float angle,float radius) {
        return center+Vec2{std::cos(angle),std::sin(angle)}*radius;
    }
    void reset(const std::vector<DragonRecord>& roster) {
        roster_.clear();
        for (const auto& d:roster) if (d.alive) roster_.push_back(d);
        hp_.assign(roster_.size(),-1.f);
        damageDone_.assign(roster_.size(),0.0);
        lineup_.resize(roster_.size());
        for (size_t i=0;i<lineup_.size();++i) lineup_[i]=i;
        phase_=Phase::Deploy; wave_=1; integrity_=maxIntegrity; age_=0.f;
        sectors_={};posts_={};reports_.clear();alert_={};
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
    double damageDone(size_t i) const {
        if(i>=damageDone_.size()) return 0.0;
        if(const auto* d=actor(i)) return d->defenseDamageDone;
        return damageDone_[i];
    }
    EnemyKind arrivalKind(int source,int order) const {
        const auto type=arrival(source,order);
        const char* key="slime";
        switch(type) {
        case Arrival::Runner: key="goblin";break;
        case Arrival::Heavy: key="ogre";break;
        case Arrival::Boss: key=wave_==5?"elite-lich":"slime-king";break;
        case Arrival::Hunter:
        case Arrival::Ranged: key="elite-goblin";break;
        case Arrival::Skirmisher: key="elite-slime";break;
        case Arrival::Regular: break;
        }
        EnemyKind kind=defaultMelee();
        enemyFromKey(key,kind);
        return kind;
    }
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
    Post post(int sector) const {return posts_[sector];}
    const Alert& alert() const {return alert_;}
    const auto& reports() const {return reports_;}
    bool setPost(int sector,Post post) {
        if(phase_!=Phase::Deploy || sector<0 || sector>=sectors || sectors_[sector].broken || posts_[sector]==post)
            return false;
        posts_[sector]=post;makeWorld();return true;
    }
    // Forecast and spawning intentionally read the very same plan.
    Arrival arrival(int source,int order) const {
        if(source<0 || source>=sectors || order<0) return Arrival::Regular;
        if(wave_>=5 && source==focusSector() && order==0) return Arrival::Boss;
        if(wave_>=4 && source==focusSector() &&
           order==(wave_==4?std::max(2,planned(source)-4):2)) return Arrival::Hunter;
        if(wave_>=5 && source==(focusSector()+2)%sectors && order==2) return Arrival::Hunter;

        // Each column is a fixed physical route: armor, breakthrough, leaping swarm, firing cover.
        // Alternating vanguards/support by wave keeps each route recognizable without four clones.
        // S: slime, R: breakthrough goblin, H: ogre, A: shooter, L: leaping elite slime.
        static constexpr char formations[waves][sectors][9]={
            {"SSHSSSHS","RSSRSRSR","SSLSSLSL","SASSASSA"}, // Recon: readable single contrasts.
            {"HRSHSRHS","RRLRRSRL","SLRSLSRL","ARSSARAS"}, // Pursuit: speed with light support.
            {"HHSHRHSA","RSHRSHRL","HSLLHSLS","SHASHAAS"}, // Siegebreak: shields and deliberate gaps.
            {"HSHAHRSR","RLRRSLRR","LLSLASLS","ASALASSA"}, // Hunters: cover for flanking threats.
            {"AHHSHRHA","RRHLSRRL","LSLALSLR","AASLRAAS"}, // Elite-lich lead with ranged cover.
            {"HRHSHRAS","RHSRLRRL","LHLSALLS","AHASHRAS"}, // Slime king: mixed support and splits.
        };
        switch(formations[wave_-1][source][order%8]) {
        case 'R':return Arrival::Runner;
        case 'H':return Arrival::Heavy;
        case 'A':return Arrival::Ranged;
        case 'L':return Arrival::Skirmisher;
        default:return Arrival::Regular;
        }
    }
    int planned(int source) const {
        constexpr int counts[]={0,5,7,7,9,11,8};
        const float force=.40f+.60f*static_cast<float>(std::min<size_t>(4,active_.size()))/4.f;
        const int bias=wave_==1?0:source==focusSector()?((wave_==4 || wave_==6)?2:4):
                       source==(focusSector()+2)%4?-2:0;
        return std::max(2,static_cast<int>(std::round((counts[wave_]+bias)*force)));
    }
    static constexpr float entryX=radius-9.f;
    static float entrySpread(int order) {
        constexpr float offsets[]={0.f,-17.f,13.f,-8.f,20.f,-21.f,8.f};
        return offsets[order%7];
    }
    static Vec2 route(int source,int order,float outward) {
        return World::defenseRoad(center,source,outward,entrySpread(order));
    }
    float nextIn(int sector) const {return std::max(0.f,sectors_[sector].nextSpawn-age_);}
    int liveDefenders() const {
        int n=0;
        for(size_t i:active_) if(const auto* d=actor(i);d && d->alive) ++n;
        return n;
    }
    bool start() {
        if (phase_!=Phase::Deploy || active_.empty()) return false;
        age_=0.f;
        alert_={};
        waveIntegrity_=integrity_;waveDefenders_=liveDefenders();
        for (int i=0;i<sectors;++i) {
            auto& s=sectors_[i];s.spawned=0;
            s.quota=planned(i);
            const int sweep=(4+i-focusSector())%4;
            const bool leadsWithBoss=arrival(i,0)==Arrival::Boss;
            s.nextSpawn=leadsWithBoss?4.5f:.85f+1.1f*sweep;
        }
        phase_=Phase::Fighting; return true;
    }
    void tick(float dt) {
        if (phase_!=Phase::Fighting || !(dt>0.f)) return;
        dt=std::min(dt,.05f); age_+=dt;
        if(alert_.kind!=AlertKind::None) alert_.elapsed+=dt;
        world_.setDefenseSpawnSlots(std::max(0,maxEnemies-world_.aliveEnemyCount()));
        world_.updateCombat(dt,CombatMode::Auto,{});
        world_.updateFx(dt);
        world_.takeEvents();
        for(auto& e:world_.enemiesMutable()) {
            if(!e.alive || e.defenseHunter || distance(e.pos,center)>gate) continue;
            e.alive=false;
            const int entry=e.defenseLane>=0?e.defenseLane:World::defenseHalf(e.pos,center)/2;
            ++sectors_[entry].leaked;
            const int loss=leakCost(e);
            integrity_=std::max(0,integrity_-loss);
            if(alert_.kind==AlertKind::Breach && alert_.elapsed<.35f && alert_.sector==entry)
                alert_.loss+=loss;
            else alert_={AlertKind::Breach,entry,0.f,loss};
        }
        refreshCoverage(true);
        if (!integrity_ || owners_[0]<0) {finishDefeat();return;}
        int onBoard=world_.aliveEnemyCount();
        bool queued=world_.defenseHasQueuedSplits();
        // Round robin when nearly full so the same outer arc cannot monopolize the cap.
        for(int step=0;step<sectors;++step) {
            const int i=(firstSpawn_+step)%sectors; auto& s=sectors_[i];
            if(s.spawned<s.quota && age_>=s.nextSpawn && onBoard<maxEnemies) {
                spawn(i,s.spawned++); ++onBoard;
                constexpr float cadence[]={0.f,2.65f,2.55f,2.68f,2.35f,2.08f,2.55f};
                const float burst=(wave_==2 || wave_==5)?(s.spawned%3==0?1.05f:-.41f):0.f;
                s.nextSpawn=age_+cadence[wave_]+burst;
            }
            queued|=s.spawned<s.quota;
        }
        firstSpawn_=(firstSpawn_+1)%sectors;
        if(age_>=timeLimit) {
            int penalty=0;
            for(const auto& e:world_.enemies()) if(e.alive && !e.defenseHunter) {
                penalty+=leakCost(e);++sectors_[e.defenseLane>=0?e.defenseLane:World::defenseHalf(e.pos,center)/2].leaked;
            }
            for(int i=0;i<sectors;++i) {
                auto& s=sectors_[i];
                for(int order=s.spawned;order<s.quota;++order) {
                    const auto type=arrival(i,order);
                    if(type==Arrival::Hunter) continue;
                    ++s.leaked;
                    penalty+=type==Arrival::Boss?5:1;
                }
            }
            integrity_=std::max(0,integrity_-penalty);
            world_.clearEnemies(false);
            if(!integrity_) finishDefeat();
            else finishWave();
        } else if(!queued && !onBoard) finishWave();
    }
private:
    World world_;
    std::array<Sector,sectors> sectors_{};
    std::array<int,8> owners_{};
    std::array<Post,sectors> posts_{};
    std::vector<Report> reports_;
    Alert alert_{};
    int waveIntegrity_=0,waveDefenders_=0;
    std::vector<DragonRecord> roster_;
    std::vector<size_t> lineup_,active_;
    std::vector<float> hp_;
    std::vector<double> damageDone_;
    int wave_=1,integrity_=maxIntegrity,firstSpawn_=0;
    Phase phase_=Phase::Deploy;
    float age_=0.f;
    static int leakCost(const Enemy& e) {return enemyDef(e.kind).role==EnemyRole::Boss?5:1;}
    void refreshCoverage(bool notify=false) {
        for(int sector=0;sector<sectors;++sector) {
            auto& s=sectors_[sector];
            const bool formerlyBroken=s.broken;
            s.broken=true;
            for(size_t i:s.members) {const auto* d=actor(i);if(d && d->alive){s.broken=false;break;}}
            if(notify && !formerlyBroken && s.broken) alert_={AlertKind::Collapse,sector,0.f,0};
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
        world_.setBounds({0,0,width,height});
        world_.setProjectileViewport({-presentationMargin,0,width+2.f*presentationMargin,height});
        world_.setDefenseCombat(true);
        world_.seed(970213u+static_cast<unsigned>(wave_*51));
        for(auto& s:sectors_) s.members.clear();
        for(size_t slot=0;slot<lineup_.size();++slot) {
            const auto i=lineup_[slot];const auto& rec=roster_[i];const int sector=slotSector(slot);
            if(hp_[i]==0.f) continue;
            auto& members=sectors_[sector].members;
            const size_t n=members.size();
            const bool hold=posts_[sector]==Post::Hold;
            const float offset=(n==0?0.f:static_cast<float>((n+1)/2)*(n%2==1?1.f:-1.f))*38.f;
            const float outward=std::max(hold?118.f:185.f,(hold?174.f:462.f)-34.f*static_cast<float>(n));
            auto pos=route(sector,0,outward);
            pos.y+=std::clamp(offset,-58.f,58.f);
            DragonActor* actor=nullptr;
            if(active_.empty()) {
                world_.setupDragon(rec.species,rec.level,hp_[i],pos);
                world_.setSlots({-1,-1,-1,-1});actor=&world_.dragon();
            } else {
                world_.addAlly(rec.species,rec.level,hp_[i],pos,{-1,-1,-1,-1},rec.id);
                actor=&world_.party().back().actor;
            }
            actor->awakened=rec.awakened;actor->defenseSector=sector;actor->defenseAnchor=pos;
            actor->defenseHold=hold;actor->defenseDamageDone=damageDone_[i];
            actor->facing={pos.x<center.x?-1.f:1.f,0.f};
            active_.push_back(i);members.push_back(i);
        }
        if(active_.empty()) world_.dragon().alive=false;
        refreshCoverage();
    }
    void recordWave(int repair=0) {
        reports_.push_back({wave_,waveIntegrity_-integrity_,waveDefenders_-liveDefenders(),repair,age_});
    }
    void finishDefeat() {recordWave();phase_=Phase::Defeat;}
    void finishWave() {
        const int repair=wave_<waves?std::min(2,maxIntegrity-integrity_):0;
        recordWave(repair);integrity_+=repair;
        for(size_t i:active_) {
            const auto* d=actor(i); hp_[i]=d->alive?d->hp:0.f;damageDone_[i]=d->defenseDamageDone;
        }
        if(wave_==waves) {phase_=Phase::Victory;return;}
        ++wave_;phase_=Phase::Deploy;makeWorld();
    }
    void spawn(int source,int order) {
        const Arrival type=arrival(source,order);
        const bool boss=type==Arrival::Boss,fast=type==Arrival::Runner,heavy=type==Arrival::Heavy;
        const EnemyKind kind=arrivalKind(source,order);
        const bool hunter=type==Arrival::Hunter;
        int maxLevel=1;
        for(const auto& d:roster_) maxLevel=std::max(maxLevel,d.level);
        const int lev=std::clamp(maxLevel/2+wave_-2,1,26);
        Enemy& e=world_.spawnEnemy(kind,lev,route(source,order,entryX),false);
        e.defenseLane=source;e.defenseLaneOffset=entrySpread(order);
        e.facing=e.pos.x<center.x?1.f:-1.f;
        e.hp=e.maxHp*=boss?1.12f:heavy?.90f:.66f;
        e.atk*=boss?.68f:.57f;
        if(fast) {e.defenseRush=true;e.speed=std::max(97.f,e.speed*1.12f);}
        if(hunter) {
            e.defenseHunter=true;e.hp=e.maxHp*=1.28f;
            e.speed=std::clamp(e.speed*1.25f,139.f,170.f);e.attackCd=.7f;
        }
    }
};
} // namespace dt
