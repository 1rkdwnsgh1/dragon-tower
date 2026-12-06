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

    enum class TerrainCue { Warning, Impact, Flight };
    struct TerrainFx { int sprite=-1; TerrainCue cue=TerrainCue::Impact; Vec2 at{},to{}; float time=0.f,maxTime=1.f; };
    static Vec2 terrainAnchor(int lane,bool inner=false) {return route(lane,0,inner?158.f:404.f);}
    int terrainSkin(int lane) const {
        if(lane<0 || lane>=sectors) return 0;
        const auto index=terrainIndex(lane);
        if(index<0) return 0;
        const auto& key=speciesDef(roster_[index].species).key;
        return key=="steel_dragon"?1:key=="demon"?2:key=="revenant"?3:key=="shadow"?4:0;
    }
    bool terrainActive(int lane) const {return lane>=0 && lane<sectors && !sectors_[lane].broken && terrainSkin(lane)>0;}
    int terrainSouls(int lane) const {return lane>=0 && lane<sectors?terrain_[lane].souls:0;}
    const auto& terrainEffects() const {return terrainFx_;}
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
            world_.setDefenseTerrainGuard(i,terrainActive(i) && terrainSkin(i)==1);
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
        advanceTerrain(dt);
        world_.updateCombat(dt,CombatMode::Auto,{});
        world_.updateFx(dt);
        terrainWorldEvents(world_.takeEvents());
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

    struct TerrainState {
        float outer=0.f,windup=0.f,inner=0.f,delivery=0.f;
        int souls=0,soulEnemy=0,soulAlly=-1;
    };
    std::array<TerrainState,sectors> terrain_{};
    std::array<TerrainFx,20> terrainFx_{};
    void cueTerrain(int sprite,TerrainCue cue,Vec2 at,float life,Vec2 to={}) {
        auto dst=std::min_element(terrainFx_.begin(),terrainFx_.end(),[](const auto& a,const auto& b){return a.time<b.time;});
        *dst={sprite,cue,at,to,life,life};
    }
    static bool normalTerrainTarget(const Enemy& e,int lane,Vec2 node,float radius) {
        return e.alive && !e.defenseHunter && e.defenseLane==lane && enemyDef(e.kind).role!=EnemyRole::Boss &&
            distance(e.pos,node)<=radius;
    }
    void terrainWorldEvents(const std::vector<WorldEvent>& events) {
        for(const auto& event:events) {
            const int lane=event.terrainLane;
            if(lane<0 || lane>=sectors) continue;
            if(event.type==WorldEventType::TerrainGuard) {
                cueTerrain(4,TerrainCue::Impact,event.at,.7f);
            } else if(event.type==WorldEventType::EnemyKilled && !event.hunter && terrainActive(lane) && terrainSkin(lane)==3) {
                auto& st=terrain_[lane];
                if(st.souls>=4) continue;
                ++st.souls;
                st.inner=std::max(st.inner,.48f); // let the collector reach the lantern before it is spent
                cueTerrain(2,TerrainCue::Flight,event.at,.48f,terrainAnchor(lane,true));
            }
        }
    }
    void advanceTerrain(float dt) {
        for(auto& fx:terrainFx_) fx.time=std::max(0.f,fx.time-dt);
        auto& enemies=world_.enemiesMutable();
        for(int lane=0;lane<sectors;++lane) {
            if(!terrainActive(lane)) continue;
            auto& st=terrain_[lane];
            st.outer=std::max(0.f,st.outer-dt);
            st.inner=std::max(0.f,st.inner-dt);
            const int skin=terrainSkin(lane);
            const Vec2 outer=terrainAnchor(lane),inner=terrainAnchor(lane,true);
            const auto normalAt=[&](const Enemy& e,Vec2 node,float r) {return normalTerrainTarget(e,lane,node,r);};
            const auto ready=std::any_of(enemies.begin(),enemies.end(),[&](const Enemy& e) {
                return normalAt(e,outer,skin==1?79.f:skin==2?102.f:67.f) && (skin!=4 || !(e.terrainEntered&1u));
            });
            if(skin==1) {
                for(auto& e:enemies) if(normalAt(e,outer,92.f))
                    e.terrainSlow=std::max(e.terrainSlow,.52f);
            }
            if(skin!=3 && st.windup<=0.f && st.outer<=0.f && ready) {
                st.windup=skin==4?.29f:.43f;
                st.outer=skin==1?5.1f:skin==2?4.7f:3.6f;
                cueTerrain(skin-1,TerrainCue::Warning,outer,st.windup);
            } else if(st.windup>0.f) {
                st.windup=std::max(0.f,st.windup-dt);
                if(st.windup<=0.f) {
                    bool applied=false;
                    for(auto& e:enemies) {
                        if(!normalAt(e,outer,skin==1?91.f:skin==2?112.f:82.f)) continue;
                        if(skin==2) {
                            const Vec2 delta=outer-e.pos;
                            const float len=delta.length();
                            if(len>11.f) {
                                e.terrainShift=.23f;
                                e.terrainVelocity=delta.normalized()*(std::min(53.f,len-9.f)/e.terrainShift);
                            }
                            e.terrainSlow=std::max(e.terrainSlow,.42f);
                            applied=true;
                        } else {
                            if(skin==4 && (e.terrainEntered&1u)) continue;
                            if(world_.strikeDefenseTerrain(e,e.maxHp*(skin==1?.12f:.15f))) {
                                if(skin==4)e.terrainEntered|=1u;
                                applied=true;
                            }
                        }
                    }
                    // The terrain animates through the release even if enemies leave during its tell.
                    cueTerrain(skin-1,TerrainCue::Impact,outer,applied?.72f:.46f);
                }
            }
            if(skin==2 && st.inner<=0.f) {
                bool pushed=false;
                for(auto& e:enemies) if(normalAt(e,inner,71.f) && !(e.terrainEntered&2u)) {
                    const float out=std::abs(e.pos.x-center.x);
                    const auto destination=route(lane,0,std::min(entryX,std::max(out,119.f)+79.f));
                    e.terrainShift=.24f;
                    e.terrainVelocity=(destination-e.pos)*(1.f/e.terrainShift);
                    e.terrainEntered|=2u;
                    pushed=true;
                }
                if(pushed) {st.inner=3.9f;cueTerrain(5,TerrainCue::Impact,inner,.68f);}
            } else if(skin==4) {
                bool veiled=false;
                for(auto& e:enemies) if(normalAt(e,inner,113.f) && !(e.terrainEntered&4u) &&
                    enemyDef(e.kind).attack.kind==EnemyAttackKind::Shot && e.castTimer<=0.f) {
                    e.attackCd=std::max(.80f,e.attackCd+.65f);
                    e.terrainEntered|=4u;
                    veiled=true;
                }
                if(veiled && st.inner<=0.f) {st.inner=.9f;cueTerrain(7,TerrainCue::Impact,inner,.90f);}
            } else if(skin==3) {
                if(st.delivery>0.f) {
                    st.delivery=std::max(0.f,st.delivery-dt);
                    if(st.delivery<=0.f) {
                        bool delivered=false;
                        if(st.soulAlly>=0) {
                            if(auto* d=actor(static_cast<size_t>(st.soulAlly));d && d->alive && d->hp<d->stats.maxHp) {
                                d->hp=std::min(d->stats.maxHp,d->hp+d->stats.maxHp*.085f);
                                cueTerrain(6,TerrainCue::Impact,d->pos,.64f);delivered=true;
                            }
                        } else for(auto& e:enemies) if(e.id==st.soulEnemy && normalAt(e,inner,330.f) &&
                            world_.strikeDefenseTerrain(e,e.maxHp*.14f)) {
                            cueTerrain(6,TerrainCue::Impact,e.pos,.57f);delivered=true;break;
                        }
                        if(!delivered) st.souls=std::min(4,st.souls+1);
                        st.soulAlly=-1;st.soulEnemy=0;
                    }
                    continue;
                }
                if(st.souls<=0 || st.inner>0.f) continue;
                DragonActor* hurt=nullptr; int wounded=-1;
                for(const size_t i:sectors_[lane].members) if(auto* d=actor(i);d && d->alive &&
                    d->hp<d->stats.maxHp*.84f && distance(d->pos,inner)<=365.f &&
                    (!hurt || d->hp/d->stats.maxHp<hurt->hp/hurt->stats.maxHp)) {hurt=d;wounded=static_cast<int>(i);}
                if(hurt) {
                    --st.souls;st.inner=1.12f;st.delivery=.46f;st.soulAlly=wounded;
                    cueTerrain(6,TerrainCue::Flight,inner,st.delivery,hurt->pos);
                } else {
                    Enemy* target=nullptr;float nearest=265.f;
                    for(auto& e:enemies) if(normalAt(e,inner,nearest)) {
                        nearest=distance(e.pos,inner);target=&e;
                    }
                    if(target) {
                        --st.souls;st.inner=1.12f;st.delivery=.5f;st.soulEnemy=target->id;
                        cueTerrain(2,TerrainCue::Flight,inner,st.delivery,target->pos);
                    }
                }
            }
        }
    }
    void refreshCoverage(bool notify=false) {
        for(int sector=0;sector<sectors;++sector) {
            auto& s=sectors_[sector];
            const bool formerlyBroken=s.broken;
            s.broken=true;
            for(size_t i:s.members) {const auto* d=actor(i);if(d && d->alive){s.broken=false;break;}}
            if(notify && !formerlyBroken && s.broken) {
                alert_={AlertKind::Collapse,sector,0.f,0};
                world_.setDefenseTerrainGuard(sector,false);
                terrain_[sector]={};
            }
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
        world_=World{};active_.clear();firstSpawn_=0;terrain_={};terrainFx_={};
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
