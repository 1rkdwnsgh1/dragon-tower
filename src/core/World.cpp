#include "core/DemonRiftLash.h"
#include "core/DemonBlackwind.h"
#include "core/DemonRiftbolt.h"
#include "core/DemonBloodseal.h"
#include "core/DemonSkyRift.h"
#include "core/DemonTwinShear.h"
#include "core/DemonRecall.h"
#include "core/World.h"
#include "core/CarpetBombardment.h"
#include "core/FurnaceGate.h"
#include "core/SteelShatterburst.h"
#include "core/SteelWingGust.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <utility>

#include "core/Config.h"

namespace dt {

float mitigate(float raw, float def) {
    return raw * cfg::kDefenseScale / (cfg::kDefenseScale + std::max(0.f, def));
}

namespace {
std::string intText(float v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%d", std::max(1, static_cast<int>(v + 0.5f)));
    return buf;
}
constexpr uint32_t kColorDamageToDragon = 0xFFFF5A5A;
constexpr uint32_t kColorDamageToEnemy = 0xFFFFF2B0;
constexpr uint32_t kColorDodge = 0xFF9FF0FF;
constexpr uint32_t kColorHeal = 0xFF7CFF8A;
constexpr double kCurseZoneInterval = 1.0;

void applyCurse(Enemy& enemy) {
    enemy.curseStacks = std::min(enemy.curseStacks + 1, kCurseMaxStacks);
    enemy.curseRemaining = kCurseDuration;
}
}  // namespace

World::World() = default;

// 판정에 쓰는 몸 반지름. 보기 크기를 따라 커진다 — "겹쳐 보이면 맞는다"를 지키기 위해서다.
// 그리기 쪽(Renderer)은 자기 몫으로 charScale 을 따로 곱하므로 여기서 e.radius 를 바꾸지 않는다.
static inline float scaledBody(float r, float k) { return r * k; }

static bool inSkillCircle(const Enemy& enemy, Vec2 center, float radius, float scale) {
    return enemy.alive && distance(enemy.pos, center) <= radius + scaledBody(enemy.radius, scale);
}

static void endEmberPose(DragonActor& actor) {
    if (!actor.alive || actor.anim!=AnimState::Attack) return;
    actor.anim=AnimState::Idle;
    actor.animHold=0.f;
    actor.animTime=0.f;
}

static void clearEmberSweep(DragonActor& actor) {
    if (actor.emberSweep && actor.emberSweep->elapsed<emberSweep::poseEnd) endEmberPose(actor);
    actor.emberSweep.reset();
    actor.emberMolten.reset();
}

void World::resetSouls() {
    cancelProcession();
    dragon_.souls = 0;
    pendingUltimatePayment_.reset();
}

UltimateCharge World::ultimateCharge() const {
    const SpeciesDef& species = speciesDef(dragon_.species);
    if (!dragon_.alive) return {};
    for (const SkillDef& skill : species.skills) {
        if (skill.kind == SkillKind::PassiveOnKill && skill.grantsSoul && dragon_.level >= skill.unlockLevel)
            return {true, std::clamp(dragon_.souls, 0, kUltimateSoulCost)};
    }
    return {};
}

bool World::canUseUltimate(const UltimateUseConditions& conditions) const {
    return conditions.skillUnlocked && conditions.inCombat && conditions.castAllowed &&
           !pendingUltimatePayment_ && ultimateCharge().full();
}

std::optional<uint64_t> World::beginUltimatePayment(const UltimateUseConditions& conditions) {
    if (!canUseUltimate(conditions) || nextUltimatePayment_ == 0) return std::nullopt;
    pendingUltimatePayment_ = nextUltimatePayment_++;
    return pendingUltimatePayment_;
}

bool World::commitUltimatePayment(uint64_t id) {
    if (pendingUltimatePayment_ != id) return false;
    pendingUltimatePayment_.reset();
    if (!ultimateCharge().full()) return false;
    dragon_.souls -= kUltimateSoulCost;
    return true;
}

void World::cancelUltimatePayment(uint64_t id) {
    if (pendingUltimatePayment_ == id) pendingUltimatePayment_.reset();
}

bool World::abyssLedgerUnlocked() const {
    const auto& d = dragon_;
    const auto& sp = speciesDef(d.species);
    return d.alive && sp.key == "demon" &&
        std::any_of(sp.skills.begin(), sp.skills.end(), [&](const SkillDef& skill) {
            return skill.demonAbyssLedger && skillIsPassive(skill.kind) && d.level >= skill.unlockLevel;
        });
}

void World::recordAbyssSkillHit(int skillIndex, bool& credited) {
    if (credited || (swappedAlly_ >= 0 && !onDefenseMap()) || skillIndex < 0 || !abyssLedgerUnlocked()) return;
    const auto& skills = speciesDef(dragon_.species).skills;
    if (skillIndex >= static_cast<int>(skills.size()) || skills[static_cast<size_t>(skillIndex)].ultimate ||
        skillIsPassive(skills[static_cast<size_t>(skillIndex)].kind)) return;
    credited = true;
    const int before = dragon_.abyssLedger.marks;
    dragon_.abyssLedger.skill(skillIndex);
    announceAbyssMark(before);
}

void World::recordDelayedAbyssHit(int skillIndex,bool& credited,int defenseOwner) {
    if(credited || skillIndex<0) return;
    if(onDefenseMap() && defenseOwner>=0 && defenseOwner<static_cast<int>(party_.size())) {
        swapAlly(defenseOwner);
        recordAbyssSkillHit(skillIndex,credited);
        swapAlly(defenseOwner);
    } else recordAbyssSkillHit(skillIndex,credited);
}

void World::recordAbyssBasicHit() {
    if ((swappedAlly_ >= 0 && !onDefenseMap()) || !abyssLedgerUnlocked()) return;
    const int before = dragon_.abyssLedger.marks;
    dragon_.abyssLedger.basic();
    announceAbyssMark(before);
}

void World::announceAbyssMark(int before) {
    const auto& d = dragon_;
    if (d.abyssLedger.marks <= before) return;
    addText(d.abyssLedger.full() ? "심연각인 완성" : "+1 심연각인",
            d.pos - Vec2{0.f, 72.f}, 0xFFFF624F, 13.f, .73f);
}

void World::setupDragon(Species s, int level, float hp, Vec2 pos) {
    clearManifestations();
    soulShackles_.clear();
    clearCarpetBombardment();
    dragon_ = DragonActor{};
    resetSouls();
    dragon_.species = s;
    dragon_.level = level;
    dragon_.stats = statsFor(s, level);
    dragon_.hp = (hp <= 0.f) ? dragon_.stats.maxHp : std::min(hp, dragon_.stats.maxHp);
    dragon_.pos = onDefenseMap()?bounds_.clampPoint(pos,cfg::kDragonRadius):pos;
    dragon_.wanderTarget = pos;
    dragon_.groundY = pos.y;  // 처음 선 자리를 걷는 높이로 삼는다
    dragon_.alive = true;
    // v1.4: 재사용 대기시간은 스킬 수만큼 둔다. 종마다 개수가 다르다.
    const SpeciesDef& sp = speciesDef(s);
    dragon_.skillCd.assign(sp.skills.size(), 0.f);
    dragon_.skillMotion = -1;
    // 장착 칸은 해제된 액티브로 앞에서부터 채워 둔다. Game은 저장해 둔 칸으로 곧바로
    // 덮어쓰지만, World만 따로 쓰는 곳(테스트·밸런스 시뮬레이션)에서도 스킬이 나가야 한다.
    slots_.fill(-1);
    autoFillSlots();
}

// 빈 칸을 해제된 액티브로 채운다. 이미 들어 있는 칸은 건드리지 않는다.
void World::autoFillSlots() {
    const SpeciesDef& sp = speciesDef(dragon_.species);
    for (int idx : unlockedActiveSkills(sp, dragon_.level)) {
        if (sp.skills[static_cast<size_t>(idx)].ultimate) continue;
        bool already = false;
        for (int v : slots_) if (v == idx) { already = true; break; }
        if (already) continue;
        for (int& v : slots_) {
            if (v < 0) { v = idx; break; }
        }
    }
}

void World::setDragonAnim(AnimState s, float hold) {
    DragonActor& d = dragon_;
    // 사망 상태는 어떤 것으로도 덮이지 않는다.
    if (d.anim == AnimState::Death) return;
    if (d.anim != s) {
        d.steelAttack.reset();
        d.anim = s;
        d.animTime = 0.f;
    }
    d.animHold = std::max(d.animHold, hold);
}

void World::updateDragonAnim(float dt, bool allowForcedMotion) {
    DragonActor& d = dragon_;
    d.animTime += dt;
    if(onDefenseMap() && d.defenseHurricane && d.alive) {setDragonAnim(d.moving?AnimState::Move:AnimState::Idle,0.f);return;}
    d.animHold = std::max(0.f, d.animHold - dt);
    if (d.skillCast && d.skillCast->soulfireCastId)
        d.animHold = std::max(0.f, d.skillCast->lockTime - d.skillCast->elapsed);
    if (d.alive && d.carpetCast) {
        setDragonAnim(AnimState::Fly, 0.f);
        return;
    }
    if (allowForcedMotion && d.animForced && d.alive && !d.held && !confining_ && !d.landing &&
        d.dashTime <= 0.f && d.animHold <= 0.f) {
        d.skillMotion = -1;
        setDragonAnim(d.forcedAnim, 0.f);
        return;
    }
    if (!d.alive) {
        if (d.anim != AnimState::Death) {
            d.anim = AnimState::Death;
            d.animTime = 0.f;
            d.animHold = cfg::kAnimDeathHold;
        }
        return;
    }
    if (d.animHold > 0.f) return;  // 1회 재생이 끝나지 않았다
    d.skillMotion = -1;            // v1.4 스킬 전용 모션은 1회 재생이 끝나면 내려놓는다
    // 날고 있으면 잠시 멈춰 있어도 공중이므로 Fly를 유지한다.
    // v1.0: 대쉬(회피)는 짧게 날아오르는 동작으로 본다. 나는 시트가 없으면 move -> idle 로 대체된다.
    AnimState want = (d.flying || d.dashTime > 0.f) ? AnimState::Fly
                     : d.moving                     ? AnimState::Move
                                                    : AnimState::Idle;
    // v0.9: 바탕화면에서 한동안 가만히 쉬면 엎드린다(쉬는 모션). 시트가 없으면 idle로 대체된다.
    // 바로 엎드리지 않고 조금 기다리는 이유는, 잠깐 멈출 때마다 누웠다 일어나면 부산해 보이기 때문이다.
    if (want == AnimState::Idle && !d.held && d.behavior == IdleBehavior::Rest &&
        d.restTime >= cfg::kRestLieDelay) {
        want = AnimState::Rest;
    }
    if (d.anim != want) {
        d.anim = want;
        d.animTime = 0.f;
    }
}

void World::setDragonLevel(int level) {
    float oldMax = dragon_.stats.maxHp;
    dragon_.level = level;
    dragon_.stats = statsFor(dragon_.species, level);
    dragon_.hp = std::min(dragon_.stats.maxHp, dragon_.hp + (dragon_.stats.maxHp - oldMax));
    // 레벨이 올라 새로 열린 스킬을 빈 칸에 넣는다. Game은 곧바로 저장 기록으로 덮어쓴다.
    autoFillSlots();
}

bool World::skillUnlocked(int i) const {
    const SpeciesDef& sp = speciesDef(dragon_.species);
    if (!skillUnlockedAt(sp, i, dragon_.level)) return false;
    // 패시브는 "쓰는" 스킬이 아니다. 해제됐더라도 발동 대상이 아니다.
    return !skillIsPassive(sp.skills[static_cast<size_t>(i)].kind);
}

bool World::skillReady(int i) const {
    if (!skillUnlocked(i)) return false;
    if (i >= static_cast<int>(dragon_.skillCd.size())) return false;
    const SkillDef& skill=speciesDef(dragon_.species).skills[static_cast<size_t>(i)];
    return dragon_.skillCd[static_cast<size_t>(i)] <= 0.f &&
        (!skill.ancestralManifestation || canManifest(dragon_,swappedAlly_));
}

void World::receiveDefenseEnemy(const Enemy& source,Vec2 position) {
    // Reassign the enemy to the new lane, not the old lane's casts/projectiles.
    auto& e=spawnEnemy(source.kind,source.level,position,false);
    e.hp=source.hp;e.maxHp=source.maxHp;e.def=source.def;e.atk=source.atk;e.speed=source.speed;
    e.stun=source.stun;e.riftboltLock=source.riftboltLock;e.breathSlowLeft=source.breathSlowLeft;
    e.breathMoveFactor=source.breathMoveFactor;e.wingBurnLeft=source.wingBurnLeft;
    e.wingBurnNext=source.wingBurnNext;e.wingBurnDamage=source.wingBurnDamage;
    e.defenseWingBurnOwner=source.defenseWingBurnOwner;
    e.curseStacks=source.curseStacks;e.curseRemaining=source.curseRemaining;
    e.phase2=source.phase2;e.spawnedAdds=source.spawnedAdds;e.defenseRush=source.defenseRush;
    e.splitNext=source.splitNext;
}

Enemy& World::spawnEnemy(EnemyKind kind, int level, Vec2 pos, bool spawnFx) {
    Enemy e;
    e.id = nextEnemyId_++;
    e.kind = kind;
    e.level = std::max(1, level);
    const EnemyDef& def = enemyDef(kind);
    EnemyStats st = enemyStatsFor(kind, e.level);
    e.radius = def.radius;
    e.pos = onDefenseMap()?bounds_.clampPoint(pos,e.radius):pos;
    e.maxHp = st.maxHp;
    e.atk = st.atk;
    e.def = st.def;
    e.speed = st.speed;
    e.expReward = st.expReward;
    e.attackCd = def.role == EnemyRole::Boss ? def.attackCooldown : rng_.uniform(0.6f, 1.6f);
    e.hp = e.maxHp;
    // 경계 밖에서 생겨났으면 들어오는 중으로 표시한다(그 전까지는 가두지 않는다)
    e.entering = !bounds_.contains(e.pos.x, e.pos.y);
    enemies_.push_back(e);
    events_.push_back({WorldEventType::EnemySpawned, kind, 0});
    if (spawnFx) addFx(FxType::Poof, e.pos, e.pos, e.radius * 1.4f, 0.4f, 0xFFB08CFF);
    return enemies_.back();
}

Vec2 World::randomEdgePoint(float margin) {
    int side = rng_.range(0, 3);
    float x = rng_.uniform(bounds_.x + margin, bounds_.right() - margin);
    float y = rng_.uniform(bounds_.y + margin, bounds_.bottom() - margin);
    switch (side) {
        case 0: return {bounds_.x + margin, y};
        case 1: return {bounds_.right() - margin, y};
        case 2: return {x, bounds_.y + margin};
        default: return {x, bounds_.bottom() - margin};
    }
}

void World::clearEnemies(bool withPoof) {
    dragon_.reforge.reset();
    for (auto& member : party_) member.actor.reforge.reset();
    dragon_.recallAnchor.reset();
    dragon_.recallFlight.reset();
    for (auto& member : party_) {
        member.actor.recallAnchor.reset();
        member.actor.recallFlight.reset();
    }
    dragon_.riftLash.reset();
    for (auto& member : party_) member.actor.riftLash.reset();
    clearMoltenDeposit();
    dragon_.furnaceGate.reset();
    clearEmberSweep(dragon_);
    dragon_.demonSpire.reset();
    for (auto& member : party_) {
        member.actor.furnaceGate.reset();
        clearEmberSweep(member.actor);
        member.actor.demonSpire.reset();
    }
    clearCarpetBombardment();
    dragon_.overheatSkill = -1;
    dragon_.heatBladeStorm.reset();
    for (auto& member : party_) member.actor.heatBladeStorm.reset();
    dragon_.steelAttack.reset();
    cancelProcession();
    if (dragon_.skillCast && (dragon_.skillCast->soulfireCastId || dragon_.skillCast->boneShotOrigin))
        advanceSkillCast(0.f, true);
    if (dragon_.breath) {
        if (dragon_.breath->inputLock > 0.f) dragon_.animHold = 0.f;
        dragon_.breath.reset();
    }
    if (withPoof) {
        for (const Enemy& e : enemies_)
            if (e.alive) addFx(FxType::Poof, e.pos, e.pos, e.radius * 1.4f, 0.4f, 0xFFB08CFF);
    }
    enemies_.clear();
    clearManifestations();
    soulShackles_.clear();
    fx_.erase(std::remove_if(fx_.begin(),fx_.end(),[](const Fx& f){return f.type==FxType::SoulTear;}),fx_.end());
    zones_.clear();
    skyRifts_.clear();
    twinShears_.clear();
    enemyShots_.clear();
    projectiles_.clear();
    dots_.clear();
}

int World::aliveEnemyCount() const {
    int n = 0;
    for (const Enemy& e : enemies_)
        if (e.alive) ++n;
    return n;
}

int World::defenseHalf(Vec2 pos,Vec2 center) {
    const Vec2 d=pos-center;
    float a=std::atan2(d.y,d.x);
    if(a<0.f) a+=6.28318530718f;
    return std::clamp(static_cast<int>(a*1.27323954474f),0,7);
}

Vec2 World::limitDefenseMap(Vec2 pos,float margin) const {
    const float rx=std::max(0.f,defenseRadius_-margin);
    const float ry=std::max(0.f,std::min(defenseRadius_,bounds_.h*.5f-28.f)-margin);
    return defenseCenter_+Vec2{std::clamp(pos.x-defenseCenter_.x,-rx,rx),
                               std::clamp(pos.y-defenseCenter_.y,-ry,ry)};
}

// This leash applies only to Legion dragon bodies, not their spells or the enemy routes.
Vec2 World::clampDragonPosition(Vec2 pos) const {
    pos=bounds_.clampPoint(pos,cfg::kDragonRadius);
    if(onDefenseMap() && defenseDragonReach_>=0.f)
        pos.x=std::clamp(pos.x,defenseCenter_.x-defenseDragonReach_,defenseCenter_.x+defenseDragonReach_);
    return pos;
}

Enemy* World::nearestEnemy(Vec2 from, float maxDist) {
    Enemy* best = nullptr;
    // Rank threatening enemies by gate distance, but never use that distance as the caster's range.
    float bestD = onDefenseMap()?1.e9f:maxDist;
    for (Enemy& e : enemies_) {
        if (!e.alive || e.hopping()) continue;  // 분열해 날아가는 중에는 노리지 않는다
        float d = distance(from, e.pos) - e.radius;
        if (onDefenseMap()) {
            if (dragon_.defenseSector>=0 && defenseOwners_[defenseHalf(e.pos,defenseCenter_)]!=dragon_.defenseSector) continue;
            const float gateDistance=distance(e.pos,defenseCenter_);
            if(d<=maxDist && gateDistance<bestD) {best=&e;bestD=gateDistance;}
        } else if (defenseCombat_) {
            if (d<=maxDist && (!best || e.pos.x<best->pos.x)) best=&e;
        } else if (d <= bestD) {
            bestD = d;
            best = &e;
        }
    }
    return best;
}

Enemy* World::findEnemy(int id) {
    for (Enemy& e : enemies_)
        if (e.id == id && e.alive) return &e;
    return nullptr;
}

void World::addText(const std::string& text, Vec2 pos, uint32_t color, float size, float dur) {
    FloatText t;
    t.text = text;
    t.pos = pos;
    t.color = color;
    t.size = size;
    t.duration = dur;
    texts_.push_back(t);
}

FxPhase Fx::phase() const {
    if (t < windup) return FxPhase::Windup;
    if (t < windup + hold) return FxPhase::Hold;
    return FxPhase::Tail;
}

float Fx::phaseProgress() const {
    float lo = 0.f, len = windup;
    switch (phase()) {
        case FxPhase::Windup: break;
        case FxPhase::Hold:
            lo = windup;
            len = hold;
            break;
        case FxPhase::Tail:
            lo = windup + hold;
            len = tail;
            break;
    }
    if (len <= 0.f) return 1.f;
    return std::clamp((t - lo) / len, 0.f, 1.f);
}

void World::addFx(FxType type, Vec2 a, Vec2 b, float radius, float dur, uint32_t color) {
    Fx f;
    f.type = type;
    f.a = a;
    f.b = b;
    f.radius = radius;
    f.duration = dur;
    f.color = color;
    // 단계를 전체 길이의 비율로 나눈다. 전체 길이는 건드리지 않으므로 보이는 모습은 전과 같다.
    f.windup = dur * cfg::kFxShapeWindupRatio;
    f.hold = dur * cfg::kFxShapeHoldRatio;
    f.tail = dur - f.windup - f.hold;
    // 오래 켜 두면 효과가 쌓인다. 상한을 두고 오래된 것부터 버린다.
    if (fx_.size() >= static_cast<size_t>(cfg::kMaxFx)) fx_.erase(fx_.begin());
    fx_.push_back(f);
}

void World::addSkillFx(const SkillDef& s, FxType fallback, Vec2 a, Vec2 b, float radius, float shapeDur,
                       uint32_t color) {
    if (s.fx.empty()) {
        addFx(fallback, a, b, radius, shapeDur, color);  // 전과 완전히 같다
        return;
    }
    Fx f;
    f.type = fallback;  // 시트가 없으면 이 도형으로 대신 그린다(그리는 쪽에서 판단)
    f.a = a;
    f.b = b;
    f.radius = radius;
    f.color = color;
    f.key = s.fx;
    if(speciesDef(dragon_.species).key=="shadow") f.casterSpecies=dragon_.species;
    f.t = -s.fxDelay;
    f.inFront = s.fxInFront;
    f.scale = s.fxScale;
    f.offsetX = s.fxOffsetX;
    f.offsetY = s.fxOffsetY;
    f.windup = s.fxWindup > 0.f ? s.fxWindup : cfg::kFxWindup;
    f.hold = s.fxHold > 0.f ? s.fxHold : cfg::kFxHold;
    f.tail = s.fxTail > 0.f ? s.fxTail : cfg::kFxTail;
    f.duration = f.windup + f.hold + f.tail;
    if (fx_.size() >= static_cast<size_t>(cfg::kMaxFx)) fx_.erase(fx_.begin());
    fx_.push_back(f);
}

std::vector<WorldEvent> World::takeEvents() {
    std::vector<WorldEvent> out;
    out.swap(events_);
    return out;
}

void World::healPercent(float pct) {
    if (!dragon_.alive) return;
    dragon_.hp = std::min(dragon_.stats.maxHp, dragon_.hp + dragon_.stats.maxHp * pct);
}

void World::regen(float pctPerSec, float dt) {
    if (!dragon_.alive) return;
    dragon_.hp = std::min(dragon_.stats.maxHp, dragon_.hp + dragon_.stats.maxHp * pctPerSec * dt);
}

float World::dragonDodgeChance() const {
    float c = dragon_.stats.dodge;
    if (dragon_.hasteTime > 0.f) c += dragon_.hasteDodge;
    return std::min(0.8f, c);
}

void World::moveDragon(float dt, Vec2 dir, float speedMul) {
    DragonActor& d = dragon_;
    const Vec2 before=d.pos;
    d.moving = false;
    if (d.dashTime > 0.f) {
        d.pos += d.dashVel * dt;
        d.moving = true;
    } else if (dir.length() > 0.01f) {
        float speed = d.stats.speed * speedMul * d.moveScale * (d.hasteTime > 0.f ? 1.f + d.hasteSpeed : 1.f);
        d.pos += dir.normalized() * (speed * dt);
        d.moving = true;
    }
    if (std::fabs(dir.x) > 0.01f) d.facing = Vec2{dir.x > 0.f ? 1.f : -1.f, 0.f};
    d.pos = clampDragonPosition(d.pos);
    if(onDefenseMap()) {
        d.pos=limitDefenseMap(d.pos,18.f);
        if(distance(d.pos,defenseCenter_)<defenseGate_+13.f)
            d.pos=defenseCenter_+(before-defenseCenter_).normalized()*(defenseGate_+13.f);
        if(d.defenseSector>=0 && defenseOwners_[defenseHalf(d.pos,defenseCenter_)]!=d.defenseSector &&
           defenseOwners_[defenseHalf(before,defenseCenter_)]==d.defenseSector && d.dashTime<=0.f) {
            d.pos=clampDragonPosition(before);d.moving=false;
        }
        if(distance(before,d.pos)<.001f) d.moving=false;
    }
}

void World::basicAttack(float dt) {
    DragonActor& d = dragon_;
    if (d.carpetCast || d.basicCd > 0.f || (d.breath && d.breath->elapsed < d.breath->inputLock)) return;
    if (d.awakened) {
        if (d.skillCast) return;
        const auto& skills = speciesDef(d.species).skills;
        const auto shot = std::find_if(skills.begin(), skills.end(),
                                       [](const SkillDef& skill) { return skill.boneShot; });
        if (shot != skills.end()) {
            if (const Enemy* target = nearestEnemy(d.pos, std::numeric_limits<float>::infinity())) {
                beginBoneShot(static_cast<int>(shot - skills.begin()), *target, true);
                d.basicCd = cfg::kBasicAttackCooldown;
            }
            return;
        }
    }
    Enemy* t = nearestEnemy(d.pos, cfg::kBasicAttackRange);
    if (!t) return;
    if (speciesDef(d.species).key == "demon") {
        if (d.riftLash || d.dashTime > 0.f || d.skillCast || d.breath ||
            (d.anim == AnimState::Attack && d.animHold > 0.f)) return;
        const bool left = (t->pos.x == d.pos.x) ? d.facing.x < 0.f : t->pos.x < d.pos.x;
        d.riftLash = RiftLashCast{t->id, -dt, d.attack() * cfg::kBasicAttackPower, t->pos, t->radius, left};
        d.basicCd = cfg::kBasicAttackCooldown;
        d.facing = {left ? -1.f : 1.f, 0.f};
        d.moving = false;
        d.skillMotion = -1;
        setDragonAnim(AnimState::Attack, demonRift::duration + dt);
        return;
    }
    if (speciesDef(d.species).key == "steel_dragon") {
        if (d.steelAttack || (d.anim == AnimState::Attack && d.animHold > 0.f) || d.skillCast || d.breath)
            return;
        setDragonAnim(AnimState::Attack, kSteelBasicDuration + dt);
        // 입력을 받은 틱의 끝에서 F01을 시작한다.
        d.animTime = -dt;
        d.steelAttack = SteelAttackCast{t->id};
        addReforgeHeat(1);
        d.basicCd = cfg::kBasicAttackCooldown;
        return;
    }
    Projectile p;
    p.defenseDamageOwner=defenseDamageOwner();
    p.pos = d.pos;
    p.targetId = t->id;
    p.speed = cfg::kProjectileSpeed;
    p.damage = d.attack() * cfg::kBasicAttackPower;
    p.casterSpecies=dragon_.species;
    projectiles_.push_back(p);
    d.basicCd = cfg::kBasicAttackCooldown;
    if (std::fabs(t->pos.x - d.pos.x) > 4.f) d.facing = Vec2{t->pos.x > d.pos.x ? 1.f : -1.f, 0.f};
    setDragonAnim(AnimState::Attack, cfg::kAnimAttackHold);
}

void World::advanceRiftLash(float dt, bool combatEnded) {
    DragonActor& d = dragon_;
    if (!d.riftLash) return;
    auto& cast = *d.riftLash;
    if (!cast.hit) {
        Enemy* target = combatEnded || !d.alive ? nullptr : findEnemy(cast.targetId);
        if (!target || target->hopping()) {
            if (d.anim == AnimState::Attack && cast.casterPose) d.animHold = 0.f;
            d.riftLash.reset();
            return;
        }
        // Before contact the portal follows exactly the selected enemy; never transfer to a bystander.
        cast.anchor = target->pos;
        cast.targetRadius = target->radius;
        cast.elapsed = std::max(0.f, cast.elapsed + dt);
        if (cast.elapsed + 1e-6f >= demonRift::hitTime) {
            cast.elapsed = std::max(cast.elapsed, demonRift::hitTime);
            cast.hit = true;
            if (damageEnemy(*target, cast.damage)) recordAbyssBasicHit();
        }
    } else {
        cast.elapsed += dt;  // contact location is frozen even if the target was killed
    }
    if (cast.elapsed >= demonRift::duration) d.riftLash.reset();
}

void World::advanceHeatBladeStorm(float dt) {
    DragonActor& d = dragon_;
    if (!d.heatBladeStorm) return;
    if (!d.alive || d.held) {
        d.heatBladeStorm.reset();
        return;
    }
    auto& cast = *d.heatBladeStorm;
    const SkillDef& skill = speciesDef(d.species).skills[static_cast<size_t>(cast.skill)];
    const float end = std::min(cast.time + dt, 4.f);
    const Vec2 torso = heatBladeTorso(d.anim);
    const auto& pose = speciesDef(d.species).anims[static_cast<int>(d.anim)];
    const float height = cfg::kDragonRadius * 3.f * sizeScale_ * pose.renderScale;
    const float sign = d.facing.x < 0.f ? -1.f : 1.f;
    const Vec2 center = d.pos + Vec2{sign * (torso.x - 128.f) * height / 256.f,
                                   cfg::kDragonRadius + (torso.y - 240.f) * height / 256.f};
    constexpr float launches[] = {.6f, 1.8f, 3.f};
    for (;;) {
        const float pulse = cast.nextPulse <= 16 ? .25f * cast.nextPulse : 5.f;
        const float launch = cast.nextVolley < 3 ? launches[cast.nextVolley] : 5.f;
        if (std::min(pulse, launch) > end + .000001f) break;
        if (pulse < launch) {
            for (auto& enemy : enemies_)
                if (inSkillCircle(enemy, center, skillRadius(skill), sizeScale_))
                    damageEnemy(enemy, d.attack() * skill.power, true, false, cast.molten);
            ++cast.nextPulse;
            continue;
        }
        ++cast.nextVolley;
        std::vector<const Enemy*> targets;
        for (const auto& enemy : enemies_)
            if (enemy.alive && distance(enemy.pos, center) <= skill.range) targets.push_back(&enemy);
        std::stable_sort(targets.begin(), targets.end(), [&](const Enemy* a, const Enemy* b) {
            return distance(a->pos, center) < distance(b->pos, center);
        });
        for (int i = 0; i < 3; ++i) {
            Vec2 aim = d.facing.x < 0.f ? Vec2{-1.f, 0.f} : Vec2{1.f, 0.f};
            if (i < static_cast<int>(targets.size()) || (skill.heatBladeRepeatTargets && !targets.empty())) {
                const Vec2 direction = (targets[static_cast<size_t>(i) % targets.size()]->pos - center).normalized();
                if (direction.length() > 0.f) aim = direction;
            } else {
                // 부족한 표적 대신 정면으로 벌어진 부채꼴을 쏜다.
                aim = Vec2{aim.x, (i - 1) * .24f}.normalized();
            }
            Projectile shot;
            shot.defenseDamageOwner=defenseDamageOwner();
            shot.pos = center;
            shot.speed = 780.f;
            shot.damage = d.attack() * skill.extra;
            shot.heatBlade = HeatBladeFlight{aim, skill.range, std::max(0.f, cast.time + dt - launch), sizeScale_, {}};
            shot.molten = cast.molten;
            shot.casterSpecies=dragon_.species;
            projectiles_.push_back(std::move(shot));
        }
        addFx(FxType::Hit, center, center, 51.2f * sizeScale_, .4f, 0);
        fx_.back().key = "heat_blade_launch";
        fx_.back().t = -dt;
    }
    cast.time = end;
    if (end >= 4.f) d.heatBladeStorm.reset();
}

void World::advanceHeatBladeFlight(Projectile& shot, float dt) {
    if (!shot.heatBlade) return;
    auto& flight = *shot.heatBlade;
    const float elapsed = flight.firstStep >= 0.f ? std::exchange(flight.firstStep, -1.f) : dt;
    const float step = std::min(flight.remaining, shot.speed * elapsed);
    const Vec2 next = shot.pos + flight.aim * step;
    for (auto& enemy : enemies_) {
        if (!enemy.alive || step <= 0.f ||
            std::find(flight.hitIds.begin(), flight.hitIds.end(), enemy.id) != flight.hitIds.end()) continue;
        const Vec2 to = enemy.pos - shot.pos;
        const float along = to.x * flight.aim.x + to.y * flight.aim.y;
        const float normal = to.x * flight.aim.y - to.y * flight.aim.x;
        const float radius = enemy.radius * flight.scale + 5.f * flight.scale;
        const float chordSquared = radius * radius - normal * normal;
        if (chordSquared < 0.f) continue;
        const float chord = std::sqrt(chordSquared);
        if (along + chord < 0.f || along - chord > step) continue;
        const Vec2 contact = shot.pos + flight.aim * std::max(0.f, along - chord);
        flight.hitIds.push_back(enemy.id);
        damageEnemy(enemy, shot.damage, true, false, shot.molten);
        addFx(FxType::Hit, contact, contact, 51.2f * flight.scale, .4f, 0);
        fx_.back().key = "heat_blade_contact";
        fx_.back().t = -dt;
    }
    shot.pos = next;
    shot.t += elapsed;
    flight.remaining -= step;
    if (flight.remaining <= 0.f || !projectileFlightBounds().contains(next.x, next.y)) {
        addFx(FxType::Hit, next, next, 51.2f * flight.scale, .4f, 0);
        fx_.back().key = "heat_blade_disappear";
        fx_.back().t = -dt;
        shot.alive = false;
    }
}

void World::clearCarpetBombardment() {
    if (dragon_.carpetCast) dragon_.flying = false;
    dragon_.carpetCast.reset();
    for (auto& member : party_) {
        if (member.actor.carpetCast) member.actor.flying = false;
        member.actor.carpetCast.reset();
    }
    projectiles_.erase(std::remove_if(projectiles_.begin(), projectiles_.end(),
        [](const Projectile& p) { return p.carpetBomb.has_value(); }), projectiles_.end());
    fx_.erase(std::remove_if(fx_.begin(), fx_.end(),
        [](const Fx& f) { return f.key.rfind("carpet_", 0) == 0; }), fx_.end());
}

void World::advanceCarpetCast(float dt, Vec2 recoveryInput) {
    auto& d = dragon_;
    if (!d.carpetCast) return;
    if (!d.alive || d.held) {
        d.carpetCast.reset();
        d.flying = false;
        return;
    }
    auto& cast = *d.carpetCast;
    const SkillDef& skill = speciesDef(d.species).skills[cast.skill];
    const AnimDef& fly = speciesDef(d.species).anims[static_cast<int>(AnimState::Fly)];
    const float scale = sizeScale_;
    const float height = cfg::kDragonRadius * 3.f * scale * fly.renderScale;
    const float end = cast.time + dt;
    float cursor = cast.time;
    const Vec2 forward{cast.direction, 0.f};
    while (cast.nextShot < carpet::shotCount && carpet::shots[cast.nextShot].launch <= end + 1e-6f) {
        const int index = cast.nextShot++;
        const auto& timing = carpet::shots[index];
        moveDragon(std::max(0.f, timing.launch - cursor), forward, carpet::runSpeed);
        cursor = timing.launch;
        const Vec2 pin = carpet::port(carpet::flyFrame(timing.launch, fly.fps));
        const Vec2 muzzle = d.pos + Vec2{cast.direction * (pin.x - 128.f) * height / 256.f,
            cfg::kDragonRadius + (pin.y - 240.f) * height / 256.f - carpet::lift(timing.launch, scale)};
        const Vec2 target{d.pos.x, std::min(d.pos.y + cfg::kDragonRadius, bounds_.bottom())};
        const Vec2 drop = target - muzzle;
        const float clearance = std::min(carpet::clearance * scale, drop.length() * .35f);
        const Vec2 start = muzzle + drop.normalized() * clearance;
        const Vec2 aim{target.x - start.x, (target.y - start.y) * .4f};
        Projectile projectile;
        projectile.defenseDamageOwner=defenseDamageOwner();
        projectile.pos = start;
        projectile.damage = d.attack() * skill.power;
        projectile.carpetBomb = CarpetFlight{start, target, aim, timing.flight, std::max(0.f, end - timing.launch),
                                             scale, timing.impactScale, skillRadius(skill)};
        projectile.molten = cast.molten;
        projectile.casterSpecies=dragon_.species;
        projectiles_.push_back(std::move(projectile));
    }
    const float autoTime = std::min(end, carpet::lastDrop) - cursor;
    if (autoTime > 0.f) moveDragon(autoTime, forward, carpet::runSpeed);
    const float recoveryTime = std::min(end, carpet::flightEnd) - std::max(cursor, carpet::lastDrop);
    if (recoveryTime > 0.f) moveDragon(recoveryTime, recoveryInput, carpet::recoverySpeed);
    if (end > carpet::flightEnd) moveDragon(end - carpet::flightEnd, recoveryInput, 1.f);
    cast.time = end;
    if (end >= carpet::flightEnd) d.carpetCast.reset();
    d.flying = d.carpetCast.has_value();
}

void World::advanceCarpetFlight(Projectile& projectile, float dt) {
    if (!projectile.carpetBomb) return;
    auto& f = *projectile.carpetBomb;
    const float elapsed = f.firstStep >= 0.f ? std::exchange(f.firstStep, -1.f) : dt;
    projectile.t += elapsed;
    const float u = std::clamp(projectile.t / f.duration, 0.f, 1.f);
    const Vec2 span = f.target - f.origin;
    projectile.pos = f.origin + Vec2{span.x * u, span.y * u * (.4f + .6f * u)};
    f.aim = {span.x, span.y * (.4f + 1.2f * u)};
    if (u < 1.f) return;
    projectile.alive = false;
    if (!bounds_.contains(f.target.x, f.target.y)) return;
    for (Enemy& enemy : enemies_) {
        if (!enemy.hopping() && inSkillCircle(enemy, f.target, f.radius, sizeScale_))
            damageEnemy(enemy, projectile.damage, true, false, projectile.molten);
    }
    const float endTimeSinceImpact = projectile.t - f.duration;
    for (int layer = carpet::smoke; layer <= carpet::explosion; ++layer) {
        const auto& atlas = carpet::atlases[layer];
        addFx(FxType::Hit, f.target, f.target, f.scale * f.impactScale,
              atlas.duration(), 0);
        fx_.back().key = atlas.key;
        fx_.back().inFront = false;
        fx_.back().t = endTimeSinceImpact - dt - carpet::impactDelay[layer];
    }
}

void World::advanceCoreOverheat(float dt) {
    DragonActor& d = dragon_;
    if (d.overheatSkill < 0) return;
    if (!d.alive || d.held) {
        d.overheatSkill = -1;
        d.overheatMolten.reset();
        return;
    }
    d.overheatWindup -= dt;
    if (d.overheatWindup > 0.f) return;

    const SpeciesDef& sp = speciesDef(d.species);
    const SkillDef& skill = sp.skills[static_cast<size_t>(d.overheatSkill)];
    d.overheatSkill = -1;
    const MoltenCastRef molten = std::move(d.overheatMolten);
    d.overheatResidual = kCoreOverheatResidual + dt;
    const Vec2 center = d.pos;
    for (Enemy& enemy : enemies_) {
        if (inSkillCircle(enemy, center, skillRadius(skill), sizeScale_))
            damageEnemy(enemy, d.attack() * skill.power, true, false, molten);
    }
    // 뒤의 원형 파동과 앞의 불꽃은 같은 월드 좌표와 수명을 사용한다.
    const float height = 2.4f * skillRadius(skill);
    addFx(FxType::Ring, center, center, height, skill.duration, sp.color);
    fx_.back().key = skill.fx;
    fx_.back().inFront = false;
    fx_.back().t = -dt;
    addFx(FxType::Hit, center, center, height, skill.duration, sp.color);
    fx_.back().key = skill.fxImpact;
    fx_.back().t = -dt;
}

void World::advanceSteelAttack(float dt) {
    DragonActor& d = dragon_;
    if (!d.steelAttack) return;
    const SteelAttackCast cast = *d.steelAttack;
    const Enemy* target = findEnemy(cast.targetId);
    if (!d.alive || d.anim != AnimState::Attack || d.skillMotion >= 0 || d.skillCast || d.breath || !target) {
        d.steelAttack.reset();
        return;
    }
    // 이동 입력과 조준 방향은 별개다. 발사 전에는 표적 쪽을 바라본다.
    if (target->pos.x != d.pos.x)
        d.facing = {target->pos.x < d.pos.x ? -1.f : 1.f, 0.f};
    if (cast.startsThisStep) {
        d.steelAttack->startsThisStep = false;
        d.animTime = -dt;
        d.animHold = kSteelBasicDuration + dt;
        return;
    }
    const float untilLaunch = kSteelBasicLaunch - d.animTime;
    if (dt < untilLaunch) return;
    d.steelAttack.reset();

    const float height = cfg::kDragonRadius * 3.f * sizeScale_ *
        speciesDef(d.species).anims[static_cast<int>(AnimState::Attack)].renderScale;
    Projectile shot;
    shot.defenseDamageOwner=defenseDamageOwner();
    shot.pos = d.pos + Vec2{d.facing.x * kSteelBasicMouthX * height,
                            cfg::kDragonRadius - kSteelBasicMouthY * height};
    shot.targetId = target->id;
    const float travelStep = std::clamp(dt - untilLaunch, 0.f, dt);
    if (cast.skill >= 0) {
        const SkillDef& skill = speciesDef(d.species).skills[static_cast<size_t>(cast.skill)];
        shot.skill = cast.skill;
        shot.speed = cfg::kProjectileSpeed * 1.1f;
        shot.damage = d.attack() * skill.power;
        shot.furnace = FurnaceFlight{travelStep, skill.range, d.species};
        shot.molten = cast.molten;
        shot.casterSpecies=dragon_.species;
        projectiles_.push_back(shot);
        return;
    }
    shot.speed = cfg::kProjectileSpeed;
    shot.damage = d.stats.atk * cfg::kBasicAttackPower;
    const Vec2 to = target->pos - shot.pos;
    Vec2 aim = to.normalized();
    if (aim.length() == 0.f) aim = d.facing;
    shot.steelBasic = SteelBasicFlight{aim, sizeScale_, travelStep};
    shot.casterSpecies=dragon_.species;
    projectiles_.push_back(shot);
}

void World::advanceSteelBasicFlight(Projectile& shot, float dt) {
    if (!shot.steelBasic) return;
    auto& flight = *shot.steelBasic;
    const float elapsed = flight.firstStep >= 0.f ? flight.firstStep : dt;
    flight.firstStep = -1.f;
    const float distanceLeft = std::max(0.f, cfg::kBasicAttackRange - shot.speed * shot.t);
    const float step = std::clamp(shot.speed * elapsed, 0.f, distanceLeft);
    Enemy* target = findEnemy(shot.targetId);
    if (target) {
        // 지정된 단일 표적의 기존 충돌 반경과 직선 구간의 첫 교점을 찾는다.
        const Vec2 to = target->pos - shot.pos;
        const float along = to.x * flight.aim.x + to.y * flight.aim.y;
        const float radius = target->radius * 0.6f;
        const float perpendicular = to.x * flight.aim.y - to.y * flight.aim.x;
        const float chordSquared = radius * radius - perpendicular * perpendicular;
        if (chordSquared >= 0.f) {
            const float chord = std::sqrt(chordSquared);
            const float contact = std::max(0.f, along - chord);
            if (along + chord >= 0.f && contact <= step) {
                const Vec2 at = shot.pos + flight.aim * contact;
                damageEnemy(*target, shot.damage);
                addFx(FxType::Hit, at, at + flight.aim, 80.f * flight.scale, kSteelBasicHitDuration,
                      speciesDef(shot.casterSpecies.value_or(dragon_.species)).color);
                fx_.back().key = "basic_hit";
                fx_.back().casterSpecies=shot.casterSpecies;
                fx_.back().t = -dt;  // 같은 틱의 updateFx 후 F01로 시작한다.
                shot.alive = false;
                return;
            }
        }
    }
    shot.pos += flight.aim * step;
    shot.t += elapsed;
    shot.alive = step < distanceLeft && projectileFlightBounds().contains(shot.pos.x, shot.pos.y);
}

void World::advanceWingBurn(Enemy& e, float dt) {
    if (e.alive && e.wingPushLeft > 0.f) {
        const float a = e.wingPushLeft / steelWingGust::pushTime;
        e.wingPushLeft = std::max(0.f, e.wingPushLeft - dt);
        const float b = e.wingPushLeft / steelWingGust::pushTime;
        e.pos = bounds_.clampPoint(e.pos + Vec2{e.wingPushDistance * (a*a-b*b), 0.f}, e.radius);
    }
    e.wingBurnPulse = std::max(0.f, e.wingBurnPulse - dt);
    if (!e.alive || e.wingBurnLeft <= 0.) return;
    const double step = std::min(e.wingBurnLeft, static_cast<double>(dt));
    e.wingBurnLeft -= step;
    e.wingBurnNext -= step;
    while (e.wingBurnNext <= 1e-6 && e.alive) {
        const DamageScope credit(defenseDamageOverride_,e.defenseWingBurnOwner);
        if (damageEnemy(e, e.wingBurnDamage, true, false)) {
            e.wingBurnPulse = std::max(e.wingBurnPulse, .125f + static_cast<float>(e.wingBurnNext));
        }
        e.wingBurnNext += steelWingGust::burnInterval;
    }
    if (!e.alive) e.wingBurnLeft = 0.;
}

void World::advanceWingGust(Projectile& shot, float dt) {
    auto& f = *shot.wingGust;
    const float step = f.firstStep >= 0.f ? std::exchange(f.firstStep, -1.f) : dt;
    const float from = f.length * std::clamp(shot.t / steelWingGust::travel, 0.f, 1.f);
    shot.t += step;
    const float to = f.length * std::clamp(shot.t / steelWingGust::travel, 0.f, 1.f);
    const Vec2 body=shot.pos-Vec2{f.direction*steelWingGust::sourceX*f.scale,0.f};
    const float bodyRadius=cfg::kDragonRadius*breathHit::bodyRadiusRatio*f.scale;
    if (from < f.length) for (auto& e : enemies_) {
        const Vec2 d = e.pos - shot.pos;
        const float r = scaledBody(e.radius, f.scale);
        if (!e.alive || e.hopping() || std::find(f.hit.begin(), f.hit.end(), e.id) != f.hit.end()) continue;
        const Vec2 rel=e.pos-body;
        const bool bodyContact=from==0.f && steelWingGust::touchesBody(rel.x,rel.y,bodyRadius,r);
        const bool frontContact=steelWingGust::crossed(d.x*f.direction,d.y,from,to,r,f.halfHeight);
        if (!bodyContact && !frontContact) continue;
        f.hit.push_back(e.id);
        if (!damageEnemy(e, shot.damage, true, false, shot.molten) || !e.alive) continue;
        if (enemyDef(e.kind).role != EnemyRole::Boss) {
            e.wingPushLeft = steelWingGust::pushTime;
            e.wingPushDistance = f.direction * steelWingGust::push * f.scale;
        }
        if (e.wingBurnLeft <= 0.) e.wingBurnNext = steelWingGust::burnInterval;
        e.wingBurnLeft = steelWingGust::burnDuration;
        e.wingBurnDamage = f.attack * steelWingGust::attackFraction;
        e.defenseWingBurnOwner=defenseDamageOwner();
    }
    shot.alive = shot.t < steelWingGust::fxLife;
}

void World::advanceShatterburst(Projectile& shot, float dt) {
    auto& f = *shot.shatterburst;
    const float elapsed = f.firstStep >= 0.f ? std::exchange(f.firstStep, -1.f) : dt;
    float blastStep = elapsed;
    if (!f.impacted) {
        const auto& viewport=projectileFlightBounds();
        const float edge = f.direction < 0.f ? shot.pos.x - viewport.x : viewport.right() - shot.pos.x;
        const float step = std::max(0.f, std::min({edge, f.remaining, shot.speed * elapsed}));
        float first = std::numeric_limits<float>::infinity();
        if (viewport.contains(shot.pos.x, shot.pos.y)) {
            for (const auto& e : enemies_) {
                if (!e.alive || e.hopping()) continue;
                const float entry = steelShatter::contact(shot.pos, e.pos, f.direction,
                    scaledBody(e.radius, sizeScale_) + steelShatter::orbRadius * f.scale, step);
                if (entry >= 0.f) first = std::min(first, entry);
            }
        }
        if (std::isfinite(first)) {
            shot.pos.x += f.direction * first;
            f.impacted = true;
            blastStep = std::max(0.f, elapsed - first / shot.speed);
        } else {
            shot.pos.x += f.direction * step;
            shot.t += elapsed;
            f.remaining -= step;
            shot.alive = f.remaining > .001f && step + .001f < edge &&
                viewport.contains(shot.pos.x, shot.pos.y);
            return;
        }
    }
    f.age += blastStep;
    while (f.hits < steelShatter::hitCount && f.age + 1e-6f >= f.hits * steelShatter::hitInterval) {
        ++f.hits;
        for (auto& e : enemies_) {
            if (!e.alive || e.hopping() ||
                !steelShatter::inBlast(shot.pos, e.pos, f.direction, f.span, f.halfHeight,
                                      scaledBody(e.radius, sizeScale_))) continue;
            damageEnemy(e, shot.damage, true, false, shot.molten);
        }
    }
    shot.alive = f.age < steelShatter::fxLife;
}

void World::beginBoneShot(int skillIndex, const Enemy& target, bool basic) {
    DragonActor& d = dragon_;
    const SkillDef& skill = speciesDef(d.species).skills[static_cast<size_t>(skillIndex)];
    SkillCast cast;
    cast.skill = skillIndex;
    cast.boneShotBasic = basic;
    if (basic) cast.boneShotTargetId = target.id;
    cast.facingLeft = target.pos.x == d.pos.x ? d.facing.x < 0.f : target.pos.x < d.pos.x;
    const float direction = cast.facingLeft ? -1.f : 1.f;
    const float height = cfg::kDragonRadius * 3.f * sizeScale_ * skill.motionAnim.renderScale * kAwakenedBodyScale;
    const Vec2 origin = d.pos + Vec2{direction * kBoneShotLaunchX * height,
        cfg::kDragonRadius - kBoneShotLaunchY * height};
    cast.boneShotOrigin = origin;
    cast.aim = (target.pos - origin).normalized();
    if (cast.aim.length() == 0.f) cast.aim = {direction, 0.f};
    cast.hitTime = cast.fxTime = 7.f / 16.f;
    cast.lockTime = basic ? cast.hitTime : 1.f;
    d.facing = {direction, 0.f};
    d.dashTime = 0.f;
    d.moving = false;
    d.skillCast = cast;
    if (basic) {
        d.skillMotion = skillIndex;
        d.animTime = 0.f;
        setDragonAnim(AnimState::Attack, 1.f);
    }
}

float World::skillRange(const SkillDef& s) const {
    if (s.emberSweep) return (s.range + emberSweep::nearOffset + s.radius + 60.f) * sizeScale_;
    if (s.demonTwinShear)
        return demonTwinShear::castRange(s.range*sizeScale_,skillRadius(s));
    return (s.soulfire || s.spectralCleave || (s.demonBackdraft && s.scaleWithSize))
        ? s.range*sizeScale_ : s.range;
}

void World::setSlots(const std::array<int, kSkillSlots>& s) {
    slots_ = s;
    const SpeciesDef& sp = speciesDef(dragon_.species);
    for (int& v : slots_)
        if (v >= 0 && v < static_cast<int>(sp.skills.size()) && sp.skills[static_cast<size_t>(v)].ultimate) v = -1;
}

int World::ultimateSkill() const {
    const SpeciesDef& sp = speciesDef(dragon_.species);
    for (size_t i = 0; i < sp.skills.size(); ++i)
        if (sp.skills[i].ultimate) return static_cast<int>(i);
    return -1;
}

// 2026-11-20: 궁극기는 장착 칸 밖의 전용 칸이고 자동 모드에서도 쓴다(사용자 결정). 그래서 예전의
// "장착 필요"·"수동 모드 전용" 조건이 없다. 영혼을 쓰는 궁극기만 영혼 10개를 요구한다.
const char* World::ultimateBlockedReason(bool inCombat) const {
    const DragonActor& d = dragon_;
    const int i = ultimateSkill();
    if (i < 0 || !skillUnlocked(i) || i >= static_cast<int>(d.skillCd.size())) return "궁극기 미해제";
    const SkillDef& s = speciesDef(d.species).skills[static_cast<size_t>(i)];
    if ((d.emberSweep && d.emberSweep->elapsed < emberSweep::poseEnd) || d.procession || d.skillCast || (d.breath && d.breath->elapsed < d.breath->inputLock) || d.held)
        return "시전 중 잠금";
    if (s.furnaceGate && (d.furnaceGate || d.flying || d.carpetCast || d.dashTime > 0.f))
        return "지상에서 사용 가능";
    if (d.skillCd[static_cast<size_t>(i)] > 0.f) return "궁극기 재사용 대기";
    if (s.demonRedLaw && (!abyssLedgerUnlocked() || !d.abyssLedger.full())) return "심연각인 6개 필요";
    if (s.demonRedLaw && (d.flying || d.dashTime > 0.f)) return "지상에서 사용 가능";
    if (s.ultimateUsesSouls && !ultimateCharge().full()) return "영혼 10개 필요";
    if (!inCombat) return "전투 중에 사용 가능";
    if (aliveEnemyCount() == 0) return "대상 없음";
    return nullptr;
}

bool World::castUltimate(bool aiChoice) {
    const int i = ultimateSkill();
    if (i < 0) return false;
    if (const char* blocked = ultimateBlockedReason(true)) {
        if (!aiChoice) addText(blocked, dragon_.pos - Vec2{0.f, 60.f}, 0xFFCCCCCC, 14.f, 0.8f);
        return false;
    }
    const SkillDef& s = speciesDef(dragon_.species).skills[static_cast<size_t>(i)];
    // 죽음의 행렬은 첫 충돌에서 영혼을 확정한다(시전 안에서 처리). 다른 궁극기는 시전 성공 때 바로 쓴다.
    if (s.kind == SkillKind::Procession) return castSkill(i, aiChoice);
    const bool cast = castSkill(i, aiChoice);
    if (cast && s.ultimateUsesSouls) dragon_.souls = std::max(0, dragon_.souls - kUltimateSoulCost);
    return cast;
}

static Vec2 furnaceFoot(const Enemy& enemy) {
    return {enemy.pos.x, enemy.pos.y + enemy.radius};
}

static bool inFurnacePillar(const Enemy& e, Vec2 foot, float radius, float scale, float sizeScale) {
    const float nearestX = std::clamp(e.pos.x, foot.x - radius, foot.x + radius);
    const float nearestY = std::clamp(e.pos.y, foot.y - furnaceGate::previewHeight * scale, foot.y);
    const float reach = scaledBody(e.radius, sizeScale);
    const float dx = e.pos.x - nearestX, dy = e.pos.y - nearestY;
    return dx * dx + dy * dy <= reach * reach;
}

void World::addReforgeHeat(int amount) {
    auto& d = dragon_;
    if (d.reforge && d.alive && !d.flying && d.reforge->age < d.reforge->duration &&
        steelReforge::inside(*d.reforge,d.pos))
        d.reforge->heat = std::min(steelReforge::maxHeat,d.reforge->heat+amount);
}

void World::advanceReforge(float dt) {
    auto& d = dragon_;
    if (!d.alive) { d.reforge.reset(); return; }
    if (!d.reforge || dt <= 0.f) return;
    auto& f = *d.reforge;
    f.age += dt;
    f.pulseAge += dt;
    while (f.beat*steelReforge::interval <= std::min(f.duration,f.age)+1e-5f) {
        const float eventAge = std::max(0.f,f.age-f.beat*steelReforge::interval);
        ++f.beat;
        if (d.flying || !steelReforge::inside(f,d.pos) || d.hp >= d.stats.maxHp) continue;
        const float healed = std::min(d.stats.maxHp-d.hp,d.stats.maxHp*steelReforge::healFraction(f.baseHeal,f.heat));
        d.hp += healed;
        f.pulseAge = eventAge;
        if (eventAge < steelReforge::pulseLife)
            addText("+" + std::to_string(std::max(1,static_cast<int>(std::lround(healed)))),
                    d.pos-Vec2{0.f,65.f},0xFFABEDBC,13.f,.62f);
    }
    if (f.age >= f.duration+steelReforge::cooling) d.reforge.reset();
}

namespace {
bool manifestationEligible(const SkillDef& s) {
    if (s.ultimate || s.boneShot || s.soulShackles || s.ancestralManifestation) return false;
    return s.kind==SkillKind::Projectile || s.kind==SkillKind::Burst ||
           s.kind==SkillKind::Line || s.kind==SkillKind::Zone;
}
}
bool World::canManifest(const DragonActor& owner, int slot) const {
    const auto& sp=speciesDef(owner.species);
    const int remembered=owner.lastManifestationSkill;
    if (sp.key!="revenant" || remembered<0 || remembered>=static_cast<int>(sp.skills.size()) ||
        !owner.alive || owner.held || owner.flying || owner.defenseHurricane) return false;
    if (std::any_of(manifestations_.begin(),manifestations_.end(),[slot](const auto& m){return m.owner==slot;}))
        return false;
    const auto& s=sp.skills[static_cast<size_t>(remembered)];
    if (!manifestationEligible(s)) return false;
    const float range=s.kind==SkillKind::Burst?skillRadius(s):
        s.kind==SkillKind::Zone?skillRange(s):
        s.kind==SkillKind::Line?std::max(s.range,skillRange(s)):s.range;
    return std::any_of(enemies_.begin(),enemies_.end(),[&](const Enemy& e){
        return e.alive && !e.hopping() &&
            (!onDefenseMap() || owner.defenseSector<0 ||
             defenseOwners_[defenseHalf(e.pos,defenseCenter_)]==owner.defenseSector) && (s.kind==SkillKind::Burst
            ? inSkillCircle(e,owner.pos,range,sizeScale_)
            : distance(e.pos,owner.pos)<=range);
    });
}

void World::clearManifestations() {
    for (const auto& m:manifestations_) {
        if (m.emitted) continue;
        if (m.owner>=static_cast<int>(party_.size())) continue;
        auto& owner=m.owner==swappedAlly_?dragon_:
            m.owner>=0?party_[static_cast<size_t>(m.owner)].actor:dragon_;
        if (m.summon>=0 && m.summon<static_cast<int>(owner.skillCd.size()))
            owner.skillCd[static_cast<size_t>(m.summon)]=0.f;
    }
    manifestations_.clear();
    projectiles_.erase(std::remove_if(projectiles_.begin(),projectiles_.end(),
        [](const Projectile& p){return p.manifested;}),projectiles_.end());
    dots_.erase(std::remove_if(dots_.begin(),dots_.end(),
        [](const DotZone& z){return z.manifested;}),dots_.end());
    fx_.erase(std::remove_if(fx_.begin(),fx_.end(),
        [](const Fx& f){return f.manifested;}),fx_.end());
}

void World::advanceManifestations(float dt) {
    for (auto& m:manifestations_) {
        if (m.owner>=static_cast<int>(party_.size())) {m.age=AncestralManifestation::end;continue;}
        auto& owner=m.owner<0?dragon_:party_[static_cast<size_t>(m.owner)].actor;
        auto& a=m.proxy;
        const float before=m.age;
        m.age+=dt;
        if (!owner.alive) {
            a.breath.reset();
            a.skillCast.reset();
            if (!m.emitted && before<AncestralManifestation::release) {
                owner.skillCd[static_cast<size_t>(m.summon)]=0.f;
                m.age=std::max(m.age,2.f);
            }
            continue;
        }
        if (m.age<AncestralManifestation::release || (!a.breath && !a.skillCast && before>=AncestralManifestation::release)) continue;
        const auto& s=speciesDef(a.species).skills[static_cast<size_t>(m.skill)];
        const size_t oldProjectiles=projectiles_.size(), oldDots=dots_.size();
        const size_t oldFx=fx_.size();
        {
            struct Scope {
                DragonActor& real; DragonActor& proxy; DragonActor*& credit; DragonActor* previous;
                Scope(DragonActor& r,DragonActor& p,DragonActor*& c,DragonActor& owner)
                    :real(r),proxy(p),credit(c),previous(c) {
                    std::swap(real,proxy);credit=&owner==&real?&proxy:&owner;
                }
                ~Scope(){credit=previous;std::swap(real,proxy);}
            } scope(dragon_,a,manifestationDamageActor_,owner);
            const DamageScope credit(defenseDamageOverride_,m.owner);
            if (before<AncestralManifestation::release) {
                float range=s.kind==SkillKind::Burst?skillRadius(s):s.kind==SkillKind::Zone?skillRange(s):
                    s.kind==SkillKind::Line?std::max(s.range,skillRange(s)):s.range;
                const Enemy* target=nullptr;
                float near=std::numeric_limits<float>::infinity();
                for (const auto& e:enemies_) {
                    if (!e.alive || e.hopping() || (onDefenseMap() && dragon_.defenseSector>=0 &&
                        defenseOwners_[defenseHalf(e.pos,defenseCenter_)]!=dragon_.defenseSector)) continue;
                    const float dist=distance(e.pos,dragon_.pos);
                    if (s.kind==SkillKind::Burst?!inSkillCircle(e,dragon_.pos,range,sizeScale_):dist>range)
                        continue;
                    if (!target || dist<near || (dist==near && e.id<target->id)) {near=dist;target=&e;}
                }
                if (target) {
                    if (target->pos.x!=dragon_.pos.x) dragon_.facing={target->pos.x<dragon_.pos.x?-1.f:1.f,0.f};
                    m.emitted=castSkillImpl(m.skill,true,{});
                }
            }
            const float active=m.emitted?std::min(dt,m.age-AncestralManifestation::release):0.f;
            if (active>0.f) {
                advanceBreath(active);
                advanceSkillCast(active);
            }
        }
        if (!m.emitted && before<AncestralManifestation::release)
            owner.skillCd[static_cast<size_t>(m.summon)]=0.f;
        for (size_t k=oldProjectiles;k<projectiles_.size();++k) projectiles_[k].manifested=true;
        for (size_t k=oldDots;k<dots_.size();++k) dots_[k].manifested=true;
        for (size_t k=oldFx;k<fx_.size();++k) {fx_[k].manifested=true;fx_[k].casterSpecies=a.species;}
    }
    manifestations_.erase(std::remove_if(manifestations_.begin(),manifestations_.end(),[](const auto& m){
        return m.age>=AncestralManifestation::end && !m.proxy.breath && !m.proxy.skillCast;
    }),manifestations_.end());
}

bool World::castSkill(int i, bool aiChoice, Vec2 moveInput) {
    auto& d = dragon_;
    const bool fromField = d.reforge && d.alive && !d.flying && d.reforge->age < d.reforge->duration &&
                           steelReforge::inside(*d.reforge,d.pos);
    const bool cast = castSkillImpl(i,aiChoice,moveInput);
    if (cast && speciesDef(d.species).key=="revenant" &&
        manifestationEligible(speciesDef(d.species).skills[static_cast<size_t>(i)]))
        d.lastManifestationSkill=i;
    if (cast && fromField && d.reforge && !speciesDef(d.species).skills[static_cast<size_t>(i)].steelReforge)
        d.reforge->heat = std::min(steelReforge::maxHeat,d.reforge->heat+2);
    return cast;
}

bool World::castSkillImpl(int i, bool aiChoice, Vec2 moveInput) {
    DragonActor& d = dragon_;
    const SpeciesDef& sp = speciesDef(d.species);
    if (i < 0 || i >= static_cast<int>(sp.skills.size())) return false;
    const SkillDef& s = sp.skills[static_cast<size_t>(i)];
    if (s.ancestralManifestation) {
        if (!skillUnlocked(i) || i>=static_cast<int>(d.skillCd.size()) ||
            d.skillCd[static_cast<size_t>(i)]>0.f) return false;
        if (!canManifest(d,swappedAlly_)) {
            if (!aiChoice) addText(d.lastManifestationSkill<0?"복제할 스킬 기록 없음":"복제할 대상 없음",
                d.pos-Vec2{0.f,74.f},0xFFBBDCDA,14.f,.75f);
            return false;
        }
        AncestralManifestation m;
        m.owner=swappedAlly_;m.skill=d.lastManifestationSkill;m.summon=i;
        auto& proxy=m.proxy;
        proxy.species=d.species;proxy.level=d.level;proxy.stats=d.stats;
        proxy.stats.atk=d.attack()*.70f;proxy.hp=d.hp;proxy.pos=d.pos;proxy.facing=d.facing;
        proxy.groundY=d.groundY;proxy.defenseSector=d.defenseSector;proxy.defenseAnchor=d.defenseAnchor;
        proxy.skillCd.resize(sp.skills.size());
        const auto& replay=sp.skills[static_cast<size_t>(m.skill)];
        const Enemy* target=nearestEnemy(d.pos,std::max(replay.range,replay.radius)*std::max(1.f,sizeScale_));
        if (target && target->pos.x!=d.pos.x) proxy.facing={target->pos.x<d.pos.x?-1.f:1.f,0.f};
        manifestations_.push_back(std::move(m));
        d.skillCd[static_cast<size_t>(i)]=s.cooldown;
        addText(s.name,d.pos-Vec2{0.f,78.f},0xFF9FEFDA,15.f,.9f);
        return true;
    }
    if ((d.emberSweep && d.emberSweep->elapsed < emberSweep::poseEnd) || d.recallFlight || d.carpetCast || (d.breath && d.breath->elapsed < d.breath->inputLock)) return false;
    if (d.steelAttack && d.steelAttack->skill >= 0) return false;
    if (d.skillCast || d.procession) return false;  // 2026-11-18: 타격 프레임 스킬이 끝날 때까지 다른 스킬을 막는다
    if (s.kind == SkillKind::Procession) {
        const char* blocked = i == ultimateSkill() ? ultimateBlockedReason(true) : "궁극기 미해제";
        const Enemy* target = blocked ? nullptr : nearestEnemy(d.pos, std::numeric_limits<float>::max());
        if (!blocked && !target) blocked = "대상 없음";
        if (blocked) {
            if (!aiChoice) addText(blocked, d.pos - Vec2{0.f, 60.f}, 0xFFCCCCCC, 14.f, 0.8f);
            return false;
        }
        const auto payment = beginUltimatePayment({true, true, true});
        if (!payment) return false;
        const float dx = target->pos.x - d.pos.x;
        const bool left = std::fabs(dx) > 0.01f ? dx < 0.f : d.facing.x < 0.f;
        Vec2 aim = (target->pos - d.pos).normalized();
        if (aim.length() == 0.f) aim = {left ? -1.f : 1.f, 0.f};
        const float rearOffset = 55.f * std::clamp(sizeScale_, 0.5f, 3.f);
        const Vec2 rear = d.pos - aim * rearOffset;
        const float crossingDistance = std::hypot(bounds_.w, bounds_.h) + rearOffset;
        const float flightLimit = crossingDistance / s.processionSpeed + s.processionLifetime;
        d.procession = ProcessionCast{i, *payment, d.pos, rear, left, flightLimit, 0.f, 0, false, {}, {}};
        d.procession->waves.reserve(static_cast<size_t>(s.processionShots));
        d.procession->claimedTargets.reserve(static_cast<size_t>(s.processionShots));
        d.facing = {left ? -1.f : 1.f, 0.f};
        d.dashTime = 0.f;
        d.moving = false;
        d.skillMotion = i;
        d.animTime = 0.f;
        setDragonAnim(AnimState::Attack, ProcessionCast::firstLaunch);
        return true;
    }
    if (!skillUnlocked(i)) {
        if (!aiChoice) addText("Lv." + std::to_string(s.unlockLevel) + " 필요", d.pos - Vec2{0.f, 60.f}, 0xFFCCCCCC, 14.f, 0.8f);
        return false;
    }
    if (i >= static_cast<int>(d.skillCd.size())) return false;
    if (std::any_of(soulShackles_.begin(),soulShackles_.end(),[&](const SoulShackle& link){
        return link.owner==swappedAlly_ && link.opening<SoulShackle::windup+SoulShackle::reveal;
    })) return false;
    if (s.steelReforge) {
        if (sp.key != "steel_dragon" || !d.alive || d.held || d.flying || d.dashTime > 0.f ||
            d.skillCd[static_cast<size_t>(i)] > 0.f || s.radius <= 0.f || s.duration < steelReforge::interval)
            return false;
        const float r = skillRadius(s);
        if (aiChoice && (d.hp >= d.stats.maxHp*.75f || !nearestEnemy(d.pos,r*1.6f))) return false;
        d.reforge = steelReforge::Field{d.pos,r,s.duration,s.power};
        d.skillCd[static_cast<size_t>(i)] = s.cooldown;
        addText(s.name,d.pos-Vec2{0.f,78.f},0xFFF9A759,15.f,.9f);
        return true;
    }
    if (s.boneShot && d.awakened) {
        if (aiChoice) return false;  // 자동 선택은 변신을 해제하지 않는다.
        d.awakened = false;
        addText("각성 해제", d.pos - Vec2{0.f, 78.f}, sp.color, 15.f, 0.9f);
        return true;
    }
    if (s.demonRecall) {
        if (sp.key != "demon" || !d.alive || d.held || d.flying || d.dashTime > 0.f ||
            (d.riftLash && !d.riftLash->hit) || s.ultimate) return false;
        const Vec2 start = d.pos;
        Vec2 landing;
        const bool returning = d.recallAnchor.has_value();
        if (returning) {
            const auto& anchor = *d.recallAnchor;
            if (aiChoice || !anchor.manual || anchor.skill != i ||
                anchor.elapsed + 1e-6f < demonRecall::armTime || anchor.elapsed >= anchor.duration)
                return false;
            landing = clampDragonPosition(anchor.origin);
            if (!recallLandingClear(landing) || distance(start, landing) < 2.f) return false;
            d.recallAnchor.reset();
        } else {
            if (d.skillCd[static_cast<size_t>(i)] > 0.f || s.range <= 0.f ||
                s.duration <= demonRecall::armTime) return false;
            Vec2 dir = moveInput;
            if (aiChoice) {
                const Enemy* threat = nearestEnemy(start, demonRecall::autoThreatRadius * sizeScale_);
                if (!threat) return false;
                dir = start - threat->pos;
            }
            if (dir.length() < .01f) dir = d.facing;
            if (dir.length() < .01f) dir = {1.f, 0.f};
            const float travel = demonRecall::travelRange(s.range, d.level, s.unlockLevel,
                                                          s.scaleWithSize ? sizeScale_ : 1.f);
            const auto spot = recallLanding(start, start + dir.normalized() * travel);
            if (!spot) return false;
            landing = *spot;
            d.skillCd[static_cast<size_t>(i)] = s.cooldown;
        }

        const bool left = std::fabs(landing.x - start.x) > .01f ? landing.x < start.x : d.facing.x < 0.f;
        d.recallFlight = DemonRecallFlight{i, start, landing, 0.f, sizeScale_, left, returning, !aiChoice};
        d.moving = false;
        d.facing = {left ? -1.f : 1.f, 0.f};
        d.skillMotion = -1;
        d.animTime = 0.f;
        setDragonAnim(AnimState::Idle, 0.f);
        return true;
    }
    if (d.skillCd[static_cast<size_t>(i)] > 0.f) return false;

    Vec2 facingDir = d.facing.length() > 0.01f ? d.facing : Vec2{1.f, 0.f};
    if (s.soulShackles) {
        if (sp.key!="revenant" || !d.alive || d.held || d.flying) return false;
        if (!bindSoulShackles(s,i)) {
            if(!aiChoice) addText("저주에 걸린 적이 두 명 이상 필요",d.pos-Vec2{0.f,74.f},0xFFBBDCDA,14.f,.8f);
            return false;
        }
        d.skillCd[static_cast<size_t>(i)]=s.cooldown;
        d.skillMotion=-1;
        const auto& first=soulShackles_.back().nodes[0];
        d.facing={first.anchor.x<d.pos.x?-1.f:1.f,0.f};
        if (!s.motion.empty()) d.skillMotion=i;
        d.animTime=0.f;
        setDragonAnim(AnimState::Attack,SoulShackle::windup+SoulShackle::reveal);
        addText(s.name,d.pos-Vec2{0.f,78.f},0xFF9FEFDA,15.f,.9f);
        return true;
    }
    switch (s.kind) {
        case SkillKind::Projectile: {
            if (s.demonSpire) {
                if (!placeDemonSpire(i, s, aiChoice)) return false;
                break;
            }
            if (s.steelWingGust) {
                if (sp.key != "steel_dragon" || d.held || d.flying || d.dashTime > 0.f ||
                    s.range <= 0.f || s.radius <= 0.f) return false;
                float side = d.facing.x < 0.f ? -1.f : 1.f;
                if (aiChoice) {
                    const Enemy* best = nullptr;
                    float score = std::numeric_limits<float>::infinity();
                    for (const auto& e : enemies_) {
                        if (!e.alive || e.hopping()) continue;
                        const Vec2 delta = e.pos - d.pos;
                        const float dist = std::fabs(delta.x);
                        const float er=scaledBody(e.radius,sizeScale_);
                        const bool body=steelWingGust::touchesBody(delta.x,delta.y,
                            cfg::kDragonRadius*breathHit::bodyRadiusRatio*sizeScale_,er);
                        if (!body && !steelWingGust::crossed(dist - steelWingGust::sourceX * sizeScale_, delta.y, 0.f,
                                s.range * sizeScale_, er, s.radius * sizeScale_)) continue;
                        if (dist < score) { best = &e; score = dist; }
                    }
                    if (!best) return false;
                    side = best->pos.x < d.pos.x ? -1.f : 1.f;
                }
                SkillCast c;
                c.skill = i;
                c.facingLeft = side < 0.f;
                c.aim = {side, 0.f};
                c.fxDone = true;
                c.hitTime = steelWingGust::release;
                c.lockTime = steelWingGust::recovery;
                d.skillCast = c;
                d.moving = false;
                d.facing = c.aim;
                break;
            }
            if (s.steelShatterburst) {
                if (sp.key != "steel_dragon" || d.held || d.flying || d.dashTime > 0.f ||
                    s.range <= 0.f || s.radius <= 0.f || s.extra <= 0.f) return false;
                float side = d.facing.x < 0.f ? -1.f : 1.f;
                const float h = cfg::kDragonRadius * 3.f * sizeScale_ *
                    sp.anims[static_cast<int>(AnimState::Attack)].renderScale;
                if (aiChoice) {
                    const Enemy* best = nullptr;
                    float near = std::numeric_limits<float>::infinity();
                    for (const auto& e : enemies_) {
                        if (!e.alive || e.hopping()) continue;
                        const float sign = e.pos.x < d.pos.x ? -1.f : 1.f;
                        const Vec2 at = steelShatter::mouth(d.pos, sign, h, cfg::kDragonRadius);
                        const float entry = steelShatter::contact(at, e.pos, sign,
                            scaledBody(e.radius, sizeScale_) + steelShatter::orbRadius * sizeScale_,
                            s.range * sizeScale_);
                        if (entry >= 0.f && (entry < near || (entry == near && (!best || e.id < best->id)))) {
                            side = sign; near = entry; best = &e;
                        }
                    }
                    if (!best) return false;
                }
                SkillCast c;
                c.skill = i;
                c.facingLeft = side < 0.f;
                c.aim = {side, 0.f};
                c.fxDone = true;
                c.hitTime = steelShatter::launch;
                c.lockTime = steelShatter::recovery;
                d.skillCast = c;
                d.moving = false;
                d.facing = c.aim;
                break;
            }
            Enemy* t = nearestEnemy(d.pos, s.range);
            if (!t) {
                if (s.boneShot && !aiChoice) {
                    d.awakened = true;
                    d.skillCd[static_cast<size_t>(i)] = s.cooldown;
                    addText("각성", d.pos - Vec2{0.f, 78.f}, sp.color, 15.f, 0.9f);
                    return true;
                }
                if (!aiChoice) addText("대상 없음", d.pos - Vec2{0.f, 60.f}, 0xFFCCCCCC, 14.f, 0.6f);
                return false;
            }
            if (s.boneShot) {
                beginBoneShot(i, *t, false);
                break;
            }
            if (s.furnaceBurst) {
                d.skillMotion = -1;
                setDragonAnim(AnimState::Attack, kSteelBasicDuration);
                d.steelAttack = SteelAttackCast{t->id, i, true, newMoltenCast(s)};
                d.skillCd[static_cast<size_t>(i)] = s.cooldown;
                addText(s.name, d.pos - Vec2{0.f, 78.f}, sp.color | 0xFF000000, 15.f, 0.9f);
                return true;
            }
            Projectile p;
            p.defenseDamageOwner=defenseDamageOwner();
            p.pos = d.pos;
            p.targetId = t->id;
            p.speed = cfg::kProjectileSpeed * (sp.key=="shadow" && s.motion=="moon_spike"?1.48f:1.1f);
            p.damage = d.attack() * s.power;
            p.big = true;
            p.appliesCurse = sp.key == "revenant" && s.appliesCurse;
            p.skill = i;  // 날아가는 동안 쓸 효과 그림을 그리는 쪽에서 찾는다(2026-11-17)
            p.casterSpecies=dragon_.species;
            projectiles_.push_back(p);
            break;
        }
        case SkillKind::Burst: {
            if (sp.key=="shadow" && s.ultimate && s.motion=="eclipse_wings") {
                if (i!=ultimateSkill() || ultimateBlockedReason(true) || skillRadius(s)<=0.f) return false;
                const float radius=skillRadius(s);
                if(aiChoice && std::none_of(enemies_.begin(),enemies_.end(),[&](const Enemy& e) {
                    return !e.hopping() && inSkillCircle(e,d.pos,radius,sizeScale_);
                })) return false;
                SkillCast cast;
                cast.skill=i;cast.hitTime=.76f;cast.lockTime=1.20f;
                cast.facingLeft=d.facing.x<0.f;
                cast.shadowEclipse=SkillCast::ShadowEclipse{d.pos,radius,d.attack()*s.power};
                d.skillCast=cast;d.animTime=0.f;d.moving=false;
                addSkillFx(s,FxType::Ring,d.pos,d.pos,radius,cast.lockTime,0xFFAB84DB);
                return true;
            }
            if (s.demonRedLaw) {
                if (i != ultimateSkill() || ultimateBlockedReason(true) || !d.alive ||
                    (d.riftLash && !d.riftLash->hit) || skillRadius(s) <= 0.f) return false;
                const Vec2 foot = d.pos + Vec2{0.f, cfg::kDragonRadius};
                if (aiChoice && std::none_of(enemies_.begin(), enemies_.end(), [&](const Enemy& enemy) {
                    const Vec2 delta = furnaceFoot(enemy) - foot;
                    return enemy.alive && !enemy.hopping() && abyss::inside(delta.x, delta.y, skillRadius(s));
                })) return false;
                SkillCast cast;
                cast.skill = i;
                cast.hitTime = abyss::judgment;
                cast.lockTime = abyss::duration;
                cast.facingLeft = d.facing.x < 0.f;
                cast.redLaw = RedLawMark{foot, skillRadius(s), d.attack() * s.power};
                d.skillCast = std::move(cast);
                break;
            }
            bool any = false;
            for (Enemy& e : enemies_)
                if (inSkillCircle(e, d.pos, skillRadius(s), sizeScale_)) any = true;
            if (aiChoice && !any) return false;
            if (s.coreOverheat) {
                if (d.overheatSkill >= 0) return false;
                d.overheatSkill = i;
                d.overheatMolten = newMoltenCast(s);
                d.overheatWindup = kCoreOverheatWindup;
                d.skillCd[static_cast<size_t>(i)] = s.cooldown;
                return true;
            }
            for (Enemy& e : enemies_) {
                if (!inSkillCircle(e, d.pos, skillRadius(s), sizeScale_)) continue;
                damageEnemy(e, d.attack() * s.power, true, s.detonatesCurse);
                if (s.extra > 0.f) e.stun = std::max(e.stun, s.extra);
            }
            addSkillFx(s, FxType::Ring, d.pos, d.pos, skillRadius(s), 0.45f, sp.color);
            break;
        }
        case SkillKind::Line: {
            if (s.emberSweep) {
                if (sp.key!="steel_dragon" || d.emberSweep || d.furnaceGate || d.flying ||
                    d.held || d.dashTime>0.f || d.breath || d.steelAttack || s.range<=0.f || s.radius<=0.f)
                    return false;
                const float baseBody=cfg::kDragonRadius*3.f*sizeScale_;
                const float standingScale=sp.anims[static_cast<int>(AnimState::Idle)].renderScale;
                const float oldMuzzleOffset=emberSweep::mouthX*baseBody*emberSweep::groundReferenceBodyScale;
                const float body=baseBody*standingScale;
                const float foot=std::min(d.pos.y+cfg::kDragonRadius,bounds_.bottom());
                auto make=[&](float side) {
                    EmberSweepCast c;
                    c.scale=sizeScale_;
                    c.bodyScale=standingScale;
                    c.radius=s.radius*sizeScale_;
                    c.left=side<0.f;
                    c.mouth={d.pos.x+side*emberSweep::mouthX*body,foot-emberSweep::mouthAboveFoot*body};
                    // Moving the muzzle with the sprite must not move the approved ground footprint.
                    const float start=d.pos.x+side*(oldMuzzleOffset+emberSweep::nearOffset*sizeScale_);
                    c.nearPoint={std::clamp(start,bounds_.x,bounds_.right()),foot};
                    c.farPoint={std::clamp(c.nearPoint.x+side*s.range*sizeScale_,bounds_.x,bounds_.right()),foot};
                    c.rayDamage=d.attack()*s.extra;
                    c.burstDamage=d.attack()*s.power;
                    return c;
                };
                auto useful=[&](const EmberSweepCast& c) {
                    return std::any_of(enemies_.begin(),enemies_.end(),[&](const Enemy& e) {
                        if (!e.alive || e.hopping()) return false;
                        const float r=scaledBody(e.radius,sizeScale_);
                        if (emberSweep::inRay(e.pos,c.mouth,c.nearPoint,c.farPoint,r+2.f*sizeScale_)) return true;
                        for (int j=0;j<static_cast<int>(emberSweep::spots.size());++j)
                            if (emberSweep::inBlast(e.pos,c.point(j),c.radius*emberSweep::variation[j],r)) return true;
                        return false;
                    });
                };
                float side=d.facing.x<0.f?-1.f:1.f;
                if (!aiChoice && std::fabs(moveInput.x)>.1f) side=moveInput.x<0.f?-1.f:1.f;
                auto fits=[](const EmberSweepCast& c) {
                    return std::fabs(c.nearPoint.x-c.farPoint.x)>18.f*c.scale;
                };
                EmberSweepCast cast=make(side);
                if (aiChoice && (!fits(cast) || !useful(cast))) {
                    side=-side;
                    cast=make(side);
                    if (!fits(cast) || !useful(cast)) return false;
                }
                if (!fits(cast)) return false;
                d.emberSweep=std::move(cast);
                d.emberMolten=newMoltenCast(s);
                d.facing={side,0.f};
                d.moving=false;
                d.skillMotion=-1;
                d.animTime=0.f;
                d.skillCd[static_cast<size_t>(i)]=s.cooldown;
                setDragonAnim(AnimState::Attack,emberSweep::poseEnd);
                addText(s.name,d.pos-Vec2{0.f,78.f},sp.color|0xFF000000,15.f,.9f);
                return true;
            }
            if (s.demonRiftbolt) {
                const float range = skillRange(s);
                Enemy* target = nullptr;
                float nearest = range * range;
                for (Enemy& e : enemies_) {
                    if (!e.alive || e.hopping()) continue;
                    const Vec2 delta = e.pos - d.pos;
                    const float len2 = delta.x * delta.x + delta.y * delta.y;
                    if (len2 < nearest || (len2 == nearest && (!target || e.id < target->id))) {
                        target = &e;
                        nearest = len2;
                    }
                }
                if (sp.key != "demon" || !target || d.held || d.flying || d.dashTime > 0.f ||
                    (d.riftLash && !d.riftLash->hit) || skillRadius(s) <= 0.f) return false;
                SkillCast cast;
                cast.skill = i;
                cast.facingLeft = target->pos.x == d.pos.x ? d.facing.x < 0.f : target->pos.x < d.pos.x;
                cast.aim = {cast.facingLeft ? -1.f : 1.f, 0.f};
                cast.hitTime = demonRiftbolt::release;
                cast.lockTime = demonRiftbolt::duration;
                cast.riftbolt = RiftboltCast{target->id, d.pos + Vec2{cast.aim.x * 27.f * sizeScale_, -18.f * sizeScale_},
                    skillRadius(s), d.attack() * s.power};
                cast.riftbolt->source = cast.riftbolt->from;
                d.facing = cast.aim;
                d.moving = false;
                d.animTime = 0.f;
                d.skillCast = std::move(cast);
                break;
            }
            if (s.furnaceGate) {
                if (!s.ultimate || s.radius <= 0.f ||
                    d.furnaceGate || d.flying || d.dashTime > 0.f) return false;
                std::vector<const Enemy*> targets;
                for (const Enemy& e : enemies_)
                    if (e.alive && !e.hopping()) targets.push_back(&e);
                if (targets.empty()) return false;
                std::sort(targets.begin(), targets.end(), [&](const Enemy* a, const Enemy* b) {
                    const Vec2 va = a->pos - d.pos, vb = b->pos - d.pos;
                    const float da = va.x * va.x + va.y * va.y, db = vb.x * vb.x + vb.y * vb.y;
                    return da == db ? a->id < b->id : da < db;
                });
                FurnaceGateCast gate{{}, furnaceGate::artScale, s.radius, d.attack() * s.power, d.facing.x < 0.f};
                const int count = furnaceGate::pillarCount(d.level, s.unlockLevel);
                gate.pillars.reserve(static_cast<size_t>(count));
                for (int j = 0; j < count; ++j) {
                    const Enemy& target = *targets[static_cast<size_t>(j) % targets.size()];
                    gate.pillars.push_back({target.id, furnaceFoot(target)});
                }
                d.furnaceGate = std::move(gate);
                break;
            }
            if (s.carpetBombardment) {
                if (d.carpetCast || d.breath || d.skillCast || d.steelAttack) return false;
                const float direction = d.facing.x < 0.f ? -1.f : 1.f;
                if (aiChoice && std::none_of(enemies_.begin(), enemies_.end(), [&](const Enemy& enemy) {
                    return enemy.alive && !enemy.hopping() && (enemy.pos.x - d.pos.x) * direction >= 0.f &&
                           distance(enemy.pos, d.pos) <= s.range;
                })) return false;
                d.carpetCast = CarpetCast{i, direction, 0.f, 0, newMoltenCast(s)};
                d.dashTime = 0.f;
                d.facing = {direction, 0.f};
                d.flying = true;
                d.animHold = 0.f;
                d.skillMotion = -1;
                setDragonAnim(AnimState::Fly, 0.f);
                d.skillCd[i] = s.cooldown;
                return true;
            }
            if (s.heatBladeStorm) {
                if (d.heatBladeStorm || (aiChoice && !nearestEnemy(d.pos, s.range))) return false;
                d.heatBladeStorm = HeatBladeStorm{i, 1, 0, 0.f, newMoltenCast(s)};
                d.skillCd[static_cast<size_t>(i)] = s.cooldown;
                return true;
            }
            if (s.demonBackdraft) {
                if (d.breath) return false;
                const float length = skillRange(s);
                const float radius = skillRadius(s);
                const auto& pose = sp.anims[static_cast<int>(AnimState::Attack)];
                const float bodyHeight = cfg::kDragonRadius * 3.f * sizeScale_ * pose.renderScale;
                bool left = d.facing.x < 0.f;
                const Enemy* target = nullptr;
                if (aiChoice) {
                    target = nearestEnemy(d.pos, length + radius + bodyHeight * .45f);
                    if (!target) return false;
                    left = target->pos.x < d.pos.x;
                }
                const Vec2 mouth = backdraft::mouth(d.pos, left, bodyHeight, cfg::kDragonRadius);
                if (!aiChoice) {
                    const float sign = left ? -1.f : 1.f;
                    float best = length + radius;
                    for (const auto& candidate : enemies_) {
                        if (!candidate.alive || candidate.hopping() ||
                            (candidate.pos.x - mouth.x) * sign <= 0.f) continue;
                        const float reach = distance(mouth, candidate.pos) - scaledBody(candidate.radius, sizeScale_);
                        if (reach < best) { best = reach; target = &candidate; }
                    }
                }
                const float footDelta = target ?
                    target->pos.y + scaledBody(target->radius, sizeScale_) - (d.pos.y + cfg::kDragonRadius) : 0.f;
                const Vec2 direction = backdraft::direction(left, target ? target->pos - mouth : Vec2{},
                                                           footDelta, sizeScale_);
                if (aiChoice && std::none_of(enemies_.begin(), enemies_.end(), [&](const Enemy& enemy) {
                        return enemy.alive && !enemy.hopping() && backdraft::hits(enemy.pos, d.pos, mouth,
                            direction, length, radius, scaledBody(enemy.radius, sizeScale_),
                            cfg::kDragonRadius * breathHit::bodyRadiusRatio * sizeScale_);
                    })) return false;
                d.breath = BreathCast{i, mouth, direction, 0.f, length, radius,
                                      d.attack() * s.power, backdraft::end, false, left, true, 0, {}, {}};
                d.breath->demonBackdraft = true;
                d.facing = {left ? -1.f : 1.f, 0.f};
                d.dashTime = 0.f;
                d.moving = false;
                break;
            }
            Enemy* t = nearestEnemy(d.pos, s.spectralCleave ? skillRange(s) : s.range + 80.f);
            if (aiChoice && !t) return false;
            Vec2 dir = t ? (t->pos - d.pos).normalized() : facingDir;
            if (s.usesTimedHit()) {
                // 2026-11-18: 피해는 hit_frame 에, 효과는 fx_frame 에 낸다(advanceSkillCast).
                if (dir.length() < 0.01f) dir = facingDir;
                dir = dir.normalized();
                const float fps = std::max(1.f, s.motionAnim.fps);
                SkillCast c;
                c.skill = i;
                c.aim = dir;
                c.hitTime = static_cast<float>(s.hitFrame - 1) / fps;
                c.fxTime = static_cast<float>((s.fxFrame > 0 ? s.fxFrame : s.hitFrame) - 1) / fps;
                c.lockTime = std::max(c.hitTime, c.fxTime) + cfg::kSkillCastRecover;
                c.facingLeft = std::fabs(dir.x) > 0.01f ? dir.x < 0.f : d.facing.x < 0.f;
                if (s.spectralCleave)
                    c.lockTime = static_cast<float>(s.motionFrames) / fps;
                d.facing = {c.facingLeft ? -1.f : 1.f, 0.f};
                d.dashTime = 0.f;
                d.moving = false;
                d.skillCast = c;
                break;
            }
            if (!s.layeredBreath.empty()) {
                if (d.breath) return false;
                // A target already pressed against the torso gets hit without steering the stream.
                const float bodyRadius = cfg::kDragonRadius * breathHit::bodyRadiusRatio * sizeScale_;
                if ((sp.key == "shadow" || sp.key == "revenant" || s.usesFurnaceBreath()) &&
                    t && distance(t->pos, d.pos) <= bodyRadius + scaledBody(t->radius, sizeScale_)) {
                    float best = s.range + 80.f;
                    dir = facingDir;
                    for (const Enemy& candidate : enemies_) {
                        if (!candidate.alive || candidate.hopping() ||
                            (candidate.pos.x-d.pos.x)*facingDir.x <= 0.f) continue;
                        const float reach = scaledBody(candidate.radius, sizeScale_);
                        const float dist = distance(candidate.pos, d.pos);
                        if (dist > bodyRadius + reach && dist-reach < best) {
                            best = dist-reach;
                            dir = candidate.pos-d.pos;
                        }
                    }
                }
                if (dir.length() < 0.01f) dir = facingDir;
                dir = dir.normalized();
                d.breath = BreathCast{i, d.pos, dir, 0.f, s.range, skillRadius(s),
                                      d.attack() * s.power, s.breathInputLock, false, false,
                                      s.sustainedBreath, 0, {}, newMoltenCast(s)};
                if (s.sustainedBreath && !s.usesFurnaceBreath()) d.breath->inputLock = std::max(d.breath->inputLock, d.breath->length());
                d.breath->facingLeft = std::fabs(dir.x) > 0.01f ? dir.x < 0.f : d.facing.x < 0.f;
                if (!s.breathDeferHit && !s.sustainedBreath) {
                    d.breath->hit = true;
                    hitBreathTick(*d.breath, s);
                }
                if (s.usesFurnaceBreath() && std::fabs(dir.x) > 0.01f)
                    d.facing = {dir.x < 0.f ? -1.f : 1.f, 0.f};
                if (!s.usesUmbralBreath() && !s.usesFurnaceBreath()) {
                    if (std::fabs(dir.x) > 0.01f) d.facing = {dir.x < 0.f ? -1.f : 1.f, 0.f};
                    d.dashTime = 0.f;
                    d.moving = false;
                }
                break;
            }
            Vec2 end = d.pos + dir * s.range;
            hitLine(d.pos, end, skillRadius(s), d.attack() * s.power, s.detonatesCurse);
            addSkillFx(s, FxType::LineBlast, d.pos, end, skillRadius(s), 0.45f, sp.color);
            break;
        }
        case SkillKind::Dash: {
            if (s.usesShadowEcho()) {
                if (sp.key != "shadow" || !d.alive || d.held || d.flying || d.dashTime > 0.f) return false;
                const Enemy* t = nearestEnemy(d.pos, s.range + skillRadius(s));
                if (aiChoice && (!t || distance(d.pos,t->pos) > s.range + skillRadius(s))) return false;
                Vec2 aim = moveInput.length() > .01f ? moveInput.normalized()
                                                       : (t ? (t->pos-d.pos).normalized() : facingDir.normalized());
                if (aim.length() <= .01f) aim={1.f,0.f};
                const Vec2 end = clampDragonPosition(d.pos+aim*s.range);
                if (distance(d.pos,end) < 8.f) return false;
                SkillCast cast;
                cast.skill=i; cast.aim=aim; cast.facingLeft=aim.x < 0.f;
                cast.hitTime=shadowEcho::hit; cast.lockTime=shadowEcho::duration;
                cast.shadowEcho=shadowEcho::Trail{d.pos,end,skillRadius(s),d.attack()*s.power};
                d.skillCast=cast;
                d.animTime=0.f;
                d.facing={cast.facingLeft?-1.f:1.f,0.f};
                d.moving=false;
                break;
            }
            Enemy* t = nearestEnemy(d.pos, s.range + 150.f);
            if (aiChoice && !t) return false;
            Vec2 dir = t ? (t->pos - d.pos).normalized() : facingDir;
            if (dir.length() < 0.01f) dir = facingDir;
            Vec2 end = bounds_.clampPoint(d.pos + dir * s.range, cfg::kDragonRadius);
            for (Enemy& e : enemies_) {
                if (!e.alive) continue;
                if (distancePointSegment(e.pos, d.pos, end) <= skillRadius(s) + scaledBody(e.radius, sizeScale_)) damageEnemy(e, d.attack() * s.power);
            }
            addSkillFx(s, FxType::Dash, d.pos, end, cfg::kDragonRadius, 0.35f, sp.color);
            const float dashDur = 0.2f;
            d.dashTime = dashDur;
            d.dashVel = (end - d.pos) * (1.f / dashDur);
            d.invuln = std::max(d.invuln, 0.3f);
            break;
        }
        case SkillKind::Heal: {
            if (aiChoice && d.hp > d.stats.maxHp * 0.55f) return false;
            float amount = d.stats.maxHp * s.power;
            d.hp = std::min(d.stats.maxHp, d.hp + amount);
            addSkillFx(s, FxType::Heal, d.pos, d.pos, 60.f, 0.7f, kColorHeal);
            addText("+" + intText(amount), d.pos - Vec2{0.f, 50.f}, kColorHeal, 18.f);
            break;
        }
        case SkillKind::Shield: {
            if (aiChoice) {
                bool threat = !zones_.empty() || nearestEnemy(d.pos, 220.f) != nullptr;
                if (!threat) return false;
            }
            d.shieldTime = s.duration;
            d.shieldPct = s.power;
            addSkillFx(s, FxType::Shield, d.pos, d.pos, 56.f, 0.5f, sp.color);
            break;
        }
        case SkillKind::Haste: {
            if (aiChoice && !nearestEnemy(d.pos, 350.f)) return false;
            d.hasteTime = s.duration;
            d.hasteSpeed = s.power;
            d.hasteDodge = s.extra;
            addSkillFx(s, FxType::Dash, d.pos, d.pos, 50.f, 0.4f, sp.color);
            break;
        }
        case SkillKind::Zone: {
            if (s.demonTwinShear) {
                if (sp.key != "demon" || d.held || d.flying || d.dashTime > 0.f ||
                    (d.riftLash && !d.riftLash->hit) || s.range <= 0.f || skillRadius(s) <= 0.f) return false;
                const Enemy* enemy = nullptr;
                float nearest = skillRange(s);
                for (const Enemy& e : enemies_) {
                    if (!e.alive || e.hopping()) continue;
                    const float dist = distance(e.pos, d.pos);
                    if (dist > nearest || (enemy && dist == nearest && e.id > enemy->id)) continue;
                    nearest = dist;
                    enemy = &e;
                }
                if (!enemy) return false;
                const bool left = enemy->pos.x == d.pos.x ? d.facing.x < 0.f : enemy->pos.x < d.pos.x;
                d.facing = {left ? -1.f : 1.f, 0.f};
                twinShears_.push_back({furnaceFoot(*enemy), skillRadius(s), d.attack() * s.power,
                    0.f, left, {}, d.pos, i, false, swappedAlly_ < 0 || onDefenseMap(), {}});
                twinShears_.back().defenseOwner=swappedAlly_;
                break;
            }
            if (s.demonSkyRift) {
                if (sp.key != "demon" || d.held || d.flying || d.dashTime > 0.f ||
                    (d.riftLash && !d.riftLash->hit) || skillRadius(s) <= 0.f ||
                    s.range <= 0.f || s.duration <= demonSkyRift::firstPulse + demonSkyRift::closeTime) return false;
                const Vec2 front = bounds_.clampPoint(Vec2{d.pos.x, d.pos.y + cfg::kDragonRadius} +
                    facingDir.normalized() * (demonSkyRift::frontDistance * sizeScale_), 0.f);
                if (aiChoice && std::none_of(enemies_.begin(), enemies_.end(), [&](const Enemy& enemy) {
                    return enemy.alive && !enemy.hopping() &&
                           distance(furnaceFoot(enemy), front) <= s.range * sizeScale_;
                })) return false;
                skyRifts_.push_back({front, skillRadius(s), s.range * sizeScale_, d.attack() * s.power,
                    sizeScale_, 0.f, s.duration, demonSkyRift::firstPulse, 0, d.pos, facingDir.x < 0.f});
                if (swappedAlly_ < 0 || onDefenseMap()) skyRifts_.back().abyssSkill = i;
                skyRifts_.back().defenseOwner=swappedAlly_;
                break;
            }
            Enemy* t = nearestEnemy(d.pos, skillRange(s));
            if (s.demonBloodseal) {
                if (sp.key != "demon" || !t || d.held || d.flying || d.dashTime > 0.f ||
                    (d.riftLash && !d.riftLash->hit) || skillRadius(s) <= 0.f) return false;
                DotZone z;
                z.defenseDamageOwner=defenseDamageOwner();
                z.pos = furnaceFoot(*t);
                z.radius = skillRadius(s);
                z.duration = z.remaining = demonBloodseal::duration;
                z.bloodseal = BloodsealZone{d.attack() * s.power, 0, {},
                    d.pos + Vec2{0.f, cfg::kDragonRadius}};
                if (swappedAlly_ < 0 || onDefenseMap()) z.bloodseal->abyssSkill = i;
                z.bloodseal->defenseOwner=swappedAlly_;
                dots_.push_back(std::move(z));
                if (t->pos.x != d.pos.x) d.facing = {t->pos.x < d.pos.x ? -1.f : 1.f, 0.f};
                d.animTime = 0.f;
                break;
            }
            if (s.demonBlackwind) {
                if (sp.key != "demon" || !t || d.held || d.flying || d.dashTime > 0.f ||
                    (d.riftLash && !d.riftLash->hit) || skillRadius(s) <= 0.f) return false;
                SkillCast cast;
                cast.skill = i;
                cast.blackwind = BlackwindCast{furnaceFoot(*t), skillRadius(s), d.attack() * s.power, {}};
                cast.facingLeft = t->pos.x == d.pos.x ? d.facing.x < 0.f : t->pos.x < d.pos.x;
                cast.aim = {cast.facingLeft ? -1.f : 1.f, 0.f};
                cast.hitTime = demonBlackwind::hitTime;
                cast.lockTime = demonBlackwind::duration;
                d.facing = cast.aim;
                d.moving = false;
                d.animTime = 0.f;
                d.skillCast = std::move(cast);
                break;
            }
            if (s.soulfire) {
                if ((aiChoice && !t) || d.dashTime > 0.f) return false;
                SkillCast cast;
                cast.skill = i;
                cast.soulfireCastId = nextSoulfireCastId_++;
                cast.facingLeft = d.facing.x < 0.f;
                cast.fxTime = s.soulfireTakeoff;
                cast.lockTime = cast.fxTime + kSoulfireBreathDuration + s.soulfireLanding;
                d.skillCast = cast;
                d.facing = {cast.facingLeft ? -1.f : 1.f, 0.f};
                d.moving = false;
                d.animTime = 0.f;
                break;
            }
            if (!t) {
                if (!aiChoice) addText("대상 없음", d.pos - Vec2{0.f, 60.f}, 0xFFCCCCCC, 14.f, 0.6f);
                return false;
            }
            DotZone z;
            z.defenseDamageOwner=defenseDamageOwner();
            z.pos = t->pos;
            z.radius = skillRadius(s);
            z.dps = d.attack() * s.power;
            z.remaining = s.duration;
            z.duration = s.duration;
            z.appliesCurse = sp.key == "revenant" && s.appliesCurse;
            if (s.fxZoneSpriteOnly && !s.fx.empty()) z.spriteSkill = i;
            if(sp.key=="shadow" && s.motion=="smoke_trap") z.shadowSmoke=true;
            dots_.push_back(z);
            // 2026-11-17: 장판에도 효과 그림을 쓸 수 있게 했다(implementation-notes 의
            // "필요하면 장판 수명 전체를 덮는 Fx 를 하나 띄운다" 안 그대로).
            // **fx= 를 적은 스킬만** Fx 를 띄운다 — 안 적은 장판은 전과 똑같이 dots_ 로만 그려진다.
            // 길이는 fx_windup+fx_hold+fx_tail 로 정해지므로 dragon.txt 에서 duration 과 맞춘다.
            // 안 맞추면 잔류가 장판이 사라진 뒤에 남는다(그게 예전에 미뤘던 이유다).
            if (!s.fx.empty() && z.spriteSkill < 0)
                addSkillFx(s, FxType::Ring, z.pos, z.pos, z.radius, s.duration, sp.color);
            break;
        }
        case SkillKind::Procession:  // 위의 Procession 분기에서 처리한다.
        case SkillKind::PassiveStat:
        case SkillKind::PassiveOnKill:
            // 패시브는 발동하는 스킬이 아니다. skillUnlocked에서 이미 걸러지지만,
            // 새 패시브 종류를 더했을 때 조용히 액티브처럼 동작하지 않도록 여기서도 막는다.
            return false;
    }
    d.skillCd[static_cast<size_t>(i)] = s.cooldown;
    // v1.4: 스킬 전용 본체 모션이 있으면 그것으로 재생한다. 없으면 예전처럼 공용 attack.
    float hold = cfg::kAnimAttackHold;
    if (!s.motion.empty()) {
        d.skillMotion = i;
        // 1회 재생이 끝날 만큼 유지한다(프레임 수는 그리는 쪽이 알고 있으므로 넉넉히 잡는다).
        hold = std::max(hold, cfg::kSkillMotionHold);
        // 2026-11-18: 프레임 수를 적었으면 모션이 끝날 때까지 자세를 유지한다.
        if (s.motionFrames > 0) hold = std::max(hold, static_cast<float>(s.motionFrames) / std::max(1.f, s.motionAnim.fps));
    } else {
        d.skillMotion = -1;
    }
    if (d.breath && d.breath->skill == i && !s.usesUmbralBreath()) hold = std::max(hold, d.breath->length());
    if (s.usesShadowEcho() && d.skillCast) hold = shadowEcho::duration;
    if ((s.soulfire || s.spectralCleave || s.boneShot || s.demonBlackwind || s.demonRiftbolt || s.steelShatterburst || s.steelWingGust) && d.skillCast) hold = d.skillCast->lockTime;
    if (!s.usesFurnaceBreath()) setDragonAnim(AnimState::Attack, hold);
    addText(s.name, d.pos - Vec2{0.f, 78.f}, sp.color | 0xFF000000, 15.f, 0.9f);
    return true;
}

MoltenCastRef World::newMoltenCast(const SkillDef& skill) {
    if (skill.ultimate || !speciesDef(dragon_.species).moltenDeposit || !dragon_.alive) return {};
    if (dragon_.moltenOwner == 0) dragon_.moltenOwner = nextMoltenOwner_++;
    return std::make_shared<MoltenCast>(MoltenCast{dragon_.moltenOwner, dragon_.attack() * kMoltenDamage, {}});
}

void World::addMoltenPool(const MoltenCastRef& cast, const Enemy& target) {
    if (!cast || std::find(cast->hitIds.begin(), cast->hitIds.end(), target.id) != cast->hitIds.end()) return;
    DragonActor* actor = dragon_.moltenOwner == cast->owner ? &dragon_ : nullptr;
    if (!actor) for (auto& member : party_) {
        if (member.actor.moltenOwner != cast->owner) continue;
        actor = &member.actor;
        break;
    }
    if (!actor || !actor->alive) return;
    cast->hitIds.push_back(target.id);
    auto& pools = actor->moltenPools;
    const int active = static_cast<int>(std::count_if(pools.begin(), pools.end(), [](const MoltenPool& p) {
        return !p.cooling && p.age < kMoltenLifetime;
    }));
    if (active >= kMoltenMaxActive) {
        const auto oldest = std::find_if(pools.begin(), pools.end(), [](const MoltenPool& p) {
            return !p.cooling && p.age < kMoltenLifetime;
        });
        oldest->cooling = true;
    }
    // 빠르게 시전해도 식는 그림은 드래곤당 최대 네 개까지만 남긴다.
    if (pools.size() >= static_cast<size_t>(kMoltenMaxActive * 2)) {
        const auto cooling = std::find_if(pools.begin(), pools.end(), [](const MoltenPool& p) {
            return p.cooling || p.age >= kMoltenLifetime;
        });
        if (cooling != pools.end()) pools.erase(cooling);
    }
    const float footY = std::min(target.pos.y + target.radius, bounds_.bottom());
    const int pattern = actor->nextMoltenPattern;
    actor->nextMoltenPattern = (pattern + 1) % 1024;
    pools.push_back({{target.pos.x, footY}, 51.f * sizeScale_, 24.f * sizeScale_,
                     cast->damage, 0.0, kMoltenFade, false, pattern});
}

World::MoltenContact World::moltenContact(const Enemy& e, float after) const {
    MoltenContact contact;
    if (e.hopping()) return contact;
    const Vec2 foot{e.pos.x, std::min(e.pos.y + e.radius, bounds_.bottom())};
    const auto inspect = [&](const DragonActor& actor, int owner) {
        if (!actor.alive) return;
        for (const MoltenPool& pool : actor.moltenPools) {
            if (pool.cooling || pool.age >= kMoltenLifetime) continue;
            const float x = (foot.x - pool.foot.x) / pool.rx;
            const float y = (foot.y - pool.foot.y) / pool.ry;
            if (x * x + y * y > 1.f) continue;
            const auto remaining = static_cast<float>(kMoltenLifetime - pool.age);
            contact.activeTime = std::max(contact.activeTime, remaining);
            if (remaining + 1e-5f >= after && pool.damage > contact.damage) {
                contact.owner = owner;
                contact.damage = pool.damage;
            }
        }
    };
    inspect(dragon_, -1);
    for (int i = 0; i < static_cast<int>(party_.size()); ++i) inspect(party_[static_cast<size_t>(i)].actor, i);
    return contact;
}

float World::moltenStatusRemaining(const Enemy& enemy) const {
    if (!enemy.alive) return 0.f;
    return moltenContact(enemy).activeTime > 0.f ? kMoltenLinger : static_cast<float>(enemy.moltenLinger);
}

void World::advanceMoltenDeposit(float dt) {
    for (Enemy& enemy : enemies_) {
        if (!enemy.alive) continue;
        const MoltenContact contact = moltenContact(enemy);
        const double direct = std::min(dt, contact.activeTime);
        if (contact.activeTime > 0.f) {
            const MoltenContact lastSource = moltenContact(enemy, static_cast<float>(direct));
            enemy.moltenLastDamage = lastSource.damage;
            enemy.moltenLastOwner = lastSource.owner < 0 ? dragon_.moltenOwner :
                party_[static_cast<size_t>(lastSource.owner)].actor.moltenOwner;
            enemy.moltenLinger = kMoltenLinger;
        }
        const double lingering = std::min(enemy.moltenLinger, static_cast<double>(dt) - direct);
        enemy.moltenLinger -= lingering;
        if (enemy.moltenLinger < 1e-6) enemy.moltenLinger = 0.0;
        const double active = direct + lingering;
        if (active <= 0.0) {
            enemy.moltenExposure = 0.0;
            continue;
        }
        float tickAt = static_cast<float>(1.0 - enemy.moltenExposure);
        enemy.moltenExposure += active;
        while (enemy.moltenExposure + 1e-5 >= 1.0 && enemy.alive) {
            enemy.moltenExposure = std::max(0.0, enemy.moltenExposure - 1.0);
            MoltenContact hitSource;
            if (direct > 0.0 && tickAt <= direct + 1e-5) {
                hitSource = moltenContact(enemy, tickAt);
            } else {
                hitSource.damage = enemy.moltenLastDamage;
                for (int i = 0; i < static_cast<int>(party_.size()); ++i) {
                    if (party_[static_cast<size_t>(i)].actor.moltenOwner != enemy.moltenLastOwner) continue;
                    hitSource.owner = i;
                    break;
                }
            }
            tickAt += 1.f;
            const float flash = enemy.hitFlash;
            if (hitSource.owner >= 0) swapAlly(hitSource.owner);
            damageEnemy(enemy, hitSource.damage);
            if (hitSource.owner >= 0) swapAlly(hitSource.owner);
            enemy.hitFlash = flash;
            const Vec2 foot{enemy.pos.x, std::min(enemy.pos.y + enemy.radius, bounds_.bottom())};
            addFx(FxType::Hit, foot, foot, enemy.radius, .27f, 0xFFFFA04B);
            Fx& hit = fx_.back();
            hit.key = "molten_tick";
            hit.t = -dt;  // updateFx에서 이번 프레임 시간이 한 번 더해진다.
        }
        if (enemy.moltenLinger == 0.0) enemy.moltenExposure = 0.0;
    }
    const auto agePools = [dt](DragonActor& actor) {
        for (MoltenPool& pool : actor.moltenPools) {
            if (pool.cooling) pool.coolingFor -= dt;
            else pool.age += dt;
        }
        auto& pools = actor.moltenPools;
        pools.erase(std::remove_if(pools.begin(), pools.end(), [](const MoltenPool& p) {
            return p.cooling ? p.coolingFor <= 0.f : p.age >= kMoltenLifetime + kMoltenFade;
        }), pools.end());
    };
    agePools(dragon_);
    for (auto& member : party_) agePools(member.actor);
}

void World::clearMoltenDeposit() {
    dragon_.moltenPools.clear();
    dragon_.overheatMolten.reset();
    for (auto& member : party_) {
        member.actor.moltenPools.clear();
        member.actor.overheatMolten.reset();
    }
    for (Enemy& enemy : enemies_) {
        enemy.moltenExposure = 0.0;
        enemy.moltenLinger = 0.0;
        enemy.moltenLastDamage = 0.f;
        enemy.moltenLastOwner = 0;
    }
    fx_.erase(std::remove_if(fx_.begin(), fx_.end(), [](const Fx& fx) { return fx.key == "molten_tick"; }), fx_.end());
}

void World::advanceEmberSweep(float dt) {
    auto& caster=dragon_;
    if (!(dt>0.f) || !caster.alive || !caster.emberSweep) return;
    auto& c=*caster.emberSweep;
    const float previous=c.elapsed;
    c.elapsed+=dt;
    if (previous<emberSweep::poseEnd && c.elapsed>=emberSweep::poseEnd) endEmberPose(caster);
    const float from=std::max(previous,emberSweep::begin), to=std::min(c.elapsed,emberSweep::end);
    if (to>from) {
        for (auto& e : enemies_) {
            if (!e.alive || e.hopping() ||
                std::find(c.rayHits.begin(),c.rayHits.end(),e.id)!=c.rayHits.end()) continue;
            if (!emberSweep::inRay(e.pos,c.mouth,c.endpoint(from),c.endpoint(to),
                                  scaledBody(e.radius,sizeScale_)+2.f*c.scale)) continue;
            c.rayHits.push_back(e.id);
            damageEnemy(e,c.rayDamage,true,false,caster.emberMolten);
        }
    }
    while (c.blasted<static_cast<int>(emberSweep::spots.size()) &&
           c.elapsed+1e-6f>=emberSweep::blastTime(c.blasted)) {
        const int i=c.blasted++;
        const auto foot=c.point(i);
        for (auto& e : enemies_) {
            if (!e.alive || e.hopping() ||
                !emberSweep::inBlast(e.pos,foot,c.radius*emberSweep::variation[i],
                                    scaledBody(e.radius,sizeScale_))) continue;
            damageEnemy(e,c.burstDamage,true,false,caster.emberMolten);
        }
    }
    if (c.elapsed>=emberSweep::life) {
        clearEmberSweep(caster);
    }
}

void World::resolveFurnaceGate(float dt) {
    auto& active = dragon_.furnaceGate;
    if (!active) return;
    if (!dragon_.alive) {
        active.reset();
        return;
    }
    auto& cast = *active;
    // 적이 이번 틱에 이동·밀려난 위치를 반영한 다음, 피해를 주기 전에 모든 앵커를 갱신한다.
    const auto follow = [&](FurnaceGatePillar& pillar) {
        if (pillar.ignited) return;
        const Enemy* target = findEnemy(pillar.targetId);
        if (!target || target->hopping()) {
            // 표적이 먼저 죽으면 마지막 위치에서 가장 가까운 타격 가능 적을 찾는다.
            float best = std::numeric_limits<float>::infinity();
            target = nullptr;
            for (const Enemy& enemy : enemies_) {
                if (!enemy.alive || enemy.hopping()) continue;
                const Vec2 delta = furnaceFoot(enemy) - pillar.foot;
                const float dist = delta.x * delta.x + delta.y * delta.y;
                if (dist < best || (dist == best && target && enemy.id < target->id)) {
                    best = dist;
                    target = &enemy;
                }
            }
            pillar.targetId = target ? target->id : 0;
        }
        if (target) pillar.foot = furnaceFoot(*target);
    };
    for (auto& pillar : cast.pillars) follow(pillar);
    bool resolvedPhase = false;
    for (int phase = 0; phase < furnaceGate::variants; ++phase) {
        if (cast.elapsed + 1e-6f < furnaceGate::seconds(furnaceGate::ignitionFrame(phase))) break;
        const size_t first = static_cast<size_t>(phase);
        if (first >= cast.pillars.size() || cast.pillars[first].ignited) continue;
        // 긴 프레임에서 여러 파동이 동시에 도착해도 앞 파동이 죽인 표적을 다시 배정한다.
        if (resolvedPhase)
            for (size_t i = first; i < cast.pillars.size(); i += furnaceGate::variants) follow(cast.pillars[i]);
        for (size_t i = first; i < cast.pillars.size(); i += furnaceGate::variants) cast.pillars[i].ignited = true;
        for (Enemy& e : enemies_) {
            if (!e.alive || e.hopping()) continue;
            const float before = e.hp;
            int hits = 0;
            for (size_t i = first; i < cast.pillars.size() && e.alive; i += furnaceGate::variants) {
                const auto& pillar = cast.pillars[i];
                if (e.id != pillar.targetId && !inFurnacePillar(e, pillar.foot, cast.radius, cast.scale, sizeScale_))
                    continue;
                damageEnemy(e, cast.damage, false);
                ++hits;
            }
            if (hits > 0) {
                const float age = std::max(0.f, cast.elapsed - furnaceGate::seconds(furnaceGate::ignitionFrame(phase)));
                const float fxLength = furnaceGate::seconds(furnaceGate::hitFxFrames);
                if (age < fxLength) {
                    // 한 파동에서 같은 적이 여러 번 맞아도 그림은 한 번만 만든다.
                    addFx(FxType::Hit, e.pos, e.pos, e.radius, fxLength, 0xFFFFD17C);
                    Fx& impact = fx_.back();
                    impact.key = furnaceGate::hitFxKey;
                    impact.gateShadow = FurnaceGateShadow{e.kind, e.facing};
                    impact.scale = static_cast<float>(std::min(hits, 4));
                    impact.t = age - dt;  // 프레임 끝의 FX 시계가 이번 dt를 한 번만 더한다.
                }
                const std::string total = intText(before - e.hp);
                addText(hits > 1 ? total + " x" + std::to_string(hits) : total,
                        e.pos - Vec2{0.f, e.radius + 14.f + 13.f * phase}, kColorDamageToEnemy, 16.f, 0.8f);
            }
        }
        resolvedPhase = true;
    }
    if (cast.elapsed >= furnaceGate::seconds(furnaceGate::frameCount)) active.reset();
}

void World::cancelProcession() {
    DragonActor& d = dragon_;
    if (!d.procession) return;
    cancelUltimatePayment(d.procession->payment);
    d.procession.reset();
    d.animHold = 0.f;
    d.skillMotion = -1;
    if (d.alive && d.anim == AnimState::Attack) setDragonAnim(AnimState::Idle, 0.f);
}

const Enemy* World::chooseProcessionTarget(ProcessionCast& cast, Vec2 from) const {
    const Enemy* nearest[2]{nullptr, nullptr};
    float best[2]{0.f, 0.f};
    for (const Enemy& enemy : enemies_) {
        if (!enemy.alive) continue;
        const bool used = std::find(cast.claimedTargets.begin(), cast.claimedTargets.end(), enemy.id) !=
                          cast.claimedTargets.end();
        const float gap = distance(enemy.pos, from) - enemy.radius;
        if (!nearest[used] || gap < best[used]) {
            best[used] = gap;
            nearest[used] = &enemy;
        }
    }
    if (!nearest[0]) return nearest[1];
    cast.claimedTargets.push_back(nearest[0]->id);
    return nearest[0];
}

bool World::advanceProcessionWaves(ProcessionCast& cast, const SkillDef& skill, float dt) {
    for (ProcessionWave& wave : cast.waves) {
        if (wave.impacted || wave.age >= cast.flightLimit) {
            wave.age += dt;
            continue;
        }
        const float flight = std::min(dt, cast.flightLimit - wave.age);
        wave.age += dt;
        const Enemy* target = wave.targetId != 0 ? findEnemy(wave.targetId) : nullptr;
        if (!target) wave.targetId = 0;
        if (!target && wave.age >= wave.nextSearchAt) {
            target = chooseProcessionTarget(cast, wave.pos);
            wave.targetId = target ? target->id : 0;
            wave.nextSearchAt = target ? 0.f : wave.age + ProcessionCast::targetRetry;
        }
        if (!target) continue;

        const Vec2 toward = target->pos - wave.pos;
        const float distanceToTarget = toward.length();
        const float step = skill.processionSpeed * flight;
        if (std::fabs(toward.x) > 0.01f) wave.facingLeft = toward.x < 0.f;
        const float contact = target->radius * 0.6f;
        if (distanceToTarget > step + contact) {
            wave.pos += toward * (step / distanceToTarget);
            continue;
        }

        if (!cast.paid) {
            if (!commitUltimatePayment(cast.payment)) return false;
            cast.paid = true;
            dragon_.skillCd[static_cast<size_t>(cast.skill)] = skill.cooldown;
        }
        wave.pos = target->pos;
        wave.impacted = true;
        wave.age = std::max(0.f, dt - std::max(0.f, distanceToTarget - contact) / skill.processionSpeed);
        const float radius = skillRadius(skill);
        for (Enemy& enemy : enemies_)
            if (inSkillCircle(enemy, wave.pos, radius, sizeScale_))
                damageEnemy(enemy, dragon_.attack() * skill.power);
    }
    cast.waves.erase(std::remove_if(cast.waves.begin(), cast.waves.end(), [&](const ProcessionWave& wave) {
        if (wave.impacted) return wave.age >= ProcessionCast::aftermath;
        const float limit = wave.targetId == 0 ? skill.processionLifetime : cast.flightLimit;
        return wave.age >= limit;
    }), cast.waves.end());
    return true;
}

void World::advanceProcession(float dt) {
    DragonActor& d = dragon_;
    if (!d.procession) return;
    if (!d.alive || d.held) {
        cancelProcession();
        return;
    }
    ProcessionCast& cast = *d.procession;
    const SkillDef& skill = speciesDef(d.species).skills[static_cast<size_t>(cast.skill)];
    const float end = cast.elapsed + dt;
    float cursor = cast.elapsed;
    while (cast.launched < skill.processionShots) {
        const float launch = ProcessionCast::firstLaunch + cast.launched * skill.processionInterval;
        if (launch > end) break;
        if (!advanceProcessionWaves(cast, skill, std::max(0.f, launch - cursor))) {
            cancelProcession();
            return;
        }
        const Enemy* target = chooseProcessionTarget(cast, cast.launchOrigin);
        const bool left = target ? target->pos.x < cast.launchOrigin.x : cast.facingLeft;
        cast.waves.push_back({cast.launchOrigin, target ? target->id : 0, 0.f, left, false,
                              target ? 0.f : ProcessionCast::targetRetry});
        ++cast.launched;
        cursor = launch;
    }
    cast.elapsed = end;
    if (!advanceProcessionWaves(cast, skill, std::max(0.f, end - cursor)) ||
        (cast.launched == skill.processionShots && cast.waves.empty())) cancelProcession();
}

void World::hitLine(Vec2 start, Vec2 end, float radius, float damage, bool detonatesCurse, const MoltenCastRef& molten) {
    for (Enemy& e : enemies_) {
        if (e.alive && distancePointSegment(e.pos, start, end) <= radius + scaledBody(e.radius, sizeScale_))
            damageEnemy(e, damage, true, detonatesCurse, molten);
    }
}

static void applyBreathControl(Enemy& enemy, int dragonLevel, Vec2 aim, const RectF& bounds) {
    if (!enemy.alive || enemyDef(enemy.kind).role == EnemyRole::Boss) return;
    const int gap = enemy.level - dragonLevel;
    enemy.breathSlowLeft = BreathCast::tickInterval;
    enemy.breathMoveFactor = gap <= 0 ? 0.f : std::min(0.75f, 0.30f + 0.05f * gap);
    if (gap < 0 && !enemy.entering) {
        const float push = std::min(30.f, 12.f + 3.f * (-gap - 1));
        enemy.pos = bounds.clampPoint(enemy.pos + aim * push, enemy.radius);
    }
}

void World::hitBreathTick(BreathCast& cast, const SkillDef& skill) {
    const auto& dragon = dragon_;
    const auto& species = speciesDef(dragon.species);
    const bool demon = cast.demonBackdraft;
    const bool furnace = skill.usesFurnaceBreath();
    const bool umbral = species.key == "shadow" && skill.usesUmbralBreath();
    const bool revenant = species.key == "revenant" && skill.layeredBreath == "bonestorm";
    Vec2 origin = cast.origin;
    const bool mirror = species.flipAllowed && cast.facingLeft;
    const float attackBodyHeight = cfg::kDragonRadius * 3.f * sizeScale_ *
                                    species.anims[static_cast<int>(AnimState::Attack)].renderScale;
    if (revenant || umbral) {
        const Vec2 landmark = umbral ? breathHit::shadowMouth[cast.bodyFrame(skill)] : breathHit::revenantMouth;
        const float h = umbral ? cfg::kDragonRadius*3.f*sizeScale_*skill.motionAnim.renderScale : attackBodyHeight;
        origin = breathHit::mouthPosition(dragon.pos, landmark, mirror, h, cfg::kDragonRadius);
    }
    const auto* silhouette = (furnace || revenant) ? &breathHit::bonestorm : umbral ? &breathHit::umbral : nullptr;
    const float atlasScale = breathHit::layeredScale(umbral, cast.range,
        furnace ? cfg::kDragonRadius * 3.f * sizeScale_ * breathHit::furnaceFxReferenceScale : attackBodyHeight);
    const Vec2 end = origin + cast.aim * cast.range;
    const float bodyRadius = cfg::kDragonRadius * breathHit::bodyRadiusRatio * sizeScale_;
    const float damage = cast.damage / (cast.sustained ? BreathCast::sustainedTicks : 1);
    // The mouth and torso share one damage pass. Splits spawned by damage are queued for later.
    for (Enemy& enemy : enemies_) {
        if (!enemy.alive || enemy.hopping()) continue;
        const float reach = scaledBody(enemy.radius, sizeScale_);
        const Vec2 offset = enemy.pos - origin;
        if (!breathHit::bodyOverlaps(enemy.pos, dragon.pos, origin, reach, bodyRadius)) {
            const bool inside = demon ? backdraft::intersects(offset, cast.aim, cast.range, cast.radius, reach) :
                silhouette ? breathHit::intersects(offset, cast.aim, *silhouette, atlasScale, atlasScale, reach, mirror) :
                (offset.x * cast.aim.x + offset.y * cast.aim.y >= 0.f &&
                 distancePointSegment(enemy.pos, origin, end) <= cast.radius + reach);
            if (!inside) continue;
        }
        const bool detonate = skill.detonatesCurse && (!cast.sustained ||
            std::find(cast.curseChecked.begin(), cast.curseChecked.end(), enemy.id) == cast.curseChecked.end());
        if (detonate && cast.sustained) cast.curseChecked.push_back(enemy.id);
        if (!damageEnemy(enemy, damage, true, detonate, cast.molten)) continue;
        if (demon) recordAbyssSkillHit(cast.skill, cast.backdraftAbyssCredited);
        applyBreathControl(enemy, dragon.level, cast.aim, bounds_);
    }
}

void World::advanceBreath(float dt, bool combatEnded) {
    DragonActor& d = dragon_;
    if (!d.breath) return;
    if (!d.alive || d.held || (combatEnded && (!d.breath->hit || d.breath->sustained))) {
        if (d.breath->inputLock > 0.f) d.animHold = 0.f;
        d.breath.reset();
        return;
    }
    BreathCast& cast = *d.breath;
    const SkillDef& skill = speciesDef(d.species).skills[static_cast<size_t>(cast.skill)];
    if (skill.usesFurnaceBreath()) {
        const AnimDef& anim = speciesDef(d.species).anims[static_cast<int>(d.anim)];
        const int frame = static_cast<int>(std::max(0.f, d.animTime) * anim.fps);
        const Vec2 anchor = furnaceBreathMouth(d.anim, frame);
        const float sign = d.facing.x < 0.f ? -1.f : 1.f;
        const float height = cfg::kDragonRadius * 3.f * sizeScale_ * anim.renderScale;
        cast.facingLeft = sign < 0.f;
        cast.aim.x = sign * std::fabs(cast.aim.x);
        cast.origin = breathHit::mouthPosition(d.pos, anchor, cast.facingLeft, height, cfg::kDragonRadius);
    }
    cast.elapsed += dt;
    constexpr float epsilon = 1e-6f;
    if (cast.demonBackdraft) {
        while (cast.ticksApplied < backdraft::ticks &&
               cast.elapsed + epsilon >= backdraft::firstHit + cast.ticksApplied * backdraft::interval) {
            ++cast.ticksApplied;
            cast.hit = true;
            hitBreathTick(cast, skill);
        }
    } else if (cast.sustained) {
        while (cast.ticksApplied < BreathCast::sustainedTicks &&
               cast.elapsed + epsilon >= BreathCast::impactTime + cast.ticksApplied * BreathCast::tickInterval) {
            ++cast.ticksApplied;
            hitBreathTick(cast, skill);
        }
    } else if (!cast.hit && cast.elapsed + epsilon >= BreathCast::impactTime) {
        cast.hit = true;
        hitBreathTick(cast, skill);
    }
    if (cast.elapsed + epsilon >= cast.length()) {
        const bool animateClosing = !cast.demonBackdraft && !skill.usesUmbralBreath() && !skill.usesFurnaceBreath();
        d.breath.reset();
        if (animateClosing && d.anim == AnimState::Attack) {
            const float fps = speciesDef(d.species).anims[static_cast<int>(AnimState::Attack)].fps;
            d.animTime = (BreathCast::openMouthFrame + 1) / std::max(1.f, fps);
            d.animHold = std::max(d.animHold, 4.f / std::max(1.f, fps));
        }
    }
}

// 2026-11-18: 타격 프레임 스킬 진행. 숨결(advanceBreath)과 같은 규칙으로 끊는다.
void World::advanceSkillCast(float dt, bool combatEnded) {
    DragonActor& d = dragon_;
    if (!d.skillCast) return;
    SkillCast& c = *d.skillCast;
    if (c.soulfireCastId && (!d.alive || d.held || combatEnded)) {
        cancelSkillCast(0.f);
        d.moving = false;
        d.animHold = 0.f;
        d.skillMotion = -1;
        if (d.alive && d.anim == AnimState::Attack) setDragonAnim(AnimState::Idle, 0.f);
        return;
    }
    if (!d.alive || d.held) {
        d.skillCast.reset();  // 죽거나 붙잡히면 효과도 피해도 없이 끝난다
        return;
    }
    if (combatEnded && c.boneShotOrigin && c.hitDone) {
        d.skillCast.reset();
        d.animHold = 0.f;
        d.skillMotion = -1;
        return;
    }
    if (combatEnded && !c.hitDone) {
        cancelSkillCast(0.f);  // 전투가 끝나 끊긴 것은 쿨타임을 모두 돌려준다
        return;
    }
    const SpeciesDef& sp = speciesDef(d.species);
    if (c.skill < 0 || c.skill >= static_cast<int>(sp.skills.size())) {
        d.skillCast.reset();
        return;
    }
    const SkillDef& s = sp.skills[static_cast<size_t>(c.skill)];
    const float previous = c.elapsed;
    c.elapsed += dt;
    constexpr float epsilon = 1e-6f;
    if (c.soulfireCastId) {
        advanceSoulfire(c, s, previous);
        if (c.elapsed + epsilon >= c.lockTime) {
            d.animHold = 0.f;
            d.skillCast.reset();
        }
        return;
    }
    if (c.shadowEclipse) {
        const auto& night=*c.shadowEclipse;
        if(combatEnded) {d.skillCast.reset();return;}
        if(!c.hitDone && c.elapsed+epsilon>=c.hitTime) {
            c.hitDone=true;
            for(Enemy& e:enemies_) {
                if(e.hopping() || !inSkillCircle(e,night.center,night.radius,sizeScale_)) continue;
                const bool inner=distance(e.pos,night.center)<=night.radius*.57f;
                if(damageEnemy(e,night.damage*(inner?1.f:.62f)) && inner &&
                    enemyDef(e.kind).role!=EnemyRole::Boss)
                    e.stun=std::max(e.stun,s.extra);
            }
            // The painted wings reach their impact keyframe here; no duplicate hit-ring.
        }
        if(c.elapsed+epsilon>=c.lockTime) d.skillCast.reset();
        return;
    }
    if (c.shadowEcho) {
        const auto& trail = *c.shadowEcho;
        if (combatEnded) {
            d.skillCast.reset();
            return;
        }
        if (previous < shadowEcho::arrive) {
            const float t=shadowEcho::progress(c.elapsed);
            d.pos=trail.from+(trail.end-trail.from)*t;
        }
        if (!c.hitDone && c.elapsed + epsilon >= c.hitTime) {
            c.hitDone=true;
            for (Enemy& e : enemies_) {
                if (!e.alive || e.hopping() ||
                    distancePointSegment(e.pos,trail.from,trail.end)>trail.radius+scaledBody(e.radius,sizeScale_))
                    continue;
                damageEnemy(e,trail.damage);
            }
            // Both camera modes read the painted echo trail directly from the cast.
        }
        if (c.elapsed + epsilon >= c.lockTime) d.skillCast.reset();
        return;
    }
    if (c.redLaw) {
        RedLawMark& mark = *c.redLaw;
        mark.center = d.pos + Vec2{0.f, cfg::kDragonRadius};
        mark.radius = skillRadius(s);
        const auto strike = [&](float fraction) {
            for (Enemy& enemy : enemies_) {
                if (!enemy.alive || enemy.hopping()) continue;
                const Vec2 delta = furnaceFoot(enemy) - mark.center;
                if (abyss::inside(delta.x, delta.y, mark.radius))
                    damageEnemy(enemy, mark.damage * fraction);
            }
        };
        while (mark.pulses < abyss::pulseTimes.size() &&
               c.elapsed + epsilon >= abyss::pulseTimes[mark.pulses]) {
            if (mark.pulses == 0) {
                if (!d.abyssLedger.full()) { cancelSkillCast(0.f); return; }
                d.abyssLedger = {};
            }
            ++mark.pulses;
            strike(abyss::pulseDamage);
        }
        if (!c.hitDone && c.elapsed + epsilon >= c.hitTime) {
            c.hitDone = true;
            strike(abyss::finalDamage);
        }
        if (c.elapsed + epsilon >= c.lockTime) d.skillCast.reset();
        return;
    }
    if (c.blackwind) {
        if (!c.hitDone && c.elapsed + epsilon >= c.hitTime) {
            c.hitDone = true;
            auto& zone = *c.blackwind;
            for (Enemy& e : enemies_) {
                const Vec2 foot = furnaceFoot(e);
                if (!e.alive || !demonBlackwind::inside(foot.x - zone.center.x, foot.y - zone.center.y, zone.radius)) continue;
                zone.impacts.push_back(foot);
                if (damageEnemy(e, zone.damage)) recordAbyssSkillHit(c.skill, c.abyssCredited);
            }
        }
        if (c.elapsed + epsilon >= c.lockTime) d.skillCast.reset();
        return;
    }
    if (c.riftbolt) {
        if (combatEnded) {
            d.skillCast.reset();
            d.animHold = 0.f;
            return;
        }
        auto& bolt = *c.riftbolt;
        using namespace demonRiftbolt;
        while (!bolt.stopped && bolt.beat < beats &&
               c.elapsed + epsilon >= time(bolt.beat, bolt.hop)) {
            const float eventAge = std::max(0.f, c.elapsed - time(bolt.beat, bolt.hop));
            Enemy* target = nullptr;
            if (bolt.beat != 0) {
                target = findEnemy(bolt.hitIds[bolt.hop]);
                if (target && (!target->alive || target->hopping())) target = nullptr;
            } else if (bolt.hop == 0) {
                target = findEnemy(bolt.firstId);
                if (!target || !target->alive || target->hopping()) {
                    bolt.stopped = true;  // Do not jump to a different opening target.
                    break;
                }
            } else {
                float nearest = bolt.jumpRange * bolt.jumpRange;
                for (Enemy& e : enemies_) {
                    if (!e.alive || e.hopping() ||
                        std::find(bolt.hitIds.begin(), bolt.hitIds.begin() + bolt.count, e.id) !=
                            bolt.hitIds.begin() + bolt.count) continue;
                    const Vec2 delta = e.pos - bolt.from;
                    const float len2 = delta.x * delta.x + delta.y * delta.y;
                    if (len2 < nearest || (len2 == nearest && (!target || e.id < target->id))) {
                        target = &e;
                        nearest = len2;
                    }
                }
            }

            if (target) {
                if (bolt.beat == 0) bolt.hitIds[bolt.count++] = target->id;
                const float width = (bolt.hop == 0 ? 7.f : 5.f) * sizeScale_;
                if (eventAge < linkLife) {
                    addFx(FxType::RiftboltLink, bolt.from, target->pos, width, linkLife, 0xFFEF2A20);
                    auto& link = fx_.back();
                    link.t = eventAge;
                    link.scale = static_cast<float>(bolt.hop);
                }
                bolt.from = target->pos;
                c.hitDone = true;
                const float damage = bolt.damage * std::pow(damageFalloff, static_cast<float>(bolt.hop)) / beats;
                if (damageEnemy(*target, damage, false)) {
                    target->riftboltFlash = std::max(target->riftboltFlash, outlineLife - eventAge);
                    if (target->alive && bolt.beat == 0) {
                        // Lock continuously from this enemy's first hit through its final outline.
                        target->riftboltLock = std::max(target->riftboltLock, actionLockLife - eventAge);
                        target->castTimer = target->castTotal = target->lungeDash = 0.f;
                        // Unreleased attacks are interrupted; projectiles already in flight are independent.
                        zones_.erase(std::remove_if(zones_.begin(), zones_.end(), [&](const AttackZone& z) {
                            return z.ownerId == target->id;
                        }), zones_.end());
                    }
                    recordAbyssSkillHit(c.skill, c.abyssCredited);
                }
            }
            ++bolt.hop;
            if ((bolt.beat == 0 && (!target || bolt.hop == maxHits)) ||
                (bolt.beat > 0 && bolt.hop >= bolt.count)) {
                ++bolt.beat;
                bolt.hop = 0;
                bolt.from = bolt.source;
            }
        }
        if (c.elapsed + epsilon >= c.lockTime) d.skillCast.reset();
        return;
    }
    if (!c.fxDone && c.elapsed + epsilon >= c.fxTime) {
        c.fxDone = true;
        if (!s.spectralCleave && !s.boneShot) spawnAnchoredFx(s, c.facingLeft);
    }
    if (!c.hitDone && c.elapsed + epsilon >= c.hitTime) {
        c.hitDone = true;
        if (s.steelWingGust) {
            const float dir = c.facingLeft ? -1.f : 1.f;
            Projectile gust;
            gust.defenseDamageOwner=defenseDamageOwner();
            gust.pos = d.pos + Vec2{dir * steelWingGust::sourceX * sizeScale_, 0.f};
            gust.skill = c.skill;
            gust.damage = d.attack() * s.power;
            gust.molten = newMoltenCast(s);
            gust.wingGust = WingGustFlight{dir, s.range * sizeScale_, s.radius * sizeScale_, sizeScale_,
                d.attack(), std::max(0.f, c.elapsed - c.hitTime), {}};
            gust.casterSpecies=dragon_.species;
            projectiles_.push_back(std::move(gust));
        } else if (s.steelShatterburst) {
            const float dir = c.facingLeft ? -1.f : 1.f;
            const float h = cfg::kDragonRadius * 3.f * sizeScale_ *
                sp.anims[static_cast<int>(AnimState::Attack)].renderScale;
            Projectile shot;
            shot.defenseDamageOwner=defenseDamageOwner();
            shot.pos = steelShatter::mouth(d.pos, dir, h, cfg::kDragonRadius);
            shot.speed = steelShatter::speed * sizeScale_;
            shot.damage = d.attack() * s.power / steelShatter::hitCount;
            shot.skill = c.skill;
            shot.molten = newMoltenCast(s);
            shot.shatterburst = ShatterburstFlight{dir, s.range * sizeScale_, sizeScale_,
                s.extra * sizeScale_, s.radius * sizeScale_, std::max(0.f, c.elapsed - c.hitTime)};
            shot.casterSpecies=dragon_.species;
            projectiles_.push_back(std::move(shot));
        } else if (s.spectralCleave) {
            const float direction = c.facingLeft ? -1.f : 1.f;
            const float bodyHeight = cfg::kDragonRadius * 3.f * sizeScale_;
            Projectile blade;
            blade.defenseDamageOwner=defenseDamageOwner();
            blade.pos = d.pos + Vec2{direction * kCleaveLaunchX * bodyHeight,
                                     cfg::kDragonRadius - kCleaveCenterY * bodyHeight};
            blade.speed = skillRange(s) / kCleaveFlight;
            blade.damage = d.attack() * s.power;
            blade.skill = c.skill;
            blade.cleave = CleaveFlight{direction, skillRadius(s), std::max(0.f, c.elapsed - c.hitTime), sizeScale_, {}};
            blade.casterSpecies=dragon_.species;
            projectiles_.push_back(std::move(blade));
        } else if (c.boneShotOrigin) {
            d.awakened = true;
            Projectile shot;
            shot.defenseDamageOwner=defenseDamageOwner();
            shot.pos = *c.boneShotOrigin;
            shot.targetId = c.boneShotTargetId;
            if (const Enemy* target = findEnemy(shot.targetId)) {
                const float facing = c.facingLeft ? -1.f : 1.f;
                // 가까운 적의 중심을 이마가 지나친 경우 몸 중심에서 전방으로 보낸다.
                if ((target->pos.x - shot.pos.x) * facing <= 0.f) shot.pos = d.pos;
            }
            shot.speed = c.boneShotBasic ? kAwakenedBasicBoneShotSpeed : kBoneShotSpeed;
            shot.damage = d.attack() * (c.boneShotBasic ? cfg::kBasicAttackPower : s.power);
            shot.big = true;
            shot.skill = c.skill;
            const float range = c.boneShotBasic ? std::numeric_limits<float>::infinity() : s.range;
            shot.boneShot = BoneShotFlight{c.aim, range, std::max(0.f, c.elapsed - c.hitTime), sizeScale_, {}};
            shot.casterSpecies=dragon_.species;
            projectiles_.push_back(std::move(shot));
        } else {
            hitLine(d.pos, d.pos + c.aim * s.range, skillRadius(s), d.attack() * s.power, s.detonatesCurse);
        }
    }
    if (c.fxDone && c.hitDone && c.elapsed + epsilon >= c.lockTime) d.skillCast.reset();
}

float soulfireLift(float elapsed, float takeoff, float landing, float bodyHeight) {
    const float rise = std::clamp((elapsed - takeoff * 0.4f) / (takeoff * 0.6f), 0.f, 1.f);
    const float land = 1.f - std::clamp((elapsed - takeoff - kSoulfireBreathDuration) / landing, 0.f, 1.f);
    // Accelerate out of the crouch, then ease into the airborne pose.
    const float launch = rise * rise * (3.f - 2.f * rise);
    // Contact precedes the end of the landing recovery.
    const float descent = std::clamp((1.f - land) / 0.72f, 0.f, 1.f);
    return bodyHeight * 0.18f * launch * (1.f - descent * descent);
}

std::optional<SoulfireBeam> World::soulfireBeam(bool includeLanding) const {
    return soulfireBeamFor(dragon_,includeLanding);
}

std::optional<SoulfireBeam> World::soulfireBeamFor(const DragonActor& d,bool includeLanding) const {
    if (!d.skillCast || !d.skillCast->soulfireCastId || !d.alive) return std::nullopt;
    const SkillCast& cast = *d.skillCast;
    const float flight = cast.elapsed - cast.fxTime;
    if (flight < 0.f || (!includeLanding && flight >= kSoulfireBreathDuration)) return std::nullopt;
    return soulfireBeamAt(d.pos, cast, speciesDef(d.species).skills[cast.skill]);
}

std::optional<SoulfireBeam> World::soulfireBeamAt(Vec2 position, const SkillCast& cast, const SkillDef& s) const {
    const float baseBody = cfg::kDragonRadius * 3.f * sizeScale_;
    const float body = baseBody * s.motionAnim.renderScale;
    const float sign = cast.facingLeft ? -1.f : 1.f;
    const float groundY = std::min(position.y + cfg::kDragonRadius, bounds_.bottom());
    const Vec2 mouth{position.x + sign * (kSoulfireBodyOffsetX * baseBody +
                                         (s.soulfireMouthX - 0.5f) * body),
                     position.y + cfg::kDragonRadius + (s.soulfireMouthY - kSoulfireFoot) * body -
                     soulfireLift(cast.fxTime, cast.fxTime, s.soulfireLanding, baseBody)};
    const float reach = (groundY - mouth.y) / std::tan(s.soulfireAngle * kPi / 180.f);
    const float groundX = mouth.x + sign * reach;
    if (groundX < bounds_.x || groundX > bounds_.right()) return std::nullopt;
    return SoulfireBeam{mouth, {groundX, groundY}};
}

void World::advanceSoulfire(SkillCast& cast, const SkillDef& s, float previous) {
    const float flightEnd = cast.fxTime + kSoulfireBreathDuration;
    const float start = std::max(previous, cast.fxTime);
    const float end = std::min(cast.elapsed, flightEnd);
    if (end <= start) return;

    const Vec2 origin = dragon_.pos;
    const float sign = cast.facingLeft ? -1.f : 1.f;
    const float flightMultiplier = cfg::kIdleFlySpeed * sizeScale_;
    const float speed = dragon_.stats.speed * flightMultiplier *
                        (dragon_.hasteTime > 0.f ? 1.f + dragon_.hasteSpeed : 1.f);
    moveDragon(end - start, {sign, 0.f}, flightMultiplier);
    const float traveled = std::abs(dragon_.pos.x - origin.x) / sizeScale_;
    // Sample the swept path, so frame rate and standing against a boundary do not change spacing.
    for (; cast.soulfireTrailNext <= traveled; cast.soulfireTrailNext += kSoulfireTrailSpacing) {
        const float along = cast.soulfireTrailNext * sizeScale_;
        const auto beam = soulfireBeamAt({origin.x + sign * along, origin.y}, cast, s);
        if (!beam) continue;
        cast.hitDone = true;
        DotZone z;
        z.defenseDamageOwner=defenseDamageOwner();
        z.pos = beam->ground;
        z.radius = skillRadius(s);
        z.dps = dragon_.attack() * s.power;
        z.remaining = z.duration = s.duration;
        z.startDelay = start - previous + (speed > 0.f ? along / speed : 0.f);
        z.soulfireCastId = cast.soulfireCastId;
        const float baseBody = cfg::kDragonRadius * 3.f * sizeScale_;
        z.flameHeight = baseBody * s.soulfireFlameScale;
        z.flames.reserve(kSoulfireFlameCount);
        for (int n = 0; n < kSoulfireFlameCount; ++n) {
            const float across = static_cast<float>(n) / (kSoulfireFlameCount - 1);
            const float x = sign * ((across - 0.5f) * 0.63f
                                    + soulfireVisualRng_.uniform(-0.052f, 0.052f));
            const int row = n % 3;
            const float depth = (row - 1) * 0.065f + soulfireVisualRng_.uniform(-0.027f, 0.027f);
            const float delay = across * 0.12f + soulfireVisualRng_.uniform(0.f, 0.28f);
            // Alternate tall silhouettes, middle tongues, and low foreground flames.
            constexpr int variants[][4] = {{0, 1, 2, 4}, {5, 2, 1, 0}, {3, 5, 3, 3}};
            const int variant = variants[row][(n / 3) % 4];
            const float size = row == 0 ? soulfireVisualRng_.uniform(1.45f, 1.9f)
                             : row == 1 ? soulfireVisualRng_.uniform(0.98f, 1.35f)
                                        : soulfireVisualRng_.uniform(0.72f, 1.02f);
            z.flames.push_back({{x, depth}, size, delay,
                                soulfireVisualRng_.uniform(0.90f, 2.35f), variant,
                                soulfireVisualRng_.uniform(0.f, 1.f) < 0.5f});
        }
        std::sort(z.flames.begin(), z.flames.end(), [](const SoulfireFlame& a, const SoulfireFlame& b) {
            return a.offset.y < b.offset.y;
        });
        dots_.push_back(std::move(z));
    }
    cast.soulfireTrailNext -= traveled;
    dragon_.moving = traveled > 0.f && cast.elapsed < flightEnd;
}

// 타격 전에 끊는다. 남는 쿨타임 = 원래 쿨타임 × cooldownRatio (0이면 바로 다시 쓸 수 있다).
void World::cancelSkillCast(float cooldownRatio) {
    DragonActor& d = dragon_;
    if (!d.skillCast) return;
    const int i = d.skillCast->skill;
    const bool hit = d.skillCast->hitDone;
    const bool basic = d.skillCast->boneShotBasic;
    d.skillCast.reset();
    if (hit) return;  // 타격 뒤에는 쿨타임을 돌려주지 않는다
    const SpeciesDef& sp = speciesDef(d.species);
    if (!basic && i >= 0 && i < static_cast<int>(sp.skills.size()) && i < static_cast<int>(d.skillCd.size()))
        d.skillCd[static_cast<size_t>(i)] = sp.skills[static_cast<size_t>(i)].cooldown * cooldownRatio;
    d.animHold = 0.f;
    d.skillMotion = -1;
}

// fx_anchor(본체 칸 안 좌표)를 화면 좌표로 바꿔, 효과 칸의 fx_origin 이 거기에 오도록 띄운다.
// 그리는 쪽(Renderer::drawDragon)과 같은 규칙을 쓴다: 본체 칸 높이 = 반지름×3×보기 크기×render_scale,
// 칸의 바닥 기준선(240/256)이 판정 원의 아래 끝(pos.y + 반지름)에 온다.
void World::spawnAnchoredFx(const SkillDef& s, bool facingLeft) {
    DragonActor& d = dragon_;
    const SpeciesDef& sp = speciesDef(d.species);
    const float sign = (sp.flipAllowed && facingLeft) ? -1.f : 1.f;
    const float aimSign = facingLeft ? -1.f : 1.f;
    if (s.fx.empty() || !s.hasFxAnchor) {
        // 시트나 기준점이 없으면 예전처럼 몸에서 앞으로 뻗는 도형/시트로 띄운다.
        Vec2 end = d.pos + Vec2{aimSign, 0.f} * s.range;
        addSkillFx(s, FxType::LineBlast, d.pos, end, skillRadius(s), 0.45f, sp.color);
        return;
    }
    constexpr float kFoot = 240.f / 256.f;
    const float bodyCell = s.motionAnim.frameW > 0 ? static_cast<float>(s.motionAnim.frameW) : 256.f;
    const float bodyH = cfg::kDragonRadius * 3.f * sizeScale_ * s.motionAnim.renderScale;
    const Vec2 anchor{d.pos.x + sign * (s.fxAnchorX / bodyCell - 0.5f) * bodyH,
                      d.pos.y + cfg::kDragonRadius + (s.fxAnchorY / bodyCell - kFoot) * bodyH};
    const float fxCell = s.fxAnim.frameW > 0 ? static_cast<float>(s.fxAnim.frameW) : bodyCell;
    const float fxH = cfg::kDragonRadius * 3.f * sizeScale_ * s.fxScale * s.fxAnim.renderScale;
    const float ox = s.fxOriginX >= 0.f ? s.fxOriginX : fxCell * 0.5f;
    const float oy = s.fxOriginY >= 0.f ? s.fxOriginY : fxCell * 0.5f;
    const Vec2 center{anchor.x - sign * (ox / fxCell - 0.5f) * fxH, anchor.y - (oy / fxCell - 0.5f) * fxH};
    // b 는 뒤집기 판정(Renderer::drawFxSheet 의 dirSign)에만 쓰인다.
    addSkillFx(s, FxType::LineBlast, center, center + Vec2{sign, 0.f}, skillRadius(s), 0.45f, sp.color);
}

// 패시브 PassiveOnKill. 적을 쓰러뜨릴 때마다 해제된 것을 모두 적용한다.
namespace {
void orderShackleRoute(std::vector<SoulShackleNode>& nodes, Vec2 from,size_t first) {
    for (size_t n=first;n<nodes.size();++n) {
        const auto best=std::min_element(nodes.begin()+n,nodes.end(),[&](const auto& a,const auto& b) {
            const float da=distance(a.anchor,from), db=distance(b.anchor,from);
            return da<db || (da==db && a.id<b.id);
        });
        std::iter_swap(nodes.begin()+n,best);
        from=nodes[n].anchor;
    }
}
}

bool World::bindSoulShackles(const SkillDef& skill,int index) {
    if (!(skill.duration>0.f && skill.range>0.f)) return false;
    SoulShackle cast;
    cast.owner=swappedAlly_; cast.duration=skill.duration; cast.origin=dragon_.pos;
    cast.range=skill.range; cast.skill=index;
    for (const Enemy& e:enemies_) {
        if (!e.alive || e.hopping() || e.curseStacks<=0 || e.curseRemaining<=0.0 ||
            distance(e.pos,cast.origin)>skill.range) continue;
        if (onDefenseMap() && dragon_.defenseSector>=0 &&
            defenseOwners_[defenseHalf(e.pos,defenseCenter_)]!=dragon_.defenseSector) continue;
        cast.nodes.push_back({e.id,e.pos-Vec2{0.f,e.radius*.28f},true});
    }
    if (cast.nodes.size()<2) return false;
    orderShackleRoute(cast.nodes,cast.origin,0);
    soulShackles_.erase(std::remove_if(soulShackles_.begin(),soulShackles_.end(),
        [&](const SoulShackle& s){return s.owner==cast.owner;}),soulShackles_.end());
    soulShackles_.push_back(std::move(cast));
    return true;
}

bool World::soulShackled(int enemyId) const {
    for(const auto& link:soulShackles_) {
        if (!link.binding()) continue;
        if (std::any_of(link.nodes.begin(),link.nodes.end(),[&](const SoulShackleNode& n) {
            return n.live && n.id==enemyId;
        })) return true;
    }
    return false;
}

void World::recordSoulShackleDamage(const Enemy& source,float lostHp) {
    for (auto& link:soulShackles_) {
        if (!link.binding()) continue;
        const auto from=std::find_if(link.nodes.begin(),link.nodes.end(),
            [&](const SoulShackleNode& n){return n.id==source.id;});
        if (from==link.nodes.end()) continue;
        from->damageTaken+=lostHp;
        if (source.hp>0.f) continue; // The group stays bound on nonlethal hits.
        std::iter_swap(link.nodes.begin(),from);
        link.nodes[0].anchor=source.pos-Vec2{0.f,source.radius*.28f};
        auto& nodes=link.nodes;
        nodes.erase(std::remove_if(nodes.begin()+1,nodes.end(),[&](auto& n) {
            const Enemy* target=findEnemy(n.id);
            if (!target) return true;
            n.anchor=target->pos-Vec2{0.f,target->radius*.28f};
            n.live=true;
            return false;
        }),nodes.end());
        if (nodes.size()<2) {link.age=link.duration;continue;}
        orderShackleRoute(nodes,nodes[0].anchor,1);
        link.step=std::min(SoulShackle::hop,.85f/static_cast<float>(nodes.size()-1));
        link.raw=nodes[0].damageTaken; // Copy the actual HP lost to each survivor; do not divide.
        link.fired=true; // Break the root immediately; only the visible wave is delayed.
        link.age=0.f;
        addSoulTear(source,true);
    }
}

void World::advanceSoulShackles(float dt) {
    for (auto& link:soulShackles_) {
        if (link.owner>=static_cast<int>(party_.size()) ||
            !(link.owner<0 ? dragon_.alive : party_[static_cast<size_t>(link.owner)].actor.alive)) {
            link.age=link.duration=0.f;link.fired=false;continue;
        }
        const float previousOpening=link.opening;
        link.opening+=dt;
        const float readyAt=SoulShackle::windup+SoulShackle::reveal;
        link.age+=link.fired?dt:std::max(0.f,link.opening-std::max(readyAt,previousOpening));
        int live=0;
        for (auto& n:link.nodes) {
            const Enemy* enemy=findEnemy(n.id);
            n.live=enemy!=nullptr;
            live+=n.live;
            if (enemy) n.anchor=enemy->pos-Vec2{0.f,enemy->radius*.28f};
        }
        if (!link.fired) {
            if (live<2) link.age=link.duration;
            continue;
        }
        while (link.next<link.nodes.size() && link.age>=static_cast<float>(link.next)*link.step) {
            Enemy* target=findEnemy(link.nodes[link.next++].id);
            if (!target || target->hopping()) continue;
            if (link.owner>=0) swapAlly(link.owner);
            const DamageScope credit(defenseDamageOverride_,link.owner);
            const bool hit=damageEnemy(*target,link.raw,true,false,{},false,true);
            if (hit) addSoulTear(*target,false);
            if (link.owner>=0) swapAlly(link.owner);
        }
    }
    soulShackles_.erase(std::remove_if(soulShackles_.begin(),soulShackles_.end(),[](const SoulShackle& s) {
        return s.age>=(s.fired ? s.finish() : s.duration);
    }),soulShackles_.end());
}

void World::addSoulTear(const Enemy& e,bool primary) {
    addFx(FxType::SoulTear,e.pos,e.pos,e.radius,primary?.54f:.43f,0xFF9CFFEC);
    fx_.back().soulTear=SoulTearPose{e.kind,e.facing,primary};
}

void World::onEnemyKilled(Vec2 at) {
    DragonActor& d = manifestationDamageActor_ ? *manifestationDamageActor_ : dragon_;
    if (!d.alive) return;
    const SpeciesDef& sp = speciesDef(d.species);
    bool soulAwarded = false;
    for (const SkillDef& s : sp.skills) {
        if (s.kind != SkillKind::PassiveOnKill) continue;
        if (d.level < s.unlockLevel) continue;
        if (!soulAwarded && sp.key == "revenant" && s.grantsSoul && d.souls < kRevenantSoulCap) {
            ++d.souls;
            soulAwarded = true;
            const float hudTop = d.pos.y + cfg::kDragonRadius - cfg::kDragonRadius * 3.f * sizeScale_;
            addText("영혼 +1", {d.pos.x, hudTop - 60.f}, 0xFFA6FFF0, 12.f, 0.7f);
        }
        if (s.power <= 0.f) continue;
        float before = d.hp;
        d.hp = std::min(d.stats.maxHp, d.hp + d.stats.maxHp * s.power);
        float healed = d.hp - before;
        if (healed >= 1.f) {
            // 2026-11-17: fx= 를 적은 처치 패시브면 그 시트를, 아니면 전처럼 도형을 띄운다.
            // 자리는 쓰러진 적(at)이다 — 영혼이 거기서 솟는다.
            addSkillFx(s, FxType::Heal, at, d.pos, 44.f, 0.5f, sp.color | 0xFF000000);
            addText("+" + intText(healed), d.pos - Vec2{0.f, 64.f}, kColorHeal, 14.f, 0.7f);
        }
    }
}

// v0.9: 싸울 때 유지할 간격. 설정에 따라 붙거나 떨어져서 싸운다.
// 바깥 간격은 "지금 쓸 수 있는 가장 긴 스킬"을 기준으로 한다. 레벨이 올라 사거리가 긴 스킬이
// 열리면 자연히 더 떨어져서 싸우게 된다.
float World::desiredRange() const {
    switch (keepRange_) {
        case 1: return cfg::kBasicAttackRange * cfg::kKeepMidRatio;
        case 2: {
            const SpeciesDef& sp = speciesDef(dragon_.species);
            float best = 0.f;
            // v1.4: 장착한 칸만 본다. 해제만 되고 빼 둔 스킬 때문에 멀찍이 서 있으면 안 된다.
            for (int slot = 0; slot < kSkillSlots; ++slot) {
                int i = slotSkill(slot);
                if (!skillUnlocked(i) || sp.skills[static_cast<size_t>(i)].ultimate) continue;
                best = std::max(best, skillRange(sp.skills[static_cast<size_t>(i)]));
            }
            // 쓸 수 있는 스킬이 없으면 붙어서 기본 공격으로 싸우는 수밖에 없다
            if (best <= 0.f) return cfg::kBasicAttackRange * cfg::kKeepNearRatio;
            return best * cfg::kKeepFarRatio;
        }
        default: return cfg::kBasicAttackRange * cfg::kKeepNearRatio;
    }
}

void World::dragonAi(float dt, bool castSkills, const PlayerInput& in, bool allowManual) {
    DragonActor& d = dragon_;
    Enemy* t = nearestEnemy(d.pos, 1e9f);
    if (onDefenseMap()) {
        if(!t) {
            if(distance(d.pos,d.defenseAnchor)>6.f) moveDragon(dt,(d.defenseAnchor-d.pos).normalized(),.7f);
            else d.moving=false;
            // Healing stays useful in the lull; other skills still require a target.
            if(castSkills && d.hp<d.stats.maxHp*.55f) {
                const auto& skills=speciesDef(d.species).skills;
                for(size_t i=0;i<skills.size();++i)
                    if(skills[i].kind==SkillKind::Heal && !skills[i].ultimate &&
                       skillReady(static_cast<int>(i)) && castSkill(static_cast<int>(i),true)) break;
            }
            return;
        }
    } else if (defenseCombat_) {
        // Legacy single-axis defense sandbox, not used by the map.
        const float reach=std::max(270.f,desiredRange()+110.f);
        for (auto& e:enemies_) if (e.alive && !e.hopping() && distance(e.pos,d.pos)<reach &&
                                      (!t || t->pos.x>e.pos.x || distance(t->pos,d.pos)>=reach)) t=&e;
        d.moving=false;
        if (!t) return;
    }
    if (!t) {
        wander(dt);  // 애니메이션은 updateCombat 끝에서 한 번만 진행한다
        return;
    }
    // 사람이 방향키를 잡고 있으면 그동안은 사람 뜻대로 움직인다(스킬 수동에서만).
    if (allowManual && (std::fabs(in.moveX) > 0.01f || std::fabs(in.moveY) > 0.01f)) {
        moveDragon(dt, {in.moveX, in.moveY}, 1.f);
        return;
    }
    float desired = desiredRange();
    const bool emergency=onDefenseMap() && distance(t->pos,defenseCenter_)<196.f;
    if(emergency) desired=std::min(desired,83.f);
    float dist = distance(d.pos, t->pos) - t->radius;
    Vec2 dir{0.f, 0.f};
    if (dist > desired) {
        dir = (t->pos - d.pos).normalized();
    } else if (!emergency && dist < desired - cfg::kKeepSlack) {
        // 너무 붙었으면 물러난다. 여유(kKeepSlack)를 두어 앞뒤로 떠는 것을 막는다.
        dir = (d.pos - t->pos).normalized();
    }
    if(onDefenseMap() && d.defenseHold) {
        const float anchorDist=distance(d.pos,d.defenseAnchor);
        const float targetRing=distance(t->pos,defenseCenter_);
        // A reserve waits inside the circle, but joins the near fight anywhere in its expanded sector.
        if(targetRing>278.f || (anchorDist>110.f && targetRing>212.f))
            dir=anchorDist>8.f?(d.defenseAnchor-d.pos).normalized():Vec2{};
        else if(distance(d.pos,defenseCenter_)>255.f &&
                distance(d.pos+dir*12.f,defenseCenter_)>distance(d.pos,defenseCenter_))
            dir=(d.defenseAnchor-d.pos).normalized();
    }
    moveDragon(dt, dir, 1.f);
    // 물러나는 중에도 적을 바라본다(뒷걸음질). 그래야 스킬이 적 쪽으로 나간다.
    if (std::fabs(t->pos.x - d.pos.x) > 4.f) d.facing = Vec2{t->pos.x > d.pos.x ? 1.f : -1.f, 0.f};
    if (castSkills) {
        if (defenseCombat_) {
            if (!ultimateBlockedReason(true) && castUltimate(true)) return;
            const auto& skills=speciesDef(d.species).skills;
            const int replayIndex=!skills.empty() && skills.back().ancestralManifestation
                ? static_cast<int>(skills.size())-1 : -1;
            const int count=replayIndex>=0 ? replayIndex : static_cast<int>(skills.size());
            if (!count) return;
            for (int offset=0;offset<count;++offset) {
                const int i=(d.defenseSkillCursor+offset)%count;
                const auto& skill=skills[static_cast<size_t>(i)];
                if (skill.kind==SkillKind::PassiveStat || skill.kind==SkillKind::PassiveOnKill ||
                    skill.ultimate || !skillReady(i)) continue;
                if (skill.kind==SkillKind::Heal && d.hp>=d.stats.maxHp*(skill.steelReforge?.82f:.55f)) continue;
                if (castSkill(i,true)) {d.defenseSkillCursor=(i+1)%count;break;}
            }
            // The apparition is an independent ally effect. It never spends a
            // turn in the Revenant's existing offense rotation.
            if (replayIndex>=0 && skillReady(replayIndex)) castSkill(replayIndex,true);
            return;
        }
        // 2026-11-20: 궁극기는 쓸 수 있게 되면 가장 먼저 쓴다(자동 모드 AI 사용, 사용자 결정).
        if (!ultimateBlockedReason(true) && castUltimate(true)) return;
        // v1.4: 자동 전투도 장착한 칸만 쓴다. 칸 순서가 곧 우선순위다.
        for (int slot = 0; slot < kSkillSlots; ++slot) {
            int i = slotSkill(slot);
            if (slotReady(slot) && castSkill(i, true)) break;
        }
    }
}

void World::updateWander(float dt) {
    if (dragon_.alive) wander(dt);
    updateDragonAnim(dt, true);
}

const char* idleBehaviorName(IdleBehavior b) {
    switch (b) {
        case IdleBehavior::Rest: return "쉬는 중";
        case IdleBehavior::Walk: return "걷는 중";
        case IdleBehavior::Fly: return "나는 중";
    }
    return "";
}

void World::sampleRoamCursor(float normalizedX, float dt) {
    // 이동 평균은 화면 좌우 비율로 유지한다. 중앙 부근에서는 기존 방향을 유지한다.
    roamCursorX_ += (std::clamp(normalizedX, 0.f, 1.f) - roamCursorX_) *
                    (1.f - std::exp(-std::max(0.f, dt) / 10.f));
    if (roamCursorX_ < 0.45f) roamSide_ = 1;
    if (roamCursorX_ > 0.55f) roamSide_ = -1;
}

float World::randomRoamX() {
    const float center = bounds_.center().x;
    const float margin = std::min(80.f, bounds_.w * 0.2f);
    const float left = roamSide_ > 0 ? center : bounds_.x + margin;
    const float right = roamSide_ < 0 ? center : bounds_.right() - margin;
    return rng_.uniform(left, right);
}

// 서 있을 수 있는 가장 아래 줄. 영역이 얇아도 발이 바닥 밖으로 나가지 않는다.
float World::groundLine() const { return bounds_.bottom() - cfg::kDragonRadius; }

Vec2 World::randomRoamTarget(bool fly) {
    // 걷기는 아래쪽 바닥을 따라, 날기는 화면 위쪽까지 올라간다.
    float topRatio = fly ? cfg::kIdleFlyTopRatio : cfg::kIdleWalkTopRatio;
    float top = bounds_.y + bounds_.h * topRatio;
    float bottom = groundLine();
    if (top > bottom) top = bottom;  // 영역이 드래곤보다 얇을 때(얇은 전투 띠)를 대비
    return {randomRoamX(), rng_.uniform(top, bottom)};
}

float World::randomGroundY() {
    float top = bounds_.y + bounds_.h * cfg::kIdleWalkTopRatio;
    float bottom = groundLine();
    if (top > bottom) top = bottom;
    return rng_.uniform(top, bottom);
}

void World::pickBehavior() {
    DragonActor& d = dragon_;

    // 공중에 있으면 먼저 내려온다. 걷기는 땅에서만 하고, 내려오는 동안에도 나는 모습이다.
    if (std::fabs(d.pos.y - d.groundY) > cfg::kGroundEpsilon) {
        d.behavior = IdleBehavior::Fly;
        d.landing = true;
        d.flying = true;
        d.groundY = randomGroundY();
        d.wanderTarget = {d.pos.x, d.groundY};
        d.behaviorLeft = cfg::kIdleLandMax;  // 도착하면 곧바로 다시 고른다
        return;
    }

    d.landing = false;
    float total = cfg::kIdleWeightRest + cfg::kIdleWeightWalk + cfg::kIdleWeightFly;
    float r = rng_.uniform(0.f, total);
    if (r < cfg::kIdleWeightRest) {
        d.behavior = IdleBehavior::Rest;
        d.behaviorLeft = rng_.uniform(cfg::kIdleRestMin, cfg::kIdleRestMax);
        d.wanderTarget = d.pos;
    } else if (r < cfg::kIdleWeightRest + cfg::kIdleWeightWalk) {
        // 걷기는 수평 이동만 한다. 목적지의 y는 지금 서 있는 높이 그대로다.
        d.behavior = IdleBehavior::Walk;
        d.behaviorLeft = rng_.uniform(cfg::kIdleWalkMin, cfg::kIdleWalkMax);
        d.wanderTarget = {randomRoamX(), d.groundY};
    } else {
        d.behavior = IdleBehavior::Fly;
        d.behaviorLeft = rng_.uniform(cfg::kIdleFlyMin, cfg::kIdleFlyMax);
        d.wanderTarget = randomRoamTarget(true);
    }
    d.flying = d.behavior == IdleBehavior::Fly;
}

// v1.0: "아래쪽에만" 을 켜면 순간이동시키지 않고 날아서 내려간다.
// 경계는 도착한 뒤에 띠로 바꾼다. 미리 바꾸면 moveDragon 이 매 프레임 끌어내려 순간이동이 된다.
void World::beginConfine(const RectF& band) {
    confineBand_ = band;
    DragonActor& d = dragon_;
    float targetY = band.bottom() - cfg::kDragonRadius;
    if (d.pos.y >= targetY - cfg::kGroundEpsilon) {
        // 이미 띠 높이에 있으면 바로 경계만 바꾼다
        bounds_ = band;
        confining_ = false;
        d.pos = bounds_.clampPoint(d.pos, cfg::kDragonRadius);
        d.groundY = d.pos.y;
        return;
    }
    confining_ = true;
    d.behavior = IdleBehavior::Fly;
    d.flying = true;
    d.landing = true;
    d.moving = true;
    d.restTime = 0.f;
    d.wanderTarget = {d.pos.x, targetY};
    d.behaviorLeft = cfg::kIdleLandMax;
}

void World::wander(float dt) {
    DragonActor& d = dragon_;
    // 띠로 내려가는 중에는 다른 행동을 고르지 않는다. 닿으면 경계를 띠로 바꾼다.
    if (confining_) {
        float targetY = confineBand_.bottom() - cfg::kDragonRadius;
        d.wanderTarget = {d.pos.x, targetY};
        if (d.pos.y >= targetY - cfg::kGroundEpsilon) {
            bounds_ = confineBand_;
            confining_ = false;
            d.flying = false;
            d.landing = false;
            d.moving = false;
            d.pos = bounds_.clampPoint(d.pos, cfg::kDragonRadius);
            d.groundY = d.pos.y;
            d.behaviorLeft = 0.f;
            return;
        }
        moveDragon(dt, (d.wanderTarget - d.pos).normalized(), cfg::kIdleFlySpeed);
        d.flying = true;
        d.moving = true;
        return;
    }
    // v0.9: 사람이 잡고 있는 동안에는 스스로 움직이지 않는다. 그렇지 않으면 끌어다 놓는 사이에
    // 자동 행동이 위치를 덮어써서 손에서 빠져나가는 것처럼 보였다.
    if (d.held) {
        d.flying = false;
        d.moving = false;
        d.restTime = 0.f;
        d.behaviorLeft = 0.f;  // 놓으면 바로 새 행동을 고른다
        return;
    }
    if (d.dashTime > 0.f) {
        moveDragon(dt, {0.f, 0.f}, 1.f);
        return;
    }

    if (d.animForced && !d.landing && (d.forcedAnim == AnimState::Idle || d.forcedAnim == AnimState::Rest)) {
        d.moving = false;
        return;
    }

    d.behaviorLeft -= dt;
    if (d.behaviorLeft <= 0.f && !d.landing) pickBehavior();
    if (d.landing && distance(d.pos, d.wanderTarget) < 8.f) {
        d.pos.y = d.groundY;
        pickBehavior();
        d.moving = false;
        d.flying = false;
        return;
    }

    const bool walkForFlyPose = d.animForced && d.forcedAnim == AnimState::Fly && d.behavior == IdleBehavior::Rest;

    if (d.behavior == IdleBehavior::Rest && !walkForFlyPose) {
        d.flying = false;
        d.moving = false;
        d.restTime += dt;  // 오래 쉬면 엎드린다
        return;
    }
    d.restTime = 0.f;

    // 목적지에 닿았을 때
    const bool wrongSide = !d.landing && (d.wanderTarget.x - bounds_.center().x) * roamSide_ < 0.f;
    if (wrongSide || distance(d.pos, d.wanderTarget) < 8.f) {
        if (d.behavior != IdleBehavior::Fly) {
            d.wanderTarget = {randomRoamX(), d.groundY};  // 수평으로만
        } else {
            d.wanderTarget = randomRoamTarget(true);
        }
    }

    d.flying = d.behavior == IdleBehavior::Fly;
    float mul = d.behavior == IdleBehavior::Fly ? cfg::kIdleFlySpeed : cfg::kIdleWalkSpeed;
    Vec2 dir = d.wanderTarget - d.pos;
    float step = d.stats.speed * mul * dt;
    if (dir.length() <= step) {
        d.pos = d.wanderTarget;
        d.moving = dir.length() > 0.f;
        if (std::fabs(dir.x) > 0.01f) d.facing = {dir.x > 0.f ? 1.f : -1.f, 0.f};
    } else {
        moveDragon(dt, dir, mul);
    }
}

void World::enemyAttack(Enemy& e) {
    Vec2 toDragon = dragon_.pos - e.pos;
    Vec2 dir = toDragon.normalized();
    if (dir.length() < 0.01f) dir = {e.facing, 0.f};
    const EnemyDef& def = enemyDef(e.kind);
    if (def.role != EnemyRole::Boss && def.attack.kind != EnemyAttackKind::Legacy) {
        // T8: 몬스터마다 공격 모양과 예고값을 쓴다. 판정은 언제나 예고가 끝나는 순간이다.
        const EnemyAttackDef& ad = def.attack;
        const float s = sizeScale_;
        AttackZone z;
        z.windup = std::max(0.2f, ad.windup);
        z.damage = e.atk;
        z.ownerId = e.id;
        switch (ad.kind) {
        case EnemyAttackKind::Swing:
            z.shape = ZoneShape::Fan;
            z.a = e.pos;
            z.b = e.pos + dir * ad.length * s;
            z.arc = ad.arc;
            break;
        case EnemyAttackKind::Slam:
            z.shape = ZoneShape::Circle;
            z.a = e.pos + dir * ad.offset * s;
            z.radius = ad.radius * s;
            break;
        case EnemyAttackKind::Thrust:
            z.shape = ZoneShape::Line;
            z.a = e.pos;
            z.b = e.pos + dir * ad.length * s;
            z.radius = ad.radius * s;
            break;
        case EnemyAttackKind::Lunge: {
            // 드래곤 쪽으로 length 만큼(드래곤을 넘어가지 않게) 달려들 자리를 미리 보여 준다
            const float reachDist = std::min(ad.length * s, std::max(0.f, toDragon.length() - e.radius * 0.5f));
            z.shape = ZoneShape::Circle;
            z.a = bounds_.clampPoint(e.pos + dir * reachDist, e.radius);
            z.radius = ad.radius * s;
            e.lungeFrom = e.pos;
            e.lungeTo = z.a;
            e.lungeDash = std::min(cfg::kEnemyLungeDash, z.windup);
            break;
        }
        case EnemyAttackKind::Shot:
            z.shape = ZoneShape::Line;
            z.a = e.pos;
            z.b = e.pos + dir * ad.length * s;
            z.radius = ad.radius * s;
            z.shotSpeed = ad.shotSpeed * s;
            break;
        case EnemyAttackKind::Legacy:
            break;
        }
        zones_.push_back(z);
        e.castTimer = z.windup;
        e.castTotal = z.windup;
        e.attackCd = ad.cooldown + z.windup;
        return;
    }
    if (def.role != EnemyRole::Boss) {
        AttackZone z;
        z.shape = ZoneShape::Circle;
        z.a = e.pos + dir * 36.f * sizeScale_;
        z.radius = cfg::kImpZoneRadius * sizeScale_;
        z.windup = cfg::kImpWindup;
        z.damage = e.atk;
        z.ownerId = e.id;
        zones_.push_back(z);
        e.castTimer = z.windup;
        e.castTotal = z.windup;
        e.attackCd = cfg::kImpAttackCooldown + z.windup;
        return;
    }
    // 수호자 패턴: 직선 광선 → 낙석 3연타 → 근접 내려찍기(가까울 때)
    float k = e.phase2 ? cfg::kGuardianPhase2Speedup : 1.f;
    float dist = toDragon.length();
    int pattern = e.patternIndex % 3;
    if (pattern == 2 && dist > cfg::kGuardianSlamRadius + 60.f) pattern = 0;
    if (dist < cfg::kGuardianSlamRadius * 0.9f) pattern = 2;
    e.patternIndex++;
    float cast = 1.0f * k;
    if (pattern == 0) {
        AttackZone z;
        z.shape = ZoneShape::Line;
        z.a = e.pos;
        z.b = e.pos + dir * cfg::kGuardianBeamLength * sizeScale_;
        z.radius = cfg::kGuardianBeamHalfWidth * sizeScale_;
        z.windup = 1.0f * k;
        z.damage = e.atk * 1.3f;
        z.ownerId = e.id;
        zones_.push_back(z);
        cast = z.windup;
    } else if (pattern == 1) {
        for (int i = 0; i < 3; ++i) {
            AttackZone z;
            z.shape = ZoneShape::Circle;
            Vec2 off = i == 0 ? Vec2{0.f, 0.f} : Vec2{rng_.uniform(-90.f, 90.f), rng_.uniform(-90.f, 90.f)};
            z.a = bounds_.clampPoint(dragon_.pos + off, 20.f);
            z.radius = cfg::kGuardianMeteorRadius * sizeScale_;
            z.windup = (1.0f + 0.3f * i) * k;
            z.damage = e.atk * 1.0f;
            z.ownerId = e.id;
            zones_.push_back(z);
        }
        cast = 0.8f * k;
    } else {
        AttackZone z;
        z.shape = ZoneShape::Circle;
        z.a = e.pos;
        z.radius = cfg::kGuardianSlamRadius * sizeScale_;
        z.windup = 1.2f * k;
        z.damage = e.atk * 1.6f;
        z.ownerId = e.id;
        zones_.push_back(z);
        cast = z.windup;
    }
    e.castTimer = cast;
    e.castTotal = cast;
    e.attackCd = cfg::kGuardianPatternCooldown * k + cast;
}

bool World::updateEnemy(Enemy& e, float dt) {
    if (!e.alive) return false;
    e.squashLeft = std::max(0.f, e.squashLeft - dt);
    e.landLeft = std::max(0.f, e.landLeft - dt);
    if (e.hopping()) {
        e.hopLeft = std::max(0.f, e.hopLeft - dt);
        const float p = 1.f - e.hopLeft / std::max(0.01f, e.hopTime);
        e.pos = e.hopFrom + (e.hopTo - e.hopFrom) * p;
        if (!e.hopping()) e.landLeft = cfg::kSplitLandTime;  // 착지 — 그리는 쪽이 점액(없으면 고리)을 그린다
        return false;
    }
    if (!e.alive) return false;
    e.hitFlash = std::max(0.f, e.hitFlash - dt);
    e.riftboltFlash = std::max(0.f, e.riftboltFlash - dt);
    if(onDefenseMap() && e.defenseHurricaneCarried) return false;
    const float locked = std::min(dt, e.riftboltLock);
    e.riftboltLock = std::max(0.f, e.riftboltLock - dt);
    const float slowed = std::min(dt, e.breathSlowLeft);
    const float breathReduction = 1.f - e.breathMoveFactor;
    const float contactTime = moltenContact(e).activeTime;
    const float moltenTime = std::min(dt, contactTime > 0.f ? contactTime + kMoltenLinger :
                                      static_cast<float>(e.moltenLinger));
    const float moltenReduction = enemyDef(e.kind).role == EnemyRole::Boss ? kMoltenBossSlow : kMoltenSlow;
    const float slowedWhileFree = std::max(0.f, slowed - locked);
    const float moltenWhileFree = std::max(0.f, moltenTime - locked);
    const float overlap = std::min(slowedWhileFree, moltenWhileFree);
    float moveTime = dt - locked - (slowedWhileFree - overlap) * breathReduction -
                           (moltenWhileFree - overlap) * moltenReduction -
                           overlap * std::max(breathReduction, moltenReduction);
    e.breathSlowLeft -= slowed;
    const bool rooted=soulShackled(e.id);
    if (rooted) moveTime=0.f;
    if(onDefenseMap() && e.terrainShift>0.f && !e.defenseHunter) {
        const float step=std::min(dt,e.terrainShift);
        if (!rooted) e.pos=limitDefenseMap(e.pos+e.terrainVelocity*step,e.radius);
        e.terrainShift-=step;
        moveTime=std::max(0.f,moveTime-step);
    }
    if(onDefenseMap() && e.terrainSlow>0.f && !e.defenseHunter) {
        const float fraction=std::min(dt,e.terrainSlow)/dt;
        moveTime*=1.f-.25f*fraction;
        e.terrainSlow=std::max(0.f,e.terrainSlow-dt);
    }
    if (e.stun > 0.f) {
        e.stun -= dt;
        return false;
    }
    if (e.riftboltLock > 0.f || (locked > 0.f && locked >= dt) || twinShearCarries(e.id)) return false;
    dt -= locked;
    e.attackCd -= dt;
    if (e.castTimer > 0.f) {
        e.castTimer -= dt;
        // T8 lunge: 예고 끝 lungeDash 초 동안 보여 준 자리로 달려든다
        if (rooted) e.lungeDash=0.f;
        if (e.lungeDash > 0.f && e.castTimer < e.lungeDash) {
            const float p = std::clamp(1.f - std::max(0.f, e.castTimer) / e.lungeDash, 0.f, 1.f);
            e.pos = e.lungeFrom + (e.lungeTo - e.lungeFrom) * p;
            if (e.castTimer <= 0.f) e.lungeDash = 0.f;
        }
        return false;
    }
    if (defenseCombat_ && !onDefenseMap() && (e.defenseRush || !dragon_.alive || e.pos.x<dragon_.pos.x-e.radius)) {
        e.pos.x-=e.speed*moveTime;
        e.facing=-1.f;
        return false;
    }
    if (!dragon_.alive && !onDefenseMap()) return false;

    const EnemyDef& ed = enemyDef(e.kind);
    if (ed.phase2 && !e.phase2 && e.hp < e.maxHp * 0.5f) {
        e.phase2 = true;
        addText(ed.name + "이(가) 분노했다!", e.pos - Vec2{0.f, 90.f}, 0xFFFF7070, 20.f, 1.6f);
        EnemyKind add;
        if (!e.spawnedAdds && ed.summonCount > 0 && enemyFromKey(ed.summonKey, add)) {
            e.spawnedAdds = true;
            // spawnEnemy 가 enemies_ 를 재할당하면 e 는 그 자리에서 무효가 된다.
            // 소환 좌표의 기준점은 반드시 먼저 복사해 둔다 (두 번째 소환이 해제된 메모리를 읽었다).
            const Vec2 origin = e.pos;
            const int count = ed.summonCount;
            const int summonLevel = ed.summonLevel;
            const int lane=e.defenseLane;
            const float laneOffset=e.defenseLaneOffset;
            // 아래 spawnEnemy 는 enemies_ 를 재할당할 수 있다. 루프가 끝나면 바로 return
            // 하므로 범위 for 의 반복자는 다시 쓰이지 않고, 좌표·횟수도 위에서 복사해 두었다.
            // 이 셋이 동시에 성립해야 안전하다.
            for (int i = 0; i < count; ++i) {
                float dy = -80.f + 160.f * (count == 1 ? 0.5f : static_cast<float>(i) / (count - 1));
                // cppcheck-suppress invalidContainerLoop
                if(defenseCombat_ && defenseSpawnSlots_<=0) {
                    pendingSplits_.push_back({add,summonLevel,origin,count-i,0,EnemyKind{},lane,laneOffset});
                    break;
                }
                if(defenseCombat_) --defenseSpawnSlots_;
                // Place summoned adds behind their parent on either approach, then rejoin the road.
                const float back=lane==0 || lane==3?120.f:-120.f;
                auto& child=spawnEnemy(add,summonLevel,bounds_.clampPoint(origin+Vec2{back,dy},40.f));
                child.defenseLane=lane;child.defenseLaneOffset=laneOffset;
            }
            return true;  // 벡터가 재할당되었을 수 있으므로 이번 프레임은 여기서 멈춘다
        }
    }

    Vec2 to = dragon_.pos - e.pos;
    float dist = to.length();
    if (std::fabs(to.x) > 4.f) e.facing = to.x > 0.f ? 1.f : -1.f;
    // 몬스터도 몸집이 커지면 닿는 거리가 늘어난다(2026-11-17 사람 결정).
    float attackRange = ed.attackRange * sizeScale_;
    float keepDist = attackRange * ed.keepRatio;
    if (onDefenseMap()) {
        if(e.defenseHunter) {
            if(!dragon_.alive) return false;
            if(dist<=90.f && e.attackCd<=0.f) {
                AttackZone z;
                z.shape=ZoneShape::Circle;z.a=dragon_.pos;z.b=e.pos;z.radius=55.f;
                z.windup=.48f;z.damage=std::max(e.atk,dragon_.stats.maxHp*.35f);
                z.ownerId=e.id;z.defenseHunter=true;z.defenseVictim=e.defenseVictim;
                zones_.push_back(z);
                e.castTimer=e.castTotal=z.windup;
                e.attackCd=1.75f+z.windup;
            } else if(dist>43.f) {
                e.pos=limitDefenseMap(e.pos+to.normalized()*(e.speed*moveTime));
            }
            return false;
        }
        const bool boss=ed.role==EnemyRole::Boss;
        const int lane=e.defenseLane;
        const float side=(lane==0 || lane==3)?1.f:-1.f;
        const bool passed=lane>=0?(e.pos.x-dragon_.pos.x)*side < -e.radius:
                            distance(e.pos,defenseCenter_)+e.radius<distance(dragon_.pos,defenseCenter_);
        const bool sameFront=lane<0 || std::fabs(to.y)<92.f;
        if(dragon_.alive && (boss || (!e.defenseRush && !passed && sameFront)) && dist<=attackRange && e.attackCd<=0.f) {
            enemyAttack(e);
            return false;
        }
        const float gateDist=distance(e.pos,defenseCenter_);
        const float guardRange=boss?170.f:std::max(105.f,attackRange*1.12f);
        const bool engaged=dragon_.alive && !passed && sameFront && !e.defenseRush && dist<guardRange && gateDist>125.f;
        Vec2 next=defenseCenter_;
        if(lane>=0) {
            const float outward=side*(e.pos.x-defenseCenter_.x);
            // Follow the curve with look-ahead, so knockback can displace an enemy without snapping it back.
            next=defenseRoad(defenseCenter_,lane,std::max(7.f,outward-46.f),e.defenseLaneOffset);
        }
        const Vec2 advance=(engaged?dragon_.pos:next)-e.pos;
        const float inner=gateDist<158.f?.68f:1.f;
        if(!engaged || dist>keepDist) e.pos=limitDefenseMap(e.pos+advance.normalized()*(e.speed*moveTime*inner));
        if(std::fabs(advance.x)>2.f) e.facing=advance.x>0.f?1.f:-1.f;
        return false;
    }
    if (dist <= attackRange && e.attackCd <= 0.f) {
        enemyAttack(e);
        return false;
    }
    if (dist > keepDist) e.pos += to.normalized() * (e.speed * moveTime);
    if (e.entering) {
        // 경계 안으로 완전히 들어오면 그때부터 가둔다
        if (bounds_.contains(e.pos.x, e.pos.y)) e.entering = false;
    } else {
        e.pos = bounds_.clampPoint(e.pos, e.radius);
    }
    return false;
}

void World::confineDefenseEnemies() {
    if(!onDefenseMap()) return;
    for(auto& enemy:enemies_) if(enemy.alive)
        enemy.pos=bounds_.clampPoint(enemy.pos,enemy.radius);
}

void World::updateEnemies(float dt) {
    for (Enemy& e : enemies_) {
        // T7: 가장 가까운 살아 있는 드래곤(조작 드래곤 또는 동료)을 노린다
        int target=e.alive?nearestDragonFor(e.pos):-1;
        if(e.alive && onDefenseMap() && e.defenseHunter) {
            const int locked=e.defenseVictim;
            const bool valid=(locked==-1 && dragon_.alive) ||
                (locked>=0 && locked<static_cast<int>(party_.size()) && party_[locked].actor.alive);
            if(valid) target=locked;
            else e.defenseVictim=target;
        }
        if (target >= 0) swapAlly(target);
        const bool stop = updateEnemy(e, dt);
        if (target >= 0) swapAlly(target);
        if (stop) {confineDefenseEnemies();return;}  // enemies_ can grow during a summon
    }
    // 적끼리 겹치지 않게 밀어낸다
    for (size_t i = 0; i < enemies_.size(); ++i) {
        for (size_t j = i + 1; j < enemies_.size(); ++j) {
            Enemy& a = enemies_[i];
            Enemy& b = enemies_[j];
            if (!a.alive || !b.alive) continue;
            // A hunter threads through the main wave instead of pushing its lane open.
            if(onDefenseMap() && a.defenseHunter!=b.defenseHunter) continue;
            Vec2 d = b.pos - a.pos;
            float len = d.length();
            float minD = a.radius + b.radius;
            if (len < minD && len > 0.01f) {
                Vec2 push = d.normalized() * ((minD - len) * 0.5f);
                if (enemyDef(a.kind).role != EnemyRole::Boss && a.riftboltLock <= 0.f && !twinShearCarries(a.id) && !soulShackled(a.id) &&
                    !(a.breathSlowLeft > 0.f && a.breathMoveFactor == 0.f)) a.pos -= push;
                if (enemyDef(b.kind).role != EnemyRole::Boss && b.riftboltLock <= 0.f && !twinShearCarries(b.id) && !soulShackled(b.id) &&
                    !(b.breathSlowLeft > 0.f && b.breathMoveFactor == 0.f)) b.pos += push;
            }
        }
    }
    confineDefenseEnemies(); // Hops, lunges and separation may otherwise cross the playable edge.
}

bool World::strikeDefenseHurricane(Enemy& e,float raw,DragonActor& owner) {
    if (!onDefenseMap()) return false;
    const float before=e.hp;
    if(e.defenseSiege) e.defenseSiegeCracked=true;
    if(!damageEnemy(e,raw,false,false,{},true)) return false;
    owner.defenseDamageDone+=std::max(0.f,before-std::max(0.f,e.hp));
    return true;
}
void World::interruptDefenseHurricaneTarget(Enemy& e) {
    if(!onDefenseMap()) return;
    e.castTimer=e.castTotal=e.lungeDash=0.f;
    e.terrainShift=0.f;
    zones_.erase(std::remove_if(zones_.begin(),zones_.end(),[&](const auto& z) {
        return z.ownerId==e.id;
    }),zones_.end());
}
bool World::damageEnemy(Enemy& e, float raw, bool showNumber, bool detonatesCurse, const MoltenCastRef& molten,bool terrain,bool shackleEcho) {
    if (!e.alive || e.hopping() || !(raw > 0.f) || !std::isfinite(raw)) return false;  // 분열해 날아가는 중에는 맞지 않는다
    const int consumed = !shackleEcho && detonatesCurse && e.curseRemaining > 0.0 ? e.curseStacks : 0;
    const bool exploded = consumed > 0;
    if (exploded) {
        e.curseStacks = 0;
        e.curseRemaining = 0.0;
    }
    float dmg = shackleEcho ? raw : mitigate(raw * (1.f + static_cast<float>(consumed) / kCurseMaxStacks), e.def);
    if(!shackleEcho && e.defenseSiege && !e.defenseSiegeCracked) dmg*=.19f;
    const EnemyDef& edef = enemyDef(e.kind);
    const bool guarded = edef.splitGuard > 0.f && aliveChildren(e.id) > 0;
    if (!shackleEcho && guarded) dmg *= 1.f - edef.splitGuard;  // 분열체가 본체를 지킨다
    if (!(dmg > 0.f) || !std::isfinite(dmg)) return false;
    if (molten) addMoltenPool(molten, e);
    if(onDefenseMap() && !terrain) {
        const int owner=defenseDamageOwner();
        // While executing an ally, dragon_ and its party slot are physically swapped.
        const int slot=owner<0?swappedAlly_:owner;
        DragonActor* credited=owner==swappedAlly_?&dragon_:
            slot>=0 && slot<static_cast<int>(party_.size())?&party_[static_cast<size_t>(slot)].actor:nullptr;
        if(manifestationDamageActor_) credited=manifestationDamageActor_;
        if(credited) credited->defenseDamageDone+=std::max(0.f,std::min(e.hp,dmg));
    }
    const float lostHp=std::clamp(e.hp,0.f,dmg);
    e.hp -= dmg;
    if (!shackleEcho && !soulShackles_.empty()) recordSoulShackleDamage(e,lostHp);
    // 분열: 체력이 정해진 만큼 깎일 때마다(죽는 타격이면 낳지 않는다)
    if (edef.splitEvery > 0.f && edef.splitCount > 0 && e.hp > 0.f) {
        EnemyKind child{};
        if (enemyFromKey(edef.splitKey, child)) {
            if (e.splitNext < 0.f) e.splitNext = e.maxHp * (1.f - edef.splitEvery);
            int guard = 0;
            while (e.hp <= e.splitNext && e.splitNext > 0.f && guard++ < 8) {
                pendingSplits_.push_back({child, std::max(1, e.level - edef.splitLevelDrop), e.pos, edef.splitCount, e.id, e.kind, e.defenseLane, e.defenseLaneOffset});
                e.squashLeft = cfg::kSplitSquashTime;
                e.splitNext -= e.maxHp * edef.splitEvery;
                addText("분열!", e.pos - Vec2{0.f, e.radius + 40.f}, 0xFF8CFF8C, 20.f, 1.0f);
            }
        }
    }
    e.hitFlash = 0.15f;
    if (showNumber) {
        const std::string number = exploded ? "저주 폭발! " + intText(dmg) : intText(dmg);
        addText(number, e.pos - Vec2{0.f, e.radius + 14.f},
                exploded ? 0xFFE4AEFF : guarded ? 0xFF9AA0B4 : kColorDamageToEnemy, exploded ? 19.f : 16.f, 0.8f);
    }
    if (e.hp <= 0.f) {
        e.alive = false;
        e.curseStacks = 0;
        e.curseRemaining = 0.0;
        e.curseZoneCooldown = 0.0;
        events_.push_back({WorldEventType::EnemyKilled, e.kind, e.expReward, e.level,-1,e.defenseLane,e.pos,e.defenseHunter});
        addFx(FxType::Death, e.pos, e.pos, e.radius * 1.6f, 0.5f, 0xFFFFFFFF);
        if (!defenseCombat_) addText("+" + std::to_string(e.expReward) + " EXP", e.pos - Vec2{0.f, e.radius + 34.f}, 0xFFB6E3FF, 14.f, 1.1f);
        if(!terrain) onEnemyKilled(e.pos);  // v1.4 처치 패시브
    }
    return true;
}

void World::strikeDefenseSiegeShock(float hpShare) {
    if(!onDefenseMap()) return;
    damageDragon(dragon_.stats.maxHp*hpShare,true,true);
    for(int k=0;k<static_cast<int>(party_.size());++k) {
        if(!party_[static_cast<size_t>(k)].actor.alive) continue;
        swapAlly(k);
        damageDragon(dragon_.stats.maxHp*hpShare,true,true);
        swapAlly(k);
    }
}
void World::damageDragon(float raw,bool hunter,bool ignoreArmor) {
    DragonActor& d = dragon_;
    if (!d.alive) return;
    const int sector=d.defenseSector;
    if(!hunter && raw>0.f && onDefenseMap() && defenseTerrainGuard(sector) &&
       distance(d.pos,defenseRoad(defenseCenter_,sector,145.f))<=105.f) {
        defenseTerrainGuard_[sector]=false;
        events_.push_back({WorldEventType::TerrainGuard,EnemyKind{},0,0,-1,sector,d.pos,false});
        return;
    }
    float dmg = ignoreArmor?raw:mitigate(raw, d.stats.def);
    if (d.shieldTime > 0.f) dmg *= (1.f - d.shieldPct);
    if (d.guardTime > 0.f) dmg *= cfg::kGuardDamageMul;  // T6 수호의 물약
    d.hp -= dmg;
    d.hitFlash = 0.2f;
    if (!d.carpetCast && !d.procession && (!d.breath || d.breath->inputLock <= 0.f) &&
        (!d.skillCast || !d.skillCast->soulfireCastId)) setDragonAnim(AnimState::Hit, cfg::kAnimHitHold);
    statHitsTaken++;
    addText(intText(dmg), d.pos - Vec2{0.f, 52.f}, kColorDamageToDragon, 20.f, 0.9f);
    addFx(FxType::Hit, d.pos, d.pos, 46.f, 0.25f, kColorDamageToDragon);
    if (d.hp <= 0.f) {
        d.hp = 0.f;
        d.alive = false;
        d.recallAnchor.reset();
        d.recallFlight.reset();
        d.carpetCast.reset();
        d.furnaceGate.reset();
        clearEmberSweep(d);
        d.demonSpire.reset();
        d.flying = false;
        resetSouls();
        d.abyssLedger = {};
        if (d.skillCast && d.skillCast->redLaw) cancelSkillCast(0.f);
        d.breath.reset();
        if (d.skillCast && (d.skillCast->soulfireCastId || d.skillCast->blackwind || d.skillCast->riftbolt)) advanceSkillCast(0.f, true);
        events_.push_back({WorldEventType::DragonDied, EnemyKind{}, 0, 0, swappedAlly_});
        addFx(FxType::Death, d.pos, d.pos, 90.f, 0.9f, speciesDef(d.species).color);
    }
}

int World::hitDragons(const std::function<bool(Vec2, float)>& inside, float damage, CombatMode mode, int maxHits) {
    int hits = 0;
    // T7: 범위 안의 모든 드래곤이 맞는다. 동료는 자동 사냥과 같이 확률로 피한다.
    const auto hit = [&](CombatMode m) {
        DragonActor& d = dragon_;
        if (!d.alive || hits >= maxHits) return;
        const float reach = cfg::kDragonRadius * 0.4f * sizeScale_;
        if (!inside(d.pos, reach)) return;
        ++hits;  // 피해도 맞은 것으로 센다(투사체는 회피한 드래곤에서도 사라진다)
        bool dodged = d.invuln > 0.f;
        // 스킬 수동·자동 모드는 공격마다 확률로 회피한다(무적 보장 없음)
        if (!dodged && m != CombatMode::Direct) dodged = rng_.chance(dragonDodgeChance());
        if (dodged) {
            statDodges++;
            addText("회피!", d.pos - Vec2{0.f, 56.f}, kColorDodge, 20.f, 0.8f);
            addFx(FxType::Dodge, d.pos, d.pos, 50.f, 0.35f, kColorDodge);
            if(speciesDef(d.species).key=="shadow") {
                fx_.back().key="wisp_haste";fx_.back().casterSpecies=d.species;
            }
            return;
        }
        damageDragon(damage);
    };
    hit(mode);
    for (int k = 0; k < static_cast<int>(party_.size()); ++k) {
        swapAlly(k);
        hit(CombatMode::Auto);
        swapAlly(k);
    }
    return hits;
}

bool attackZoneContains(const AttackZone& z, Vec2 p, float reach) {
    switch (z.shape) {
    case ZoneShape::Circle:
        return distance(p, z.a) <= z.radius + reach;
    case ZoneShape::Line:
        return distancePointSegment(p, z.a, z.b) <= z.radius + reach;
    case ZoneShape::Fan: {
        const Vec2 axis = z.b - z.a;
        const float len = axis.length();
        const Vec2 to = p - z.a;
        const float d = to.length();
        if (d > len + reach) return false;
        if (d <= reach) return true;  // 꼭짓점에 붙어 있으면 맞는다
        const float c = (to.x * axis.x + to.y * axis.y) / (d * std::max(0.01f, len));
        // 가장자리에서 닿는 여유(reach)만큼 각도를 넓혀 준다
        const float half = z.arc * 0.5f * 3.14159265f / 180.f + std::asin(std::min(1.f, reach / d));
        return c >= std::cos(std::min(3.14159265f, half));
    }
    }
    return false;
}

void World::resolveZone(const AttackZone& z, CombatMode mode) {
    if(z.defenseHunter) {
        const int victim=z.defenseVictim;
        if(!onDefenseMap() || victim<-1 || victim>=static_cast<int>(party_.size())) return;
        if(victim>=0) swapAlly(victim);
        const auto& d=dragon_;
        if(d.alive && attackZoneContains(z,d.pos,cfg::kDragonRadius*.4f*sizeScale_)) {
            const bool dodged=d.invuln>0.f || (mode!=CombatMode::Direct && rng_.chance(dragonDodgeChance()));
            if(dodged) {
                ++statDodges;addFx(FxType::Dodge,d.pos,d.pos,43.f,.25f,0xFFFFD79B);
            if(speciesDef(d.species).key=="shadow") {
                fx_.back().key="wisp_haste";fx_.back().casterSpecies=d.species;
            }
            } else {
                addFx(FxType::Ring,z.a,z.a,59.f,.26f,0xFFFFAE59);
                damageDragon(z.damage,true);
            }
        }
        if(victim>=0) swapAlly(victim);
        return;
    }
    if (z.shotSpeed > 0.f) {
        // T8 shot: 예고가 끝나면 줄을 따라 투사체가 날아간다(판정은 투사체가 한다)
        EnemyShot shot;
        shot.pos = z.a;
        shot.dir = (z.b - z.a).normalized();
        shot.remain = distance(z.a, z.b);
        shot.speed = z.shotSpeed;
        shot.radius = z.radius;
        shot.damage = z.damage;
        shot.ownerId = z.ownerId;
        if (const Enemy* owner = findEnemy(z.ownerId)) shot.kind = owner->kind;
        enemyShots_.push_back(shot);
        return;
    }
    if (z.shape == ZoneShape::Circle) addFx(FxType::Ring, z.a, z.a, z.radius, 0.25f, 0xFFFF6040);
    else if (z.shape == ZoneShape::Fan) addFx(FxType::Ring, z.a + (z.b - z.a) * 0.5f, z.a, distance(z.a, z.b) * 0.5f, 0.25f, 0xFFFF6040);
    else addFx(FxType::LineBlast, z.a, z.b, z.radius, 0.3f, 0xFFFF6040);
    hitDragons([&](Vec2 p, float reach) { return attackZoneContains(z, p, reach); }, z.damage, mode);
}

void World::updateEnemyShots(float dt, CombatMode mode) {
    for (EnemyShot& s : enemyShots_) {
        if (!s.alive) continue;
        s.t += dt;
        const float step = std::min(s.remain, s.speed * dt);
        const Vec2 from = s.pos;
        s.pos += s.dir * step;
        s.remain -= step;
        const int hits = hitDragons(
            [&](Vec2 p, float reach) { return distancePointSegment(p, from, s.pos) <= s.radius + reach; },
            s.damage, mode, 1);
        if (hits > 0) {
            addFx(FxType::Ring, s.pos, s.pos, s.radius * 2.f, 0.2f, 0xFFFF6040);
            s.alive = false;
        } else if (s.remain <= 0.f) {
            s.alive = false;
        }
    }
    enemyShots_.erase(std::remove_if(enemyShots_.begin(), enemyShots_.end(), [](const EnemyShot& s) { return !s.alive; }),
                      enemyShots_.end());
}

void SoulfireHit::advance(float dt, bool damaged) {
    const bool wasVisible = intensity > 0.f;
    if (damaged) {
        intensity = wasVisible ? std::min(1.f, intensity + dt * (0.5f / 0.08f)) : 0.5f;
        releaseAge = 0.f;
    } else if (intensity > 0.f && dt > 0.f) {
        if (releaseAge == 0.f) releaseStart = intensity;
        releaseAge += dt;
        intensity = releaseStart * std::max(0.f, 1.f - releaseAge / 0.10f);
    }
    if (intensity == 0.f) *this = {};
    else if (wasVisible) loopAge = std::fmod(loopAge + dt, 0.8f);
}

void World::advanceBoneShot(Projectile& shot, BoneShotFlight& flight, float dt) {
    const RectF viewport = projectileViewport_.value_or(bounds_);
    if (!viewport.contains(shot.pos.x, shot.pos.y)) {
        shot.alive = false;
        return;
    }

    const float elapsed = flight.firstStep >= 0.f ? flight.firstStep : dt;
    flight.firstStep = -1.f;
    if (const Enemy* target = findEnemy(shot.targetId)) {
        const Vec2 towardTarget = (target->pos - shot.pos).normalized();
        if (towardTarget.length() > 0.f) flight.aim = towardTarget;
    } else {
        shot.targetId = 0;
    }
    const Vec2 dir = flight.aim;
    float edge = std::numeric_limits<float>::max();
    if (dir.x > 0.f) edge = (viewport.right() - shot.pos.x) / dir.x;
    if (dir.x < 0.f) edge = (viewport.x - shot.pos.x) / dir.x;
    if (dir.y > 0.f) edge = std::min(edge, (viewport.bottom() - shot.pos.y) / dir.y);
    if (dir.y < 0.f) edge = std::min(edge, (viewport.y - shot.pos.y) / dir.y);
    const float limit = std::min(flight.remaining, edge);
    const float step = std::min(limit, shot.speed * elapsed);
    if (step > 0.f) {
        // This flight can belong to a party member rather than the primary actor.
        const SpeciesDef& species=speciesDef(shot.casterSpecies.value_or(dragon_.species));
        if(shot.skill<0 || shot.skill>=static_cast<int>(species.skills.size())) {
            shot.alive=false;
            return;
        }
        const SkillDef& skill=species.skills[shot.skill];
        for (Enemy& enemy : enemies_) {
            if (!enemy.alive || std::find(flight.hitIds.begin(), flight.hitIds.end(), enemy.id) != flight.hitIds.end())
                continue;
            const Vec2 offset = enemy.pos - shot.pos;
            const float along = offset.x * dir.x + offset.y * dir.y;
            const float across = offset.x * dir.y - offset.y * dir.x;
            const float radius = scaledBody(enemy.radius, flight.scale);
            const float halfChordSquared = radius * radius - across * across;
            if (halfChordSquared < 0.f) continue;
            const float halfChord = std::sqrt(halfChordSquared);
            const float contact = std::max(0.f, along - halfChord);
            if (contact > step || along + halfChord < 0.f) continue;

            flight.hitIds.push_back(enemy.id);
            if (shot.targetId == enemy.id) shot.targetId = 0;
            const Vec2 at = shot.pos + dir * contact;
            addFx(FxType::Hit, at, at, enemy.radius * 2.6f * flight.scale, kBoneShotImpactDuration, species.color);
            Fx& impact = fx_.back();
            impact.key = skill.fxImpact;
            impact.casterSpecies=shot.casterSpecies;
            impact.inFront = true;
            damageEnemy(enemy, shot.damage);
        }
    }
    shot.pos += dir * step;
    shot.t += step / shot.speed;
    flight.remaining -= step;
    shot.alive = step < limit;
}

bool World::recallLandingClear(Vec2 pos) const {
    return std::none_of(enemies_.begin(), enemies_.end(), [&](const Enemy& enemy) {
        return enemy.alive && !enemy.hopping() && distance(enemy.pos, pos) <
            scaledBody(enemy.radius, sizeScale_) + cfg::kDragonRadius;
    });
}

std::optional<Vec2> World::recallLanding(Vec2 from, Vec2 to) const {
    for (float fraction : {1.f, .8f, .6f, .4f, .2f}) {
        const Vec2 point = clampDragonPosition(from + (to - from) * fraction);
        if (distance(point, from) < demonRecall::minimumTravel * sizeScale_) break;
        if (recallLandingClear(point)) return point;
    }
    return std::nullopt;
}

void World::advanceRecall(float dt) {
    using namespace demonRecall;
    auto& d = dragon_;
    if (!d.recallFlight) return;
    if (!d.alive || d.held) { d.recallFlight.reset(); return; }
    auto& route = *d.recallFlight;
    route.elapsed += std::max(0.f, dt);
    d.moving = false;
    constexpr float eps = .00001f;
    if (!route.flightChecked && route.elapsed + eps >= flightStart) {
        route.flightChecked = true;
        if(onDefenseMap()) route.to=clampDragonPosition(route.to);
        // Once the visible wind launches, keep its destination fixed. If occupied later,
        // cancel safely at the source rather than silently moving the destination portal.
        const auto target = route.returning
            ? (recallLandingClear(route.to) ? std::optional<Vec2>(route.to) : std::nullopt)
            : recallLanding(route.from, route.to);
        if (!target) { d.recallFlight.reset(); return; }
        route.to = *target;
    }
    if (!route.gateChecked && route.elapsed + eps >= gateArrival) {
        if (!recallLandingClear(route.to)) { d.recallFlight.reset(); return; }
        route.gateChecked = true;
    }
    if (!route.emerged && route.elapsed + eps >= emerge) {
        if (!recallLandingClear(route.to)) { d.recallFlight.reset(); return; }
        route.emerged = true;
        d.pos = route.to;
    }
    if (route.elapsed + eps >= finish) {
        const auto& skill = speciesDef(d.species).skills[static_cast<size_t>(route.skill)];
        if (!route.returning)
            d.recallAnchor = DemonRecallAnchor{route.skill, route.from, 0.f, skill.duration, route.scale, route.manual};
        d.recallFlight.reset();
        setDragonAnim(AnimState::Idle, 0.f);
    }
}

void World::controlDragon(float dt, CombatMode mode, const PlayerInput& in, bool ultimateInput) {
    DragonActor& d = dragon_;
    // 전투 중에는 자동 행동(날기)을 쓰지 않는다. 적이 없어 wander가 돌면 그 안에서 다시 켜진다.
    d.flying = d.carpetCast.has_value();
    advanceReforge(dt);
    const bool carpetAlreadyActive = d.carpetCast.has_value();
    if (d.recallAnchor) {
        d.recallAnchor->elapsed += std::max(0.f, dt);
        if (!d.alive || d.held || d.recallAnchor->elapsed + 1e-6f >= d.recallAnchor->duration)
            d.recallAnchor.reset();
    }
    // 타이머
    d.basicCd = std::max(0.f, d.basicCd - dt);
    const float cdStep = dt * (d.swiftTime > 0.f ? cfg::kSwiftCdMul : 1.f);  // T6 신속의 물약
    for (float& c : d.skillCd) c = std::max(0.f, c - cdStep);
    d.dodgeCd = std::max(0.f, d.dodgeCd - dt);
    d.invuln = std::max(0.f, d.invuln - dt);
    d.hitFlash = std::max(0.f, d.hitFlash - dt);
    if (d.shieldTime > 0.f) d.shieldTime -= dt;
    if (d.hasteTime > 0.f) d.hasteTime -= dt;
    d.furyTime = std::max(0.f, d.furyTime - dt);
    d.guardTime = std::max(0.f, d.guardTime - dt);
    d.swiftTime = std::max(0.f, d.swiftTime - dt);
    if(onDefenseMap() && d.defenseHurricane) {
        if(d.alive && d.stats.regen>0.f) d.hp=std::min(d.stats.maxHp,d.hp+d.stats.regen*dt);
        setDragonAnim(d.moving?AnimState::Move:AnimState::Idle,0.f);
        return;
    }

    if (d.recallFlight) {
        if (d.alive && d.stats.regen > 0.f) d.hp = std::min(d.stats.maxHp, d.hp + d.stats.regen * dt);
        advanceRecall(dt);
        return;
    }

    if (mode == CombatMode::Direct && in.dodge && d.dodgeCd <= 0.f && d.procession)
        cancelProcession();
    const auto& activeProcession = d.procession;
    const float windupLeft = activeProcession && activeProcession->launched == 0
        ? std::max(0.f, ProcessionCast::firstLaunch - activeProcession->elapsed) : 0.f;
    const float soulfireLock = d.skillCast && d.skillCast->soulfireCastId &&
        !(mode == CombatMode::Direct && in.dodge && d.dodgeCd <= 0.f && !d.skillCast->hitDone)
        ? d.skillCast->lockTime - d.skillCast->elapsed : 0.f;
    const float moveDt = std::max(0.f, dt - std::max(windupLeft, soulfireLock));
    advanceProcession(dt);
    if (d.furnaceGate) d.furnaceGate->elapsed += dt;
    const bool mobileBreath = d.breath &&
        speciesDef(d.species).skills[static_cast<size_t>(d.breath->skill)].usesFurnaceBreath();
    if (!mobileBreath) advanceBreath(dt);
    if (mode == CombatMode::Direct && in.dodge && d.dodgeCd <= 0.f && d.skillCast &&
        (d.skillCast->soulfireCastId || (d.skillCast->redLaw && d.skillCast->redLaw->pulses == 0)) && !d.skillCast->hitDone)
        cancelSkillCast(cfg::kSkillCastCancelCooldown);
    if (mode != CombatMode::Auto && d.skillCast && d.skillCast->boneShotBasic) {
        for (int slot = 0; slot < kSkillSlots; ++slot) {
            if (in.skill[slot] && slotSkill(slot) == d.skillCast->skill) {
                cancelSkillCast(0.f);
                break;
            }
        }
    }
    if (!d.skillCast || (!d.skillCast->blackwind && !d.skillCast->riftbolt && !d.skillCast->redLaw && !d.skillCast->shadowEcho)) advanceSkillCast(dt);
    if (d.alive && d.stats.regen > 0.f) d.hp = std::min(d.stats.maxHp, d.hp + d.stats.regen * dt);
    // 2026-11-18: 타격 전 직접 조작 회피는 시전을 끊고 회피한다(쿨타임 일부 반환).
    if (mode == CombatMode::Direct && in.dodge && d.dodgeCd <= 0.f && d.skillCast &&
        !d.skillCast->redLaw && !d.skillCast->shadowEclipse && (!d.skillCast->shadowEcho || d.skillCast->elapsed < shadowEcho::depart) && !d.skillCast->hitDone)
        cancelSkillCast(cfg::kSkillCastCancelCooldown);
    if (d.riftLash && !d.riftLash->hit && mode == CombatMode::Direct && in.dodge && d.dodgeCd <= 0.f) {
        d.riftLash.reset();
        if (d.anim == AnimState::Attack) d.animHold = 0.f;
    }
    const bool plantingRift = d.riftLash && !d.riftLash->hit;
    if (d.alive && ultimateInput && !plantingRift) castUltimate(false);
    const auto& procession = d.procession;
    const bool preparingProcession = procession && procession->launched == 0;
    if (plantingRift || (d.emberSweep && d.emberSweep->elapsed < emberSweep::poseEnd)) {
        d.moving = false;
    } else if (!carpetAlreadyActive && d.alive && !preparingProcession &&
               (!d.breath || d.breath->elapsed >= d.breath->inputLock) && !skillCastLocked()) {
        if (mode == CombatMode::Direct) {
            if (in.dodge && d.dodgeCd <= 0.f && d.dashTime <= 0.f) {
                Vec2 dir{in.moveX, in.moveY};
                if (dir.length() < 0.01f) dir = d.facing;
                dir = dir.normalized();
                d.dashVel = dir * (cfg::kDodgeDistance / cfg::kDodgeDuration);
                d.dashTime = cfg::kDodgeDuration;
                d.invuln = std::max(d.invuln, cfg::kDodgeInvuln);
                d.dodgeCd = cfg::kDodgeCooldown;
                addFx(FxType::Dash, d.pos, d.pos + dir * cfg::kDodgeDistance, cfg::kDragonRadius, 0.3f, 0xFFDDF6FF);
            }
            moveDragon(moveDt, {in.moveX, in.moveY}, 1.f);
        } else {
            // 스킬 수동에서는 방향키로 직접 밀 수 있다. 자동은 손대지 않는다.
            dragonAi(moveDt, mode == CombatMode::Auto && !d.procession, in, mode == CombatMode::SkillManual);
        }
        if (d.dashTime > 0.f) d.dashTime -= moveDt;

        if (mode != CombatMode::Auto && !d.procession) {
            // v1.4: 키 1~4는 장착 칸이다. 빈 칸을 누르면 아무 일도 일어나지 않는다.
            for (int slot = 0; slot < kSkillSlots; ++slot) {
                if (!in.skill[slot]) continue;
                int i = slotSkill(slot);
                if (i < 0) {
                    addText("빈 칸", d.pos - Vec2{0.f, 60.f}, 0xFFCCCCCC, 14.f, 0.6f);
                    continue;
                }
                castSkill(i, false, Vec2{in.moveX, in.moveY});
            }
        }
        if (!d.procession && !d.recallFlight) basicAttack(dt);
    }
    if (d.riftLash && d.riftLash->hit && d.riftLash->casterPose &&
        (d.moving || d.dashTime > 0.f || d.breath || d.skillCast || d.skillMotion >= 0)) {
        d.riftLash->casterPose = false;
        if (d.anim == AnimState::Attack && d.skillMotion < 0 && !d.breath && !d.skillCast) d.animHold = 0.f;
    }
    advanceSteelAttack(dt);
    advanceCoreOverheat(dt);
    advanceHeatBladeStorm(dt);
    if (mobileBreath) advanceBreath(dt);
    if (carpetAlreadyActive)
        advanceCarpetCast(dt, mode == CombatMode::Auto ? Vec2{} : Vec2{in.moveX, in.moveY});
}

bool World::twinShearCarries(int enemyId) const {
    return std::any_of(twinShears_.begin(),twinShears_.end(),[&](const TwinShearZone& z) {
        return z.elapsed < demonTwinShear::meetTime &&
            std::any_of(z.carried.begin(),z.carried.end(),[&](const TwinShearCarry& target) {
                return target.enemyId==enemyId;
            });
    });
}

void World::advanceTwinShears(float dt) {
    using namespace demonTwinShear;
    if (!(dt > 0.f) || twinShears_.empty()) return;
    for (TwinShearZone& shear : twinShears_) {
        const DamageScope credit(defenseDamageOverride_,shear.defenseOwner);
        const float age=shear.elapsed;
        shear.elapsed=std::min(age+dt,duration);
        if (age>=meetTime) continue;
        for (Enemy& enemy : enemies_) {
            if (!enemy.alive || enemy.hopping() ||
                std::find(shear.struck.begin(),shear.struck.end(),enemy.id)!=shear.struck.end()) continue;
            const Vec2 relative=furnaceFoot(enemy)-shear.center;
            float impact=2.f;
            int hitSide=0;
            // Both advancing bands are monotonic. Find the first contact even in a long update.
            for (int side : {-1,1}) {
                if(!swept(relative.x,relative.y,shear.span,age,shear.elapsed,side,shear.facingLeft)) continue;
                float lo=std::max(age,start(side,shear.facingLeft)), hi=std::min(shear.elapsed,meetTime);
                const float at=(relative.x*static_cast<float>(side))+shear.span*halfWidthRatio;
                for(int i=0;i<13;++i) {
                    const float mid=(lo+hi)*.5f;
                    if(shear.span*(1.f-progress(mid,side,shear.facingLeft))<=at) hi=mid;
                    else lo=mid;
                }
                if(hi<impact) { impact=hi; hitSide=side; }
            }
            if (!hitSide) continue;
            shear.struck.push_back(enemy.id);
            if (!damageEnemy(enemy,shear.damage)) continue;
            if (shear.playerOrigin) recordDelayedAbyssHit(shear.skillIndex,shear.credited,shear.defenseOwner);
            // A second cast can hit once of its own but cannot take over an existing pull.
            if (enemy.alive && !twinShearCarries(enemy.id)) {
                enemy.lungeDash=0.f;
                shear.carried.push_back({enemy.id,hitSide,progress(impact,hitSide,shear.facingLeft),relative});
            }
        }
    }
    for(TwinShearZone& shear:twinShears_) {
        for(const auto& capture:shear.carried) {
            Enemy* enemy=findEnemy(capture.enemyId);
            if(!enemy || enemy->hopping()) continue;
            const float remaining=1.f-progress(shear.elapsed,capture.side,shear.facingLeft);
            const float release=shear.elapsed>=meetTime ? 0.f :
                std::clamp(remaining/std::max(.0001f,1.f-capture.contactProgress),0.f,1.f);
            const Vec2 foot=shear.center+capture.footOffset*release;
            enemy->pos=bounds_.clampPoint({foot.x,foot.y-enemy->radius},enemy->radius);
        }
        if(shear.elapsed>=meetTime) shear.carried.clear();
    }
    twinShears_.erase(std::remove_if(twinShears_.begin(),twinShears_.end(),
        [](const TwinShearZone& shear) { return shear.elapsed>=duration; }),twinShears_.end());
}

#include "WorldDemonSpire.inl"

void World::advanceSkyRifts(float dt) {
    if (dt <= 0.f || skyRifts_.empty()) return;
    for (SkyRiftZone& rift : skyRifts_) {
        const DamageScope credit(defenseDamageOverride_,rift.defenseOwner);
        const float end = std::min(rift.elapsed + dt, rift.duration);
        const float activeEnd = rift.duration - demonSkyRift::closeTime;
        // Split at the exact pulse boundaries so a slow frame never loses a pulse.
        auto moveUntil = [&](float next) {
            const float begin = std::max(rift.elapsed, demonSkyRift::openTime);
            const float stop = std::min(next, activeEnd);
            rift.elapsed = next;
            if (stop <= begin) return;
            Enemy* target = rift.targetId != 0 ? findEnemy(rift.targetId) : nullptr;
            if (target && (!target->alive || target->hopping() ||
                distance(furnaceFoot(*target), rift.center) > rift.search * demonSkyRift::releaseMultiplier))
                target = nullptr;
            if (!target) {
                float best = rift.search;
                for (Enemy& enemy : enemies_) {
                    if (!enemy.alive || enemy.hopping()) continue;
                    const float dist = distance(furnaceFoot(enemy), rift.center);
                    if (dist > best) continue;
                    if (!target || dist < best || (dist == best && enemy.id < target->id)) {
                        best = dist;
                        target = &enemy;
                    }
                }
            }
            const int oldTarget = rift.targetId;
            rift.targetId = target ? target->id : 0;
            auto& history = rift.targetHistory;
            if (!target) {
                rift.velocity = {};
                history.clear();
                return;
            }
            const Vec2 destination = bounds_.clampPoint(furnaceFoot(*target), 0.f);
            if (rift.targetId != oldTarget || history.empty()) {
                history.clear();
                history.push_back({begin,destination});
            }
            history.push_back({stop,destination});
            const float scale = rift.scale;
            // Delayed target history and bounded acceleration keep the entire
            // vertical column together and let it brake naturally on reversals.
            for (float now=begin; now<stop; ) {
                const float h=std::min(demonSkyRift::steeringStep,stop-now);
                now=std::min(stop,now+demonSkyRift::steeringStep);
                const float sampleTime=now-demonSkyRift::trackingDelay;
                while (history.size()>1 && history[1].time<=sampleTime) history.pop_front();
                Vec2 aim=history.front().foot;
                if (history.size()>1 && sampleTime>history.front().time) {
                    const auto& a=history[0]; const auto& b=history[1];
                    const float blend=std::clamp((sampleTime-a.time)/std::max(.0001f,b.time-a.time),0.f,1.f);
                    aim+=(b.foot-a.foot)*blend;
                }
                const Vec2 delta=aim-rift.center;
                const float gap=delta.length();
                const float slack=std::max(0.f,gap-demonSkyRift::trackingSlack*scale);
                const float vmax=std::min(demonSkyRift::followSpeed*scale,
                    std::sqrt(2.f*demonSkyRift::acceleration*scale*slack));
                const Vec2 desired=delta.normalized()*vmax;
                const bool brake=desired.x*rift.velocity.x+desired.y*rift.velocity.y<0.f ||
                                 vmax<rift.velocity.length();
                const Vec2 dv=desired-rift.velocity;
                const float change=(brake ? demonSkyRift::braking : demonSkyRift::acceleration)*scale*h;
                rift.velocity+=dv*std::min(1.f,change/std::max(.0001f,dv.length()));
                const Vec2 advance=rift.center+rift.velocity*h;
                rift.center=bounds_.clampPoint(advance,0.f);
                if (rift.center.x!=advance.x) rift.velocity.x=0.f;
                if (rift.center.y!=advance.y) rift.velocity.y=0.f;
            }
        };
        while (rift.nextPulse <= end && rift.nextPulse < activeEnd) {
            moveUntil(rift.nextPulse);
            for (Enemy& enemy : enemies_) {
                if (!enemy.alive || enemy.hopping()) continue;
                const Vec2 delta = furnaceFoot(enemy) - rift.center;
                if (demonSkyRift::inside(delta.x, delta.y, rift.radius) && damageEnemy(enemy, rift.damage, false))
                    recordDelayedAbyssHit(rift.abyssSkill, rift.abyssCredited,rift.defenseOwner);
            }
            rift.nextPulse += demonSkyRift::interval;
        }
        moveUntil(end);
    }
    skyRifts_.erase(std::remove_if(skyRifts_.begin(), skyRifts_.end(),
        [](const SkyRiftZone& rift) { return rift.elapsed >= rift.duration; }), skyRifts_.end());
}

void World::updateCombat(float dt, CombatMode mode, const PlayerInput& in) {
    currentMode_ = mode;
    DragonActor& d = dragon_;
    for (Enemy& enemy : enemies_) {
        enemy.curseRemaining = std::max(0.0, enemy.curseRemaining - dt);
        enemy.curseZoneCooldown = std::max(0.0, enemy.curseZoneCooldown - dt);
        if (enemy.curseRemaining == 0.0) enemy.curseStacks = 0;
    }

    const bool ultimateInput = std::exchange(ultimateRequested_, false) || (mode != CombatMode::Auto && in.ultimate);
    controlDragon(dt, mode, in, ultimateInput);
    // T7: 동료는 자동 사냥과 같은 AI 로 싸운다(dragon_ 자리에 잠깐 바꿔 넣는다)
    for (int k = 0; k < static_cast<int>(party_.size()); ++k) {
        if (!party_[static_cast<size_t>(k)].actor.alive) continue;
        swapAlly(k);
        controlDragon(dt, CombatMode::Auto, PlayerInput{}, false);
        swapAlly(k);
    }

    updateEnemies(dt);
    // Demon delayed strikes sample actual positions after movement.
    if (!d.defenseHurricane && d.skillCast && (d.skillCast->blackwind || d.skillCast->riftbolt || d.skillCast->redLaw || d.skillCast->shadowEcho)) advanceSkillCast(dt);
    for (int k = 0; k < static_cast<int>(party_.size()); ++k) {
        const auto& member = party_[static_cast<size_t>(k)].actor;
        if (member.defenseHurricane || !member.skillCast || (!member.skillCast->blackwind && !member.skillCast->riftbolt && !member.skillCast->shadowEcho &&
                               !(defenseCombat_ && member.skillCast->redLaw))) continue;
        swapAlly(k);
        advanceSkillCast(dt);
        swapAlly(k);
    }
    for (auto& e : enemies_) advanceWingBurn(e, dt);
    advanceMoltenDeposit(dt);
    if(!d.defenseHurricane) {resolveFurnaceGate(dt);advanceEmberSweep(dt);}
    for (int k = 0; k < static_cast<int>(party_.size()); ++k) {
        const auto& actor=party_[static_cast<size_t>(k)].actor;
        if (actor.defenseHurricane || (!actor.furnaceGate && !actor.emberSweep)) continue;
        swapAlly(k);
        resolveFurnaceGate(dt);
        advanceEmberSweep(dt);
        swapAlly(k);
    }

    advanceSkyRifts(dt);
    advanceTwinShears(dt);
    advanceSoulShackles(dt);
    advanceManifestations(dt);

    // 공격 예고 판정
    for (AttackZone& z : zones_) z.t += dt;
    std::vector<AttackZone> keep;
    keep.reserve(zones_.size());
    std::vector<AttackZone> fire;
    for (const AttackZone& z : zones_) {
        if (!findEnemy(z.ownerId)) continue;  // 시전자가 죽으면 취소
        if (z.t >= z.windup) fire.push_back(z);
        else keep.push_back(z);
    }
    zones_.swap(keep);
    for (const AttackZone& z : fire) resolveZone(z, mode);
    updateEnemyShots(dt, mode);
    advanceDemonSpire(d, dt);
    for (size_t i=0;i<party_.size();++i) {
        const DamageScope credit(defenseDamageOverride_,static_cast<int>(i));
        advanceDemonSpire(party_[i].actor,dt);
    }
    advanceRiftLash(dt);
    for (int k = 0; k < static_cast<int>(party_.size()); ++k) {
        if (!party_[static_cast<size_t>(k)].actor.riftLash) continue;
        swapAlly(k);
        advanceRiftLash(dt);
        swapAlly(k);
    }

    // 투사체
    for (Projectile& p : projectiles_) {
        const DamageScope credit(defenseDamageOverride_,p.defenseDamageOwner);
        const ManifestationCredit spiritCredit(manifestationDamageActor_,
            p.manifested?manifestationOwner(p.defenseDamageOwner):nullptr);
        if (p.wingGust) {
            advanceWingGust(p, dt);
            continue;
        }
        if (p.shatterburst) {
            advanceShatterburst(p, dt);
            continue;
        }
        if (p.carpetBomb) {
            advanceCarpetFlight(p, dt);
            continue;
        }
        if (p.heatBlade) {
            advanceHeatBladeFlight(p, dt);
            continue;
        }
        if (p.steelBasic) {
            advanceSteelBasicFlight(p, dt);
            continue;
        }
        if (p.boneShot) {
            advanceBoneShot(p, *p.boneShot, dt);
            continue;
        }
        if (p.cleave) {
            CleaveFlight& blade = *p.cleave;
            const float elapsed = blade.firstStep >= 0.f ? blade.firstStep : dt;
            blade.firstStep = -1.f;
            const float step = std::clamp(kCleaveFlight - p.t, 0.f, elapsed);
            const Vec2 next = p.pos + Vec2{blade.direction * p.speed * step, 0.f};
            for (Enemy& e : enemies_) {
                if (step == 0.f || !e.alive || distancePointSegment(e.pos, p.pos, next) >
                        blade.radius + scaledBody(e.radius, sizeScale_) ||
                    std::find(blade.hitIds.begin(), blade.hitIds.end(), e.id) != blade.hitIds.end()) continue;
                blade.hitIds.push_back(e.id);
                const auto& skills=speciesDef(p.casterSpecies.value_or(d.species)).skills;
                if(p.skill<0 || p.skill>=static_cast<int>(skills.size())) continue;
                const SkillDef& skill=skills[p.skill];
                const float targetHeight = e.radius * 2.6f * sizeScale_;
                const Vec2 contact{e.pos.x, e.pos.y + e.radius - (240.f / 256.f - 0.5f) * targetHeight};
                addFx(FxType::CleaveImpact, contact, contact + Vec2{blade.direction, 0.f},
                      targetHeight, kCleaveImpactDuration, 0);
                fx_.back().key = skill.fx;
                damageEnemy(e, p.damage);
            }
            p.pos = next;
            p.t += elapsed;
            p.alive = p.t < kCleaveFlight + kCleaveTail;
            continue;
        }
        Enemy* t = findEnemy(p.targetId);
        if (!t) {
            p.alive = false;
            continue;
        }
        Vec2 to = t->pos - p.pos;
        const float flightDt = p.furnace && p.furnace->firstStep >= 0.f
            ? std::exchange(p.furnace->firstStep, -1.f) : dt;
        const float step = p.furnace ? std::min(p.speed * flightDt, p.furnace->remaining) : p.speed * dt;
        if (to.length() <= step + t->radius * 0.6f) {
            if (p.furnace) {
                const SpeciesDef& sp = speciesDef(p.furnace->species);
                const SkillDef& skill = sp.skills[static_cast<size_t>(p.skill)];
                const Vec2 center = t->pos;
                for (Enemy& enemy : enemies_) {
                    if (!enemy.alive) continue;
                    if (enemy.id == p.targetId) damageEnemy(enemy, p.damage, true, false, p.molten);
                    else if (distance(enemy.pos, center) <= skillRadius(skill))
                        damageEnemy(enemy, p.damage * skill.extra, true, false, p.molten);
                }
                addFx(FxType::Ring, center, center, 200.f * sizeScale_, skill.duration, sp.color);
                fx_.back().key = skill.fxImpact;
                fx_.back().t = -dt;
                p.alive = false;
                continue;
            }
            if (p.appliesCurse) applyCurse(*t);
            if (p.skill < 0 && t->curseStacks > 0 && speciesDef(p.casterSpecies.value_or(d.species)).key == "revenant")
                t->curseRemaining = kCurseDuration;
            damageEnemy(*t, p.damage);
            // 2026-11-17: fx_impact 를 적은 스킬이면 그 시트를, 아니면 전처럼 도형을 띄운다.
            const SpeciesDef& psp = speciesDef(p.casterSpecies.value_or(d.species));
            const SkillDef* ps = (p.skill >= 0 && p.skill < static_cast<int>(psp.skills.size()))
                                     ? &psp.skills[static_cast<size_t>(p.skill)] : nullptr;
            if(ps && psp.key=="shadow" && ps->motion=="moon_spike") {
                const float reach=skillRadius(*ps);
                for(Enemy& other:enemies_) {
                    if(!other.alive || other.id==p.targetId || other.hopping() || distance(other.pos,t->pos)>reach) continue;
                    if(damageEnemy(other,p.damage*ps->extra) && other.alive &&
                       enemyDef(other.kind).role!=EnemyRole::Boss &&
                       (other.breathSlowLeft<=0.f || other.breathMoveFactor>=.68f)) {
                        other.breathMoveFactor=.68f;
                        other.breathSlowLeft=std::max(other.breathSlowLeft,.8f);
                    }
                }

            }
            if (psp.key=="shadow" && (p.skill<0 || ps)) {
                addFx(FxType::Hit,t->pos,t->pos,ps && ps->motion=="moon_spike"?skillRadius(*ps):24.f,.29f,psp.color);
                fx_.back().key="moon_spike_impact";
                fx_.back().casterSpecies=p.casterSpecies.value_or(d.species);
            } else if (ps && !ps->fxImpact.empty()) {
                SkillDef hit = *ps;
                hit.fx = ps->fxImpact;  // 맞는 순간용 시트로 바꿔 띄운다
                addSkillFx(hit, FxType::Hit, t->pos, t->pos, p.big ? 40.f : 24.f, 0.2f, psp.color);
            } else {
                addFx(FxType::Hit, t->pos, t->pos, p.big ? 40.f : 24.f, 0.2f, psp.color);
            }
            p.alive = false;
        } else {
            p.pos += to.normalized() * step;
            p.t += flightDt;  // 따라다니는 효과 그림의 재생 시간
            if (p.furnace) {
                p.furnace->remaining -= step;
                p.alive = p.furnace->remaining > 0.f && projectileFlightBounds().contains(p.pos.x, p.pos.y);
            }
        }
    }
    projectiles_.erase(std::remove_if(projectiles_.begin(), projectiles_.end(), [](const Projectile& p) { return !p.alive; }),
                       projectiles_.end());

    // 지속 피해 장판
    std::vector<std::pair<const DotZone*, float>> trail;
    for (DotZone& z : dots_) {
        const DamageScope credit(defenseDamageOverride_,z.defenseDamageOwner);
        const ManifestationCredit spiritCredit(manifestationDamageActor_,
            z.manifested?manifestationOwner(z.defenseDamageOwner):nullptr);
        if (z.bloodseal) {
            auto& seal = *z.bloodseal;
            z.remaining = std::max(0.f, z.remaining - dt);
            if (z.remaining < 1.e-6f) z.remaining = 0.f;
            const float age = z.duration - z.remaining;
            while (seal.nextPulse < demonBloodseal::pulses.size() &&
                   age + 1.e-6f >= demonBloodseal::pulses[seal.nextPulse]) {
                ++seal.nextPulse;
                seal.hits.clear();
                // A pulse uses current foot positions, never the original target list.
                for (Enemy& e : enemies_) {
                    if (!e.alive || e.hopping()) continue;
                    const Vec2 foot = furnaceFoot(e);
                    if (!demonBloodseal::inside(foot.x - z.pos.x, foot.y - z.pos.y, z.radius)) continue;
                    seal.hits.push_back(foot);
                    if (damageEnemy(e, seal.pulseDamage)) recordDelayedAbyssHit(seal.abyssSkill, seal.abyssCredited,seal.defenseOwner);
                }
            }
            continue;
        }
        float damageDt = dt;
        if (z.soulfireCastId) {
            if (!d.alive) {
                z.remaining = 0.f;
                continue;
            }
            damageDt = std::clamp(dt - z.startDelay, 0.f, z.remaining);
            z.startDelay = 0.f;
            if (damageDt <= 0.f) continue;
            z.remaining -= damageDt;
            trail.emplace_back(&z, damageDt);
            continue;
        }
        z.remaining -= damageDt;
        for (Enemy& e : enemies_) {
            if (e.alive && distance(e.pos, z.pos) <= z.radius + e.radius * 0.5f) {
                if (z.appliesCurse && dt > 0.f && z.remaining >= 0.f && e.curseZoneCooldown == 0.0) {
                    applyCurse(e);
                    e.curseZoneCooldown = kCurseZoneInterval;
                }
                damageEnemy(e, z.dps * damageDt, false);
            }
        }
    }
    std::vector<std::pair<unsigned, float>> exposure;
    for (Enemy& e : enemies_) {
        if (!e.alive) continue;
        if (trail.empty() && e.soulfireHit.intensity == 0.f) continue;
        if (!d.alive) {
            e.soulfireHit = {};
            continue;
        }
        const float hpBeforeSoulfire = e.hp;
        exposure.clear();
        const Vec2 feet{e.pos.x, std::min(e.pos.y + e.radius, bounds_.bottom())};
        for (const auto& [zone, duration] : trail) {
            const DamageScope credit(defenseDamageOverride_,zone->defenseDamageOwner);
            const ManifestationCredit spiritCredit(manifestationDamageActor_,
                zone->manifested?manifestationOwner(zone->defenseDamageOwner):nullptr);
            if (distance(feet, zone->pos) > zone->radius + e.radius * 0.5f) continue;
            auto entry = std::find_if(exposure.begin(), exposure.end(), [&](const auto& value) {
                return value.first == zone->soulfireCastId;
            });
            if (entry == exposure.end()) {
                exposure.emplace_back(zone->soulfireCastId, duration);
                damageEnemy(e, zone->dps * duration, false);
            } else if (duration > entry->second) {
                damageEnemy(e, zone->dps * (duration - entry->second), false);
                entry->second = duration;
            }
        }
        if (e.alive) e.soulfireHit.advance(dt, e.hp < hpBeforeSoulfire);
    }
    dots_.erase(std::remove_if(dots_.begin(), dots_.end(), [](const DotZone& z) { return z.remaining <= 0.f; }), dots_.end());

    // 분열체를 낳는다(본체 둘레에 고르게)
    if (!pendingSplits_.empty()) {
        std::vector<PendingSplit> splits;
        splits.swap(pendingSplits_);
        for (const PendingSplit& sp : splits) {
            for (int c = 0; c < sp.count; ++c) {
                if(defenseCombat_ && defenseSpawnSlots_<=0) {
                    auto rest=sp;rest.count=sp.count-c;pendingSplits_.push_back(rest);break;
                }
                if(defenseCombat_) --defenseSpawnSlots_;
                const float ang = 6.2831853f * (static_cast<float>(c) + 0.5f) / static_cast<float>(sp.count) + rng_.uniform(-0.4f, 0.4f);
                const Vec2 at = bounds_.clampPoint(sp.at + Vec2{std::cos(ang), std::sin(ang)} * (110.f * sizeScale_), 30.f);
                Enemy& child = spawnEnemy(sp.kind, sp.level, sp.at, false);
                child.parentId = sp.parentId;
                child.parentKind = sp.parentKind;
                child.defenseLane=sp.defenseLane;child.defenseLaneOffset=sp.defenseLaneOffset;
                child.hopFrom = sp.at;
                child.hopTo = at;
                child.hopTime = child.hopLeft = cfg::kSplitHopTime;
                child.attackCd = std::max(child.attackCd, 0.6f);  // 착지하자마자 때리지 않는다
                child.facing = at.x >= sp.at.x ? 1.f : -1.f;
            }
        }
    }
    // The display viewport never determines where combatants may land. This also covers
    // position changes applied by skill callbacks and delayed knockback after updateEnemies.
    if(onDefenseMap()) {
        dragon_.pos=clampDragonPosition(dragon_.pos);
        for(auto& member:party_) member.actor.pos=clampDragonPosition(member.actor.pos);
        confineDefenseEnemies();
    }
    enemies_.erase(std::remove_if(enemies_.begin(), enemies_.end(), [](const Enemy& e) { return !e.alive; }), enemies_.end());

    updateDragonAnim(dt);
    for (int k = 0; k < static_cast<int>(party_.size()); ++k) {
        swapAlly(k);
        updateDragonAnim(dt);
        swapAlly(k);
    }
}

void World::updateFx(float dt, bool combatEnded) {
    if (!dragon_.alive || combatEnded) dragon_.reforge.reset();
    for (auto& member : party_)
        if (!member.actor.alive || combatEnded) member.actor.reforge.reset();
    if (combatEnded) {
        clearManifestations();
        soulShackles_.clear();
        fx_.erase(std::remove_if(fx_.begin(),fx_.end(),[](const Fx& f){return f.type==FxType::SoulTear;}),fx_.end());
        dragon_.abyssLedger = {};
        if (dragon_.skillCast && dragon_.skillCast->redLaw) cancelSkillCast(0.f);
        skyRifts_.clear();
        twinShears_.clear();
        dragon_.recallAnchor.reset();
        dragon_.recallFlight.reset();
        for (auto& member : party_) {
            member.actor.recallAnchor.reset();
            member.actor.recallFlight.reset();
        }
        advanceRiftLash(dt, true);
        for (int k = 0; k < static_cast<int>(party_.size()); ++k) {
            if (!party_[static_cast<size_t>(k)].actor.riftLash) continue;
            swapAlly(k);
            advanceRiftLash(dt, true);
            swapAlly(k);
        }
        clearMoltenDeposit();
        for (auto& e : enemies_) { e.wingBurnLeft = e.wingBurnNext = 0.; e.wingBurnPulse = e.wingPushLeft = 0.f; }
        const auto cancelGust = [](DragonActor& actor) {
            if (!actor.skillCast) return;
            const auto& sk = speciesDef(actor.species).skills;
            const int i = actor.skillCast->skill;
            if (i >= 0 && i < static_cast<int>(sk.size()) && sk[i].steelWingGust) actor.skillCast.reset();
        };
        cancelGust(dragon_);
        for (auto& member : party_) cancelGust(member.actor);
        dragon_.furnaceGate.reset();
        clearEmberSweep(dragon_);
        dragon_.demonSpire.reset();
        for (auto& member : party_) {
            member.actor.furnaceGate.reset();
            clearEmberSweep(member.actor);
            member.actor.demonSpire.reset();
        }
    }
    dragon_.abyssLedger.ageRunes(dt);
    dragon_.overheatResidual = std::max(0.f, dragon_.overheatResidual - dt);
    if (!dragon_.alive) dragon_.heatBladeStorm.reset();
    if (combatEnded) {
        clearCarpetBombardment();
        dragon_.heatBladeStorm.reset();
        for (auto& member : party_) member.actor.heatBladeStorm.reset();
        fx_.erase(std::remove_if(fx_.begin(), fx_.end(), [](const Fx& fx) {
            return fx.key.rfind("heat_blade_", 0) == 0 || fx.key == furnaceGate::hitFxKey;
        }), fx_.end());
    }
    if (combatEnded || !dragon_.alive) dragon_.overheatSkill = -1;
    if (combatEnded) {
        dragon_.steelAttack.reset();
        projectiles_.erase(std::remove_if(projectiles_.begin(), projectiles_.end(),
            [](const Projectile& projectile) { return projectile.boneShot.has_value() || projectile.steelBasic.has_value() || projectile.furnace.has_value() || projectile.heatBlade.has_value() || projectile.shatterburst.has_value() || projectile.wingGust.has_value(); }), projectiles_.end());
        for (Enemy& enemy : enemies_) {
            enemy.soulfireHit = {};
            enemy.riftboltLock = enemy.riftboltFlash = 0.f;
        }
        cancelProcession();
        dots_.erase(std::remove_if(dots_.begin(), dots_.end(), [](const DotZone& z) { return z.soulfireCastId != 0 || z.bloodseal.has_value(); }),
                    dots_.end());
    }
    if (combatEnded && dragon_.breath) {
        advanceBreath(dt, true);
        updateDragonAnim(dt);
    }
    if (combatEnded && dragon_.skillCast) advanceSkillCast(dt, true);
    if (combatEnded) {
        for (int k = 0; k < static_cast<int>(party_.size()); ++k) {
            const auto& ally = party_[static_cast<size_t>(k)].actor;
            if (!ally.skillCast || (!ally.skillCast->blackwind && !ally.skillCast->riftbolt)) continue;
            swapAlly(k);
            advanceSkillCast(dt, true);
            swapAlly(k);
        }
    }
    for (Fx& f : fx_) f.t += dt;
    fx_.erase(std::remove_if(fx_.begin(), fx_.end(), [](const Fx& f) { return f.t >= f.duration; }), fx_.end());
    for (FloatText& t : texts_) {
        t.t += dt;
        t.pos.y -= 32.f * dt;
    }
    texts_.erase(std::remove_if(texts_.begin(), texts_.end(), [](const FloatText& t) { return t.t >= t.duration; }), texts_.end());
}

// ---------------- 탑 100층 T7: 파티 ----------------

void World::swapAlly(int k) {
    // 같은 k 로 두 번 부르면 제자리로 돌아온다.
    PartyMember& m = party_[static_cast<size_t>(k)];
    std::swap(dragon_, m.actor);
    std::swap(slots_, m.slots);
    swappedAlly_ = swappedAlly_ == k ? -1 : k;
}

void World::setParty(std::vector<PartyMember> allies) {
    party_ = std::move(allies);
    swappedAlly_ = -1;
}

void World::addAlly(Species s, int level, float hp, Vec2 pos, const std::array<int, kSkillSlots>& slots, int id) {
    PartyMember m;
    m.id = id;
    party_.push_back(m);
    const int k = static_cast<int>(party_.size()) - 1;
    swapAlly(k);
    setupDragon(s, level, hp, pos);
    bool any = false;
    for (int v : slots) any = any || v >= 0;
    if (any) slots_ = slots;
    swapAlly(k);
}

void World::setAllyLevel(int index, int level) {
    if (index < 0 || index >= static_cast<int>(party_.size())) return;
    swapAlly(index);
    setDragonLevel(level);
    swapAlly(index);
}

int World::aliveAllyCount() const {
    int n = 0;
    for (const PartyMember& m : party_) n += m.actor.alive ? 1 : 0;
    return n;
}

bool World::promoteAlly(int index) {
    if (index < 0 || index >= static_cast<int>(party_.size())) return false;
    if (!party_[static_cast<size_t>(index)].actor.alive) return false;
    swapAlly(index);   // 쓰러진 조작 드래곤은 동료 자리로, 동료는 조작 자리로
    swappedAlly_ = -1;
    return true;
}

int World::nearestDragonFor(Vec2 from) const {
    int best = dragon_.alive ? -1 : -2;
    float bestD = dragon_.alive ? distance(from, dragon_.pos) : 1e30f;
    for (int k = 0; k < static_cast<int>(party_.size()); ++k) {
        const DragonActor& a = party_[static_cast<size_t>(k)].actor;
        if (!a.alive) continue;
        const float d = distance(from, a.pos);
        if (d < bestD) { bestD = d; best = k; }
    }
    return best;
}

int World::aliveChildren(int parentId) const {
    int n = 0;
    for (const Enemy& e : enemies_) n += (e.alive && e.parentId == parentId) ? 1 : 0;
    return n;
}

}  // namespace dt
