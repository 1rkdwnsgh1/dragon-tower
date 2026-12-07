// 전투 시뮬레이션. 바탕화면 사냥과 탑이 같은 규칙(체력·피해·스킬)을 쓴다.
#pragma once
#include "core/SteelReforge.h"
#include "core/DemonAbyss.h"
#include "core/DemonRiftbolt.h"
#include "core/ShadowEchoDash.h"

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/Config.h"
#include "core/DemonBackdraft.h"
#include "core/DemonSpire.h"
#include "core/MathUtil.h"
#include "core/SaveData.h"
#include "core/Species.h"
#include "core/SteelEmberSweep.h"

namespace dt {

// 한 프레임의 플레이어 입력. dodge/skill은 이번 프레임에 눌렸을 때만 true.
// v1.4: skill의 번호는 **장착 칸**(키 1~4)이지 스킬 목록 번호가 아니다.
struct PlayerInput {
    float moveX = 0.f;
    float moveY = 0.f;
    bool dodge = false;
    bool skill[kSkillSlots] = {false, false, false, false};
    bool ultimate = false;  // 키 5 — 장착 칸과 따로 쓰는 궁극기
};

// 전투와 표시가 같은 중첩 상한과 지속 시간을 읽는다.
inline constexpr int kCurseMaxStacks = 5;
inline constexpr int kRevenantSoulCap = 10;
inline constexpr int kUltimateSoulCost = 10;

struct UltimateCharge {
    bool soulHarvestUnlocked = false;
    int souls = 0;
    int percent() const { return 100 * souls / kUltimateSoulCost; }
    bool full() const { return soulHarvestUnlocked && souls == kUltimateSoulCost; }
};

// 실제 궁극기가 생기면 호출자가 해제·전투·시전 제한을 각각 평가해 전달한다.
struct UltimateUseConditions {
    bool skillUnlocked = false;
    bool inCombat = false;
    bool castAllowed = false;
};
inline constexpr double kCurseDuration = 6.0;

struct ProcessionWave {
    Vec2 pos;
    int targetId = 0;
    float age = 0.f;  // 충돌하면 0부터 폭발·잔류 시간으로 다시 센다.
    bool facingLeft = false;
    bool impacted = false;
    float nextSearchAt = 0.f;
};

struct ProcessionCast {
    static constexpr float firstLaunch = 1.40f;
    static constexpr float aftermath = 1.04f;
    static constexpr float targetRetry = 0.10f;
    static float maxDuration(const SkillDef& skill, float flightLimit) {
        return firstLaunch + (skill.processionShots - 1) * skill.processionInterval +
               flightLimit + aftermath;
    }
    int skill;
    uint64_t payment;
    Vec2 origin;
    Vec2 launchOrigin;
    bool facingLeft;
    float flightLimit;
    float elapsed = 0.f;
    int launched = 0;
    bool paid = false;
    std::vector<ProcessionWave> waves;
    std::vector<int> claimedTargets;
};

struct SoulfireHit {
    float loopAge = 0.f;
    float intensity = 0.f;
    float releaseAge = 0.f;
    float releaseStart = 0.f;

    void advance(float dt, bool damaged);
};

struct Enemy {
    bool defenseSiege = false, defenseSiegeCracked = false;
    bool defenseRush = false;
    bool defenseHurricaneCarried = false;
    bool defenseHunter = false;
    int defenseLane = -1;
    float defenseLaneOffset = 0.f;
    float terrainSlow=0.f,terrainShift=0.f;
    Vec2 terrainVelocity{};
    unsigned terrainEntered=0u;
    int defenseVictim = -2; // -2 none; -1 primary; otherwise stable party index within this wave
    int id = 0;
    EnemyKind kind{};
    int level = 1;
    Vec2 pos;
    float radius = 24.f;
    float hp = 1.f, maxHp = 1.f;
    float atk = 1.f, def = 0.f, speed = 80.f;
    int expReward = 1;
    float attackCd = 1.f;
    float castTimer = 0.f;   // 공격 예고 중에는 멈춰 선다
    float stun = 0.f;
    float hitFlash = 0.f;
    float riftboltFlash = 0.f;
    float riftboltLock = 0.f;
    double wingBurnLeft = 0., wingBurnNext = 0.;
    float wingBurnDamage = 0.f, wingBurnPulse = 0.f;
    float wingPushLeft = 0.f, wingPushDistance = 0.f;
    float facing = 1.f;      // 1 오른쪽, -1 왼쪽
    bool alive = true;
    // 화면 밖에서 들어오는 중이면 경계에 가두지 않는다(디펜스 전투의 등장 연출)
    bool entering = false;
    SoulfireHit soulfireHit;
    // 보스 전용
    bool phase2 = false;
    bool spawnedAdds = false;
    int patternIndex = 0;
    int curseStacks = 0;
    double curseRemaining = 0.0;
    float breathSlowLeft = 0.f;
    float breathMoveFactor = 1.f;
    double moltenExposure = 0.0;
    double moltenLinger = 0.0;
    float moltenLastDamage = 0.f;
    int defenseWingBurnOwner = -1;
    unsigned moltenLastOwner = 0;
    double curseZoneCooldown = 0.0;  // 같은 적에게 닿는 모든 저주 장판이 공유한다.
    // 분열(EnemyDef::split*). splitNext 는 다음 분열이 일어나는 체력. parentId 는 분열체의 본체.
    float splitNext = -1.f;
    int parentId = 0;
    // 분열 연출(2026-11-25): 분열체는 본체 몸에서 튀어나와 포물선으로 날아가 착지한다.
    // 나는 동안(hopLeft > 0)은 움직이지도 공격하지도 않고, 맞지도 않는다. squashLeft 는 본체가 움찔 부푸는 시간.
    float hopLeft = 0.f, hopTime = 0.f;
    Vec2 hopFrom, hopTo;
    float squashLeft = 0.f;
    float landLeft = 0.f;        // 착지 점액이 남은 시간(그리기용)
    EnemyKind parentKind{};      // 분열체의 본체 종류(착지 점액 그림을 본체 폴더에서 찾는다)
    bool hopping() const { return hopLeft > 0.f; }
    // T8: 공격 예고의 전체 길이(그리는 쪽이 hit_frame 에 맞춰 공격 시트를 재생한다)
    float castTotal = 0.f;
    // T8 lunge: 예고 끝 lungeDash 초 동안 lungeFrom → lungeTo 로 달려든다
    float lungeDash = 0.f;
    Vec2 lungeFrom, lungeTo;
};

// Fan(T8): a = 꼭짓점, b = 가운데 방향의 끝(길이 = |b - a|), arc = 전체 각도(도)
enum class ZoneShape { Circle, Line, Fan };

// 적 공격 예고. windup이 끝나는 순간 판정한다.
struct AttackZone {
    ZoneShape shape = ZoneShape::Circle;
    Vec2 a, b;        // Circle: a = 중심, Line: a → b
    float radius = 50.f;  // Circle 반경, Line 반폭
    float windup = 1.f;
    float t = 0.f;
    float damage = 1.f;
    int ownerId = 0;
    float arc = 0.f;        // Fan 전용
    float shotSpeed = 0.f;  // 0 보다 크면 판정 대신 a → b 로 투사체를 날린다(T8 shot)
    bool defenseHunter = false;
    int defenseVictim = -2;
};

// p(닿는 여유 reach 포함)가 예고 범위 안인가. 판정과 시뮬레이션 봇이 같은 규칙을 쓴다.
bool attackZoneContains(const AttackZone& z, Vec2 p, float reach);

// T8: 적의 투사체. 예고 줄(a → b)을 따라 날아가며 처음 닿은 드래곤 하나를 맞힌다.
// 예고가 끝난 뒤 날아오므로 줄에서 벗어나면 피할 수 있다.
struct EnemyShot {
    Vec2 pos, dir;
    float remain = 0.f;   // 남은 거리
    float speed = 400.f;
    float radius = 10.f;
    float damage = 1.f;
    int ownerId = 0;
    EnemyKind kind{};     // 그림(projectile.png)을 찾을 적 종류
    float t = 0.f;
    bool alive = true;
};

inline constexpr float kCleaveFlight = 0.50f;
inline constexpr float kCleaveTail = 0.30f;
inline constexpr float kCleaveImpactFps = 20.f;
inline constexpr float kCleaveImpactDuration = 8.f / kCleaveImpactFps;
inline constexpr float kCleaveLaunchX = 87.f / 256.f;
inline constexpr float kCleaveCenterY = 82.f / 256.f;

struct CleaveFlight {
    float direction;
    float radius;
    float firstStep;
    float scale;
    std::vector<int> hitIds;
};

inline constexpr float kBoneShotImpactDuration = 8.f / 16.f;
inline constexpr float kBoneShotSpeed = 572.f;
inline constexpr float kAwakenedBasicBoneShotSpeed = 3500.f;
inline constexpr float kAwakenedBodyScale = 2.25f;
inline constexpr float kBoneShotLaunchX = 114.f / 256.f;
inline constexpr float kBoneShotLaunchY = 96.f / 256.f;

struct BoneShotFlight {
    Vec2 aim;
    float remaining;
    float firstStep;
    float scale;
    std::vector<int> hitIds;
};

inline constexpr float kSteelBasicFps = 16.f;
inline constexpr float kSteelBasicLaunch = 5.f / kSteelBasicFps;
inline constexpr float kSteelBasicDuration = 10.f / kSteelBasicFps;
inline constexpr float kSteelBasicHitDuration = 8.f / kSteelBasicFps;
// 승인 F06 입 좌표를 공격 셀의 중심/접지 기준으로 변환한 값이다.
inline constexpr float kSteelBasicMouthX = 570.f * (269.f / 1280.f) / 256.f;
inline constexpr float kSteelBasicMouthY = 235.f * (269.f / 1280.f) / 256.f;

struct SteelBasicFlight {
    Vec2 aim;
    float scale = 1.f;
    float firstStep = 0.f;
};

struct MoltenCast {
    unsigned owner;
    float damage;
    std::vector<int> hitIds;
};
using MoltenCastRef = std::shared_ptr<MoltenCast>;

struct FurnaceFlight {
    float firstStep;
    float remaining;
    Species species = Species::Fire;
};

struct SteelAttackCast {
    int targetId;
    int skill = -1;
    bool startsThisStep = false;
    MoltenCastRef molten{};
};

inline Vec2 heatBladeTorso(AnimState state) {
    return state == AnimState::Fly ? Vec2{151.317f, 136.633f} :
           state == AnimState::Move ? Vec2{158.123f, 190.393f} : Vec2{157.849f, 192.947f};
}

struct HeatBladeFlight {
    Vec2 aim;
    float remaining;
    float firstStep;
    float scale;
    std::vector<int> hitIds;
};

struct HeatBladeStorm {
    int skill;
    int nextPulse = 1;
    int nextVolley = 0;
    float time = 0.f;
    MoltenCastRef molten{};
};

struct CarpetFlight {
    Vec2 origin, target, aim;
    float duration, firstStep, scale, impactScale, radius;
};

struct FurnaceGatePillar {
    int targetId;
    Vec2 foot;
    bool ignited = false;
};

struct FurnaceGateCast {
    std::vector<FurnaceGatePillar> pillars;
    float scale, radius, damage;
    bool facingLeft;
    float elapsed = 0.f;
};

struct CarpetCast {
    int skill;
    float direction;
    float time = 0.f;
    int nextShot = 0;
    MoltenCastRef molten{};
};

struct ShatterburstFlight {
    float direction, remaining, scale, span, halfHeight;
    float firstStep, age = 0.f;
    int hits = 0;
    bool impacted = false;
};

struct WingGustFlight {
    float direction, length, halfHeight, scale, attack, firstStep;
    std::vector<int> hit;
};

struct Projectile {
    std::optional<Species> casterSpecies;
    Vec2 pos;
    int targetId = 0;
    float speed = 500.f;
    float damage = 1.f;
    bool big = false;
    bool alive = true;
    // 2026-11-17: 효과 그림을 쓰려고 더했다. Fx 는 시작점·끝점이 고정이라 날아가는 것을
    // 따라갈 수 없어서, 발사체가 자기 스킬 번호와 재생 시간을 들고 다닌다.
    int skill = -1;   // 스킬 목록 번호. -1 이면 전처럼 동그라미로 그린다
    float t = 0.f;    // 애니메이션 시간
    bool appliesCurse = false;
    std::optional<CleaveFlight> cleave;
    std::optional<BoneShotFlight> boneShot;
    std::optional<SteelBasicFlight> steelBasic;
    std::optional<FurnaceFlight> furnace;
    std::optional<HeatBladeFlight> heatBlade;
    std::optional<CarpetFlight> carpetBomb;
    std::optional<ShatterburstFlight> shatterburst;
    std::optional<WingGustFlight> wingGust;
    MoltenCastRef molten{};
    int defenseDamageOwner = -1;
    bool manifested = false;
};

// Standing source aligned to the standard 256px revenant cell at 126% scale.
inline constexpr float kSoulfireFoot = 221.f / 256.f;
inline constexpr float kSoulfireBodyOffsetX = 0.142f;
inline constexpr float kSoulfireBreathDuration = 2.f;
inline constexpr float kSoulfireTrailSpacing = 34.f;

struct SoulfireBeam {
    Vec2 mouth;
    Vec2 ground;
};

float soulfireLift(float elapsed, float takeoff, float landing, float bodyHeight);
inline constexpr int kSoulfireFlameVariants = 6;
inline constexpr int kSoulfireFlameCount = 24;

struct SoulfireFlame {
    Vec2 offset;
    float size = 1.f;
    float delay = 0.f;
    float cycle = 1.f;
    int variant = 0;
    bool flip = false;
};

struct BloodsealZone {
    float pulseDamage = 0.f;
    std::size_t nextPulse = 0;
    std::vector<Vec2> hits;
    Vec2 source;
    // Player cast index; delayed ally damage cannot feed the player gauge.
    int abyssSkill = -1;
    bool abyssCredited = false;
    int defenseOwner=-1;
};

struct DotZone {
    Vec2 pos;
    float radius = 80.f;
    float dps = 1.f;
    float remaining = 1.f;
    float duration = 1.f;
    bool appliesCurse = false;
    int spriteSkill = -1;
    bool shadowSmoke = false;
    std::vector<SoulfireFlame> flames;
    unsigned soulfireCastId = 0;
    float flameHeight = 0.f;
    float startDelay = 0.f;  // Time before impact within the first simulation step.
    std::optional<BloodsealZone> bloodseal;
    int defenseDamageOwner = -1;
    bool manifested = false;
};

struct DemonRecallAnchor {
    int skill = -1;
    Vec2 origin;
    float elapsed = 0.f;
    float duration = 0.f;
    float scale = 1.f;
    bool manual = true;
};

struct DemonRecallFlight {
    int skill = -1;
    Vec2 from, to;
    float elapsed = 0.f;
    float scale = 1.f;
    bool facingLeft = false;
    bool returning = false;
    bool manual = true;
    bool flightChecked = false;
    bool gateChecked = false;
    bool emerged = false;
};

enum class FxType { Ring, Heal, Dodge, Hit, Poof, LineBlast, Dash, LevelUp, Death, Shield, CleaveImpact, RiftboltLink, RecallTransit, SoulTear };

// v1.6: 효과는 발동 → 지속 → 잔류 세 단계를 지난다.
// 도형으로 그리던 기존 효과도 같은 세 단계를 가진다(전체 길이는 그대로, 비율로 나눈다).
enum class FxPhase { Windup, Hold, Tail };

struct FurnaceGateShadow {
    EnemyKind kind;
    float facing;
};

struct SoulTearPose {
    EnemyKind kind{};
    float facing = -1.f;
    bool primary = false;
};

struct Fx {
    FxType type = FxType::Ring;
    Vec2 a, b;
    float radius = 40.f;
    float t = 0.f;
    float duration = 0.4f;
    uint32_t color = 0xFFFFFFFF;
    // ---- v1.6: 스프라이트 효과. key 가 비어 있으면 전처럼 도형으로만 그린다 ----
    std::string key;      // fx_<key>.png. 비어 있으면 도형만
    bool inFront = true;  // 본체 위에 그리는가
    float scale = 1.f;
    float offsetX = 0.f;  // 100% 기준 px. 바라보는 쪽이 양수 (그릴 때 charScale 을 곱한다)
    float offsetY = 0.f;  // 100% 기준 px. 위가 음수
    float windup = 0.f, hold = 0.f, tail = 0.f;  // 세 단계 길이. 합이 duration 이다
    std::optional<FurnaceGateShadow> gateShadow;
    std::optional<SoulTearPose> soulTear;
    std::optional<Species> casterSpecies;
    FxPhase phase() const;
    float phaseProgress() const;  // 지금 단계 안에서 0..1
    bool manifested = false;
};

struct SoulShackleNode {
    int id = 0;
    Vec2 anchor{};
    bool live = false;
    float damageTaken = 0.f;
};
struct SoulShackle {
    static constexpr float hop = .27f;
    static constexpr float windup = .12f;
    static constexpr float reveal = .44f;
    float opening = 0.f, range = 0.f;
    Vec2 origin{};
    float reach() const {
        const float q=std::clamp((opening-windup)/reveal,0.f,1.f);
        return range*q;
    }
    std::vector<SoulShackleNode> nodes;
    int owner = -1, skill = -1;
    size_t next = 1;
    float age = 0.f, duration = 0.f, raw = 0.f, step = hop;
    bool binding() const { return !fired && age<duration && opening>=windup+reveal; }
    float finish() const { return static_cast<float>(nodes.size()-1)*step+.20f; }
    bool fired = false;
};

struct FloatText {
    std::string text;
    Vec2 pos;
    float t = 0.f;
    float duration = 1.f;
    uint32_t color = 0xFFFFFFFF;
    float size = 16.f;
};

// 바탕화면에서 사냥하지 않을 때 드래곤이 스스로 고르는 행동.
// 전투 중에는 쓰지 않는다(전투는 모드에 따라 이동·공격이 정해진다).
enum class IdleBehavior { Rest = 0, Walk = 1, Fly = 2 };
const char* idleBehaviorName(IdleBehavior b);

// Mouth landmarks in the original right-facing steel body cells.
inline Vec2 furnaceBreathMouth(AnimState state, int frame, bool idleVent = false) {
    static const Vec2 idle[] = {
        {247,187},{247,187},{247,187},{248,186},{248,186},{248,186},
        {248,185},{248,185},{248,185},{248,185},{248,185},{248,185},
        {248,185},{248,186},{248,186},{248,186},{248,186},{248,186},
        {248,186},{247,187},{247,187},{247,187},{247,187},{247,187}
    };
    static const Vec2 fly[] = {
        {241,148},{241,148},{239,150},{239,150},{239,150},{242,151},
        {242,151},{242,151},{244,152},{244,152},{244,149},{241,117},
        {241,117},{239,120},{239,120},{242,123},{242,123},{242,123},
        {242,123},{243,125},{243,125},{243,125},{244,125},{244,125}
    };
    if (state == AnimState::Idle && !idleVent) return idle[frame % 24];
    if (state == AnimState::Fly) return fly[frame % 24];
    if (state == AnimState::Move) return {249,186};
    return {247,186};
}

struct BreathCast {
    static constexpr float frameSeconds = sustainedBreathTiming::frameSeconds;
    static constexpr float impactTime = sustainedBreathTiming::firstHit;
    static constexpr float endTime = 12 * frameSeconds;
    static constexpr float duration = 16 * frameSeconds;
    static constexpr int sustainedTicks = sustainedBreathTiming::ticks;
    static constexpr float tickInterval = sustainedBreathTiming::interval;
    static constexpr int openMouthFrame = 3;  // Zero-based frame of the Revenant attack sheet.
    int skill = -1;
    Vec2 origin, aim;
    float elapsed = 0.f;
    float range = 0.f, radius = 0.f, damage = 0.f;
    float inputLock = 0.f;
    bool hit = false;
    bool facingLeft = false;

    bool sustained = false;
    int ticksApplied = 0;
    std::vector<int> curseChecked;
    MoltenCastRef molten{};

    bool demonBackdraft = false;
    bool backdraftAbyssCredited = false;
    float tailStart() const { return demonBackdraft ? backdraft::tailStart : sustained ? impactTime + sustainedTicks * tickInterval : endTime; }
    float length() const { return demonBackdraft ? backdraft::end : tailStart() + (duration - endTime); }
    int frame() const {
        if (sustained && elapsed >= impactTime && elapsed < tailStart()) return 4;
        if (sustained && elapsed >= tailStart())
            return 12 + std::min(3, static_cast<int>((elapsed - tailStart() + 1e-6f) / frameSeconds));
        return std::min(15, static_cast<int>((elapsed + 1e-6f) / frameSeconds));
    }
    int bodyFrame(const SkillDef& definition) const {
        if (!definition.usesUmbralBreath()) return openMouthFrame;
        constexpr int windup[] = {2, 4, 5, 6};
        const int i = frame();
        if (i < 4) return windup[i];
        return i < 12 ? 6 : i - 4;
    }
};

// 2026-11-18: hit_frame= 을 적은 스킬의 진행 상태. 시전부터 타격까지는 제자리에 서서
// 모션만 재생하고, fx_frame 에 효과를, hit_frame 에 피해를 낸다(SkillDef::usesTimedHit).
struct TwinShearCarry {
    int enemyId = -1;
    int side = 0;
    float contactProgress = 0.f;
    Vec2 footOffset{};
};
struct TwinShearZone {
    Vec2 center{};
    float span = 0.f;
    float damage = 0.f;
    float elapsed = 0.f;
    bool facingLeft = false;
    std::vector<int> struck;
    Vec2 caster{};
    int skillIndex = -1;
    bool credited = false;
    bool playerOrigin = false;
    std::vector<TwinShearCarry> carried;
    int defenseOwner=-1;
};

// A released sky rift lives independently of the caster's recovery animation.
struct SkyRiftZone {
    Vec2 center{};
    float radius = 0.f;
    float search = 0.f;
    float damage = 0.f;
    float scale = 1.f;
    float elapsed = 0.f;
    float duration = 0.f;
    float nextPulse = 0.f;
    int targetId = 0;
    Vec2 caster{};
    bool casterLeft = false;
    // Player cast index; delayed ally damage cannot feed the player gauge.
    int abyssSkill = -1;
    bool abyssCredited = false;
    Vec2 velocity{};
    struct TargetSample { float time; Vec2 foot; };
    std::deque<TargetSample> targetHistory{};
    int defenseOwner=-1;
};

struct BlackwindCast {
    Vec2 center;
    float radius = 0.f;
    float damage = 0.f;
    // Snapshot contact feet; the hit redraw does not follow or pull its victims.
    std::vector<Vec2> impacts;
};

struct RiftboltCast {
    int firstId = 0;
    Vec2 from;
    float jumpRange = 0.f;
    float damage = 0.f;
    int count = 0;  // Ordered list acquired on the first surge.
    std::array<int, demonRiftbolt::maxHits> hitIds{};
    bool stopped = false;
    int beat = 0, hop = 0;
    Vec2 source;
};

struct SkillCast {
    std::optional<shadowEcho::Trail> shadowEcho;
    struct ShadowEclipse { Vec2 center; float radius, damage; };
    std::optional<ShadowEclipse> shadowEclipse;
    int skill = -1;
    Vec2 aim;                // 시전할 때 정한 방향. 준비 중 대상이 죽어도 이 방향으로 나간다
    float elapsed = 0.f;
    float fxTime = 0.f;      // 효과를 띄우는 시각
    float hitTime = 0.f;     // 피해를 주는 시각
    float lockTime = 0.f;    // 여기까지 이동·다른 스킬을 막는다
    bool fxDone = false;
    bool hitDone = false;
    bool facingLeft = false;
    unsigned soulfireCastId = 0;
    std::optional<BlackwindCast> blackwind;
    std::optional<RiftboltCast> riftbolt;
    std::optional<RedLawMark> redLaw;
    bool abyssCredited = false;
    std::optional<Vec2> boneShotOrigin;
    bool boneShotBasic = false;
    int boneShotTargetId = 0;
    float soulfireTrailNext = 0.f;  // Remaining distance measured at 100% size.
};

inline constexpr float kCoreOverheatWindup = 0.22f;
inline constexpr float kCoreOverheatResidual = 0.6f;

inline constexpr float kMoltenLifetime = 5.f;
inline constexpr float kMoltenLinger = 1.f;
inline constexpr float kMoltenFade = .55f;
inline constexpr float kMoltenDamage = .15f;
inline constexpr float kMoltenSlow = .20f;
inline constexpr float kMoltenBossSlow = .10f;
inline constexpr int kMoltenMaxActive = 4;

struct MoltenPool {
    Vec2 foot;
    float rx, ry, damage;
    double age = 0.0;
    float coolingFor = kMoltenFade;
    bool cooling = false;
    int pattern = 0;
};

struct RiftLashCast {
    int targetId = 0;
    float elapsed = 0.f;
    float damage = 0.f;
    Vec2 anchor;
    float targetRadius = 0.f;
    bool facingLeft = false;
    bool hit = false;
    bool casterPose = true;
};

struct DragonActor {
    int defenseSkillCursor = 0;
    int defenseSector = -1;
    Vec2 defenseAnchor{};
    double defenseDamageDone = 0.0;
    bool defenseHold=false;
    bool defenseHurricane=false;
    std::optional<steelReforge::Field> reforge;
    std::vector<MoltenPool> moltenPools;
    int nextMoltenPattern = 0;
    unsigned moltenOwner = 0;
    MoltenCastRef overheatMolten{};
    bool awakened = false;
    int souls = 0;  // Current combat session only.
    std::optional<ProcessionCast> procession;
    Species species = Species::Fire;
    int level = 1;
    DragonStats stats{};
    Vec2 pos;
    Vec2 facing{1.f, 0.f};
    float hp = 1.f;
    float basicCd = 0.f;
    int overheatSkill = -1;
    std::optional<HeatBladeStorm> heatBladeStorm;
    std::optional<CarpetCast> carpetCast;
    std::optional<RiftLashCast> riftLash;
    abyss::Ledger abyssLedger;
    std::optional<FurnaceGateCast> furnaceGate;
    std::optional<EmberSweepCast> emberSweep;
    MoltenCastRef emberMolten;
    std::optional<demonSpire::Spire> demonSpire;
    float overheatWindup = 0.f;
    float overheatResidual = 0.f;
    std::optional<SteelAttackCast> steelAttack;  // F06에서 소모한다.
    // v1.4: 재사용 대기시간은 **스킬마다** 센다(칸이 아니라). 칸을 바꿔 끼워도 대기시간은 그대로다.
    // 크기는 setupDragon에서 그 종의 스킬 수에 맞춘다.
    std::vector<float> skillCd;
    // 지금 재생 중인 스킬 전용 본체 모션의 스킬 번호. -1이면 공용 attack 시트를 쓴다.
    int lastManifestationSkill = -1;
    int skillMotion = -1;
    std::optional<BreathCast> breath;
    std::optional<DemonRecallAnchor> recallAnchor;
    std::optional<DemonRecallFlight> recallFlight;
    std::optional<SkillCast> skillCast;  // 2026-11-18: 타격 프레임 스킬 진행 중
    float dodgeCd = 0.f;
    float dashTime = 0.f;
    Vec2 dashVel;
    float invuln = 0.f;
    float shieldTime = 0.f, shieldPct = 0.f;
    float hasteTime = 0.f, hasteSpeed = 0.f, hasteDodge = 0.f;
    float moveScale = 1.f;  // T6: 탑 물약을 마시는 동안 이동이 느려진다(Game 이 정한다)
    // T6 탑 물약 효과(남은 초). World 가 줄이고, 배율은 cfg::kFury*·kGuard*·kSwift*
    float furyTime = 0.f, guardTime = 0.f, swiftTime = 0.f;
    float attack() const { return stats.atk * abyssLedger.attackMultiplier() * (furyTime > 0.f ? cfg::kFuryAtkMul : 1.f); }
    float hitFlash = 0.f;
    bool alive = true;
    bool moving = false;
    Vec2 wanderTarget;
    float wanderWait = 0.f;
    // v0.2 시트 애니메이션 상태. 프레임 수는 이미지가 정하므로 여기서는 상태와
    // 경과 시간만 둔다(그리는 쪽이 fps·프레임 수로 현재 칸을 계산한다).
    AnimState anim = AnimState::Idle;
    float animTime = 0.f;  // 현재 상태로 바뀐 뒤 흐른 시간
    float animHold = 0.f;  // 1회 재생 상태를 유지할 남은 시간(0이면 상태 자유)
    // v1.5: 사람이 고른 모션. 다음 입력까지 유지한다(끌어 옮겨도 풀리지 않는다).
    bool animForced = false;
    AnimState forcedAnim = AnimState::Idle;
    // v0.3 바탕화면 자동 행동(사냥하지 않을 때만 쓴다)
    IdleBehavior behavior = IdleBehavior::Rest;
    float behaviorLeft = 0.f;  // 이 행동을 이어 갈 남은 시간
    bool flying = false;       // 날고 있는가(걷기와 그리는 상태가 다르다)
    bool landing = false;      // 날다가 지면으로 내려오는 중
    float groundY = 0.f;       // 걷는 높이. 걷기는 이 높이에서 수평으로만 움직인다
    float restTime = 0.f;      // v0.9 쉬는 행동을 이어 온 시간. 길어지면 엎드린다
    bool held = false;         // v0.9 사람이 마우스로 잡고 있는 중(자동 행동을 멈춘다)
};

struct AncestralManifestation {
    static constexpr float release = 1.24f;
    static constexpr float end = 3.6f;
    DragonActor proxy{};
    int owner = -1;
    int skill = -1;
    int summon = -1;
    float age = 0.f;
    bool emitted = false;
};

enum class WorldEventType { EnemyKilled, DragonDied, EnemySpawned, TerrainGuard };

struct WorldEvent {
    WorldEventType type;
    EnemyKind enemyKind{};
    int exp = 0;
    int level = 0;  // T6: 쓰러뜨린 적의 레벨(크레딧 계산)
    int ally = -1;  // T7: DragonDied 가 파티 동료의 것이면 그 번호(party() 의 자리). 조작 중인 드래곤이면 -1
    int terrainLane=-1;
    Vec2 at{};
    bool hunter=false;
};

// 탑 100층 T7(2026-11-24): 필드 보스 파티의 동료. 조작하지 않는 드래곤은 자동 사냥과 같은 AI 로 싸운다.
struct PartyMember {
    DragonActor actor;
    std::array<int, kSkillSlots> slots{-1, -1, -1, -1};
    int id = 0;  // DragonRecord::id
};

class World {
public:
    World();
    void setDefenseCombat(bool on) { defenseCombat_=on; }
    static int defenseHalf(Vec2 pos, Vec2 center);
    // The command board, forecast and simulation share a horizontal approach and a late bend.
    static Vec2 defenseRoad(Vec2 center,int lane,float outward,float spread=0.f) {
        const float side=(lane==0 || lane==3)?1.f:-1.f;
        const float depth=lane<2?1.f:-1.f;
        const float bend=std::max(252.f,center.x*.53f);
        const float t=std::clamp((outward-28.f)/bend,0.f,1.f);
        const float blend=t*t*(3.f-2.f*t);
        return center+Vec2{side*outward,depth*(37.f+(181.f+spread)*blend)};
    }
    void setDefenseArena(Vec2 center,float radius,float gate,const std::array<int,8>& owners,float dragonReach=-1.f) {
        defenseCenter_=center; defenseRadius_=radius; defenseGate_=gate; defenseOwners_=owners;
        defenseDragonReach_=dragonReach;
    }
    void setDefenseSpawnSlots(int slots) { defenseSpawnSlots_=slots; }
    void setDefenseTerrainGuard(int sector,bool on) { if(sector>=0 && sector<4) defenseTerrainGuard_[sector]=on; }
    bool defenseTerrainGuard(int sector) const { return sector>=0 && sector<4 && defenseTerrainGuard_[sector]; }
    bool strikeDefenseTerrain(Enemy& e,float raw) { return onDefenseMap() && !e.defenseHunter && damageEnemy(e,raw,false,false,{},true); }
    bool defenseHasQueuedSplits() const {return !pendingSplits_.empty();}
    bool strikeDefenseHurricane(Enemy& e,float raw,DragonActor& owner);
    void strikeDefenseSiegeShock(float hpShare);
    void interruptDefenseHurricaneTarget(Enemy& e);
    void receiveDefenseEnemy(const Enemy& source, Vec2 position);

    void setBounds(const RectF& r) { bounds_ = r; }
    // v1.0: 띠로 내려가는 중. 순간이동 대신 날아서 내려가고, 닿으면 경계를 띠로 바꾼다.
    void beginConfine(const RectF& band);
    void cancelConfine() { confining_ = false; }
    bool confining() const { return confining_; }
    void setProjectileViewport(const RectF& r) { projectileViewport_ = r; }
    const RectF& bounds() const { return bounds_; }
    void seed(uint32_t s) { rng_.seed(s); soulfireVisualRng_.seed(s ^ 0xA65E10u); }

    void setupDragon(Species s, int level, float hp, Vec2 pos);
    void resetSouls();
    UltimateCharge ultimateCharge() const;
    bool abyssLedgerUnlocked() const;
    bool canUseUltimate(const UltimateUseConditions& conditions) const;
    // 이 종의 궁극기(ultimate=yes) 스킬 번호. 없으면 -1.
    int ultimateSkill() const;
    // 궁극기를 지금 쓸 수 없는 이유. 쓸 수 있으면 nullptr. 상태창 표시와 시전이 같은 판정을 쓴다.
    const char* ultimateBlockedReason(bool inCombat) const;
    // 궁극기를 쓴다(키 5·아이콘 클릭·자동 AI). aiChoice 면 막혔을 때 글자를 띄우지 않는다.
    bool castUltimate(bool aiChoice);
    // 상태창 아이콘 클릭. 다음 전투 갱신에서 모드와 상관없이 한 번 시도한다.
    void requestUltimate() { ultimateRequested_ = true; }
    // ---- T7 파티(필드 보스) ----
    // 동료를 세운다(조작하는 드래곤은 넣지 않는다). 빈 목록이면 혼자 싸운다.
    void setParty(std::vector<PartyMember> allies);
    void clearParty() { party_.clear(); }
    const std::vector<PartyMember>& party() const { return party_; }
    std::vector<PartyMember>& party() { return party_; }
    int aliveAllyCount() const;
    // 조작하는 드래곤이 쓰러졌을 때 동료 하나를 조작 자리로 올린다. 쓰러진 드래곤은 그 동료 자리로 간다.
    bool promoteAlly(int index);
    // 동료 하나를 더한다(setupDragon 과 같은 규칙으로 세운 뒤 저장해 둔 장착 칸을 쓴다)
    void addAlly(Species s, int level, float hp, Vec2 pos, const std::array<int, kSkillSlots>& slots, int id);
    void setAllyLevel(int index, int level);
    // 테스트용: 예고 판정 하나를 바로 처리한다(실제 게임에서는 updateCombat 이 부른다)
    void debugResolveZone(const AttackZone& z, CombatMode mode) { resolveZone(z, mode); }
    // 테스트용: 적 하나에게 피해를 준다(분열·보호 규칙을 그대로 거친다)
    void debugDamageEnemy(Enemy& e, float raw) { damageEnemy(e, raw, false); }
    // 준비는 영혼을 건드리지 않는다. 성공한 타격 한 번에만 같은 ID로 확정한다.
    std::optional<uint64_t> beginUltimatePayment(const UltimateUseConditions& conditions);
    bool commitUltimatePayment(uint64_t id);
    void cancelUltimatePayment(uint64_t id);
    void setDragonLevel(int level);  // 레벨업 시 능력치 갱신(늘어난 최대 체력만큼 회복)
    DragonActor& dragon() { return dragon_; }
    const DragonActor& dragon() const { return dragon_; }

    Enemy& spawnEnemy(EnemyKind kind, int level, Vec2 pos, bool spawnFx = true);
    Vec2 randomEdgePoint(float margin);
    void clearEnemies(bool withPoof);
    int aliveEnemyCount() const;

    // 전투 진행. mode에 따라 이동·스킬·회피 판정 방식이 달라진다.
    void updateCombat(float dt, CombatMode mode, const PlayerInput& in);
    // 적이 없을 때 바탕화면을 천천히 돌아다닌다.
    void updateWander(float dt);
    void sampleRoamCursor(float normalizedX, float dt);
    // 효과와 글자만 진행(일시정지 중에는 부르지 않는다)
    void updateFx(float dt, bool combatEnded = false);

    void healPercent(float pct);
    void regen(float pctPerSec, float dt);

    // 드래곤 애니메이션 상태를 진행한다. updateCombat/updateWander가 내부에서 부른다.
    void updateDragonAnim(float dt, bool allowForcedMotion = false);
    // 1회 재생 상태로 바꾼다(공격·피격·사망). hold 동안 다른 상태로 덮이지 않는다.
    void setDragonAnim(AnimState s, float hold);

    // 아래 둘은 **스킬 목록 번호**를 받는다(장착 칸이 아니다).
    bool skillUnlocked(int i) const;
    bool skillReady(int i) const;

    // v1.4 장착 칸. Game이 개체 기록(DragonRecord::slots)에서 넣어 준다.
    // 입력(키 1~4)과 자동 전투는 여기 들어 있는 스킬만 쓴다.
    void setSlots(const std::array<int, kSkillSlots>& s);  // 궁극기는 칸에 넣지 않는다(빠진다)

    // 보기 크기(charScale)를 판정에도 쓴다(2026-11-17). Game이 설정이 바뀔 때마다 넣어 준다.
    // 몸 반지름은 항상, 스킬 반경은 scale_with_size 를 켠 스킬만 따라 커진다.
    void setSizeScale(float s) { sizeScale_ = s > 0.f ? s : 1.f; }
    // 스킬 판정 반경. scale_with_size 를 켠 스킬만 보기 크기를 따라 커진다.
    float skillRange(const SkillDef& s) const;
    float skillRadius(const SkillDef& s) const { return s.scaleWithSize ? s.radius * sizeScale_ : s.radius; }
    std::optional<SoulfireBeam> soulfireBeam(bool includeLanding = false) const;
    std::optional<SoulfireBeam> soulfireBeamFor(const DragonActor& d, bool includeLanding = false) const;
    float sizeScale() const { return sizeScale_; }
    const std::array<int, kSkillSlots>& slots() const { return slots_; }
    // 칸 번호 -> 스킬 목록 번호. 빈 칸이면 -1.
    int slotSkill(int slot) const {
        return (slot < 0 || slot >= kSkillSlots) ? -1 : slots_[static_cast<size_t>(slot)];
    }
    bool slotReady(int slot) const { return skillReady(slotSkill(slot)); }

    std::vector<WorldEvent> takeEvents();

    const std::vector<Enemy>& enemies() const { return enemies_; }
    // Full while touching an active pool; counts down after contact ends.
    float moltenStatusRemaining(const Enemy& enemy) const;
    // 화면에 아직 움직이는 효과·글자가 남아 있는가(조용할 때 그리기를 줄이는 판단에 쓴다)
    bool hasActiveFx() const {
        if (!fx_.empty() || !texts_.empty() || !soulShackles_.empty() || !manifestations_.empty() || dragon_.riftLash || dragon_.recallFlight || dragon_.recallAnchor) return true;
        for (const auto& member : party_)
            if (member.actor.riftLash || member.actor.recallFlight || member.actor.recallAnchor) return true;
        return false;
    }
    std::vector<Enemy>& enemiesMutable() { return enemies_; }
    const std::vector<SkyRiftZone>& skyRifts() const { return skyRifts_; }
    const std::vector<TwinShearZone>& twinShears() const { return twinShears_; }
    const std::vector<AttackZone>& zones() const { return zones_; }
    const std::vector<EnemyShot>& enemyShots() const { return enemyShots_; }
    const std::vector<Projectile>& projectiles() const { return projectiles_; }
    const std::vector<DotZone>& dots() const { return dots_; }
    const std::vector<Fx>& fx() const { return fx_; }
    const std::vector<SoulShackle>& soulShackles() const { return soulShackles_; }
    const std::vector<AncestralManifestation>& manifestations() const { return manifestations_; }
    const std::vector<FloatText>& texts() const { return texts_; }

    void addText(const std::string& text, Vec2 pos, uint32_t color, float size = 16.f, float dur = 1.0f);
    void addFx(FxType type, Vec2 a, Vec2 b, float radius, float dur, uint32_t color);
    // v1.6: 스킬의 fx 설정을 붙여서 넣는다. s.fx 가 비어 있으면 addFx 와 완전히 같다
    // (shapeDur 를 그대로 쓰고 단계만 비율로 나눈다) — 기존 스킬의 보이는 모습이 바뀌지 않는다.
    void addSkillFx(const SkillDef& s, FxType fallback, Vec2 a, Vec2 b, float radius, float shapeDur,
                    uint32_t color);

    // 통계(밸런스 시뮬레이션용)
    int statDodges = 0;
    int statHitsTaken = 0;

    // v0.9 싸울 때 유지할 간격(0 근접 / 1 중간 / 2 바깥). 스킬 수동·자동에서 AI가 지킨다.
    void setKeepRange(int v) { keepRange_ = v; }
    int keepRange() const { return keepRange_; }
    // 지금 설정과 해금된 스킬로 계산한 유지 거리
    float desiredRange() const;

private:
    uint64_t nextUltimatePayment_ = 1;
    std::optional<uint64_t> pendingUltimatePayment_;

    void wander(float dt);     // 애니메이션 진행을 포함하지 않는 배회(내부용)
    void pickBehavior();       // 다음 행동을 확률로 고르고 목적지를 정한다
    Vec2 randomRoamTarget(bool fly);
    float randomRoamX();
    float roamCursorX_ = 0.5f;
    int roamSide_ = 0;
    float randomGroundY();
    // 발이 영역 바닥에 닿는 세로 좌표. 영역이 얇으면 여기에 붙는다.
    float groundLine() const;
    Enemy* nearestEnemy(Vec2 from, float maxDist);
    Enemy* findEnemy(int id);
    void moveDragon(float dt, Vec2 dir, float speedMul);
    void dragonAi(float dt, bool castSkills, const PlayerInput& in, bool allowManual);
    int keepRange_ = 0;
    std::array<int, kSkillSlots> slots_{-1, -1, -1, -1};
    // T7: 동료를 잠깐 dragon_ 자리에 바꿔 넣어 같은 코드(AI·피격·예고)를 그대로 쓴다.
    std::vector<PartyMember> party_;
    int swappedAlly_ = -1;
    // Account for persistent impacts after the caster has returned to its own party slot.
    int defenseDamageOverride_=-2;
    int defenseDamageOwner() const {return defenseDamageOverride_==-2?swappedAlly_:defenseDamageOverride_;}
    struct DamageScope {
        int& slot; int before;
        DamageScope(int& where,int owner):slot(where),before(where){slot=owner;}
        ~DamageScope(){slot=before;}
    };
    // 분열은 damageEnemy 안에서 정하고 실제로 낳는 것은 프레임 끝에서 한다(적 목록을 도는 중에 늘리면 안 된다).
    struct PendingSplit { EnemyKind kind; int level; Vec2 at; int count; int parentId; EnemyKind parentKind; int defenseLane=-1; float defenseLaneOffset=0.f; };
    std::vector<PendingSplit> pendingSplits_;
    int aliveChildren(int parentId) const;
    void swapAlly(int k);
    void controlDragon(float dt, CombatMode mode, const PlayerInput& in, bool ultimateInput);
    int nearestDragonFor(Vec2 from) const;  // -1 = 조작 드래곤, k = 동료, -2 = 모두 쓰러짐
    bool updateEnemy(Enemy& e, float dt);   // true 면 enemies_ 가 바뀌었으니 이번 프레임은 멈춘다
    bool ultimateRequested_ = false;
    void autoFillSlots();  // 빈 칸을 해제된 액티브로 채운다(이미 든 칸은 그대로)
    bool castSkill(int i, bool aiChoice, Vec2 moveInput = {});  // i = 스킬 목록 번호
    bool castSkillImpl(int i, bool aiChoice, Vec2 moveInput);
    void addReforgeHeat(int amount);
    void advanceReforge(float dt);
    MoltenCastRef newMoltenCast(const SkillDef& skill);
    void addMoltenPool(const MoltenCastRef& cast, const Enemy& target);
    unsigned nextMoltenOwner_ = 1;
    struct MoltenContact { float activeTime = 0.f, damage = 0.f; int owner = -1; };
    MoltenContact moltenContact(const Enemy& e, float after = 0.f) const;
    void advanceMoltenDeposit(float dt);
    void clearMoltenDeposit();
    void advanceRiftLash(float dt, bool combatEnded = false);
    void hitLine(Vec2 start, Vec2 end, float radius, float damage, bool detonatesCurse = false,
                 const MoltenCastRef& molten = {});
    void hitBreathTick(BreathCast& cast, const SkillDef& skill);
    bool recallLandingClear(Vec2 pos) const;
    std::optional<Vec2> recallLanding(Vec2 from, Vec2 to) const;
    void advanceRecall(float dt);
    void advanceBreath(float dt, bool combatEnded = false);
    // 2026-11-18: 타격 프레임 스킬. 타격 전에 끊기면 쿨타임의 일부를 돌려준다.
    void advanceProcession(float dt);
    bool advanceProcessionWaves(ProcessionCast& cast, const SkillDef& skill, float dt);
    const Enemy* chooseProcessionTarget(ProcessionCast& cast, Vec2 from) const;
    void cancelProcession();
    void advanceBoneShot(Projectile& shot, BoneShotFlight& flight, float dt);
    void advanceSkillCast(float dt, bool combatEnded = false);
    void advanceSoulfire(SkillCast& cast, const SkillDef& skill, float previous);
    std::optional<SoulfireBeam> soulfireBeamAt(Vec2 position, const SkillCast& cast, const SkillDef& skill) const;
    void cancelSkillCast(float refundRatio);
    void spawnAnchoredFx(const SkillDef& s, bool facingLeft);
    bool skillCastLocked() const {
        return dragon_.skillCast && !dragon_.skillCast->redLaw && dragon_.skillCast->elapsed < dragon_.skillCast->lockTime;
    }
    // v1.4 패시브 PassiveOnKill. 적을 쓰러뜨렸을 때 damageEnemy가 부른다.
    void onEnemyKilled(Vec2 at);
    bool bindSoulShackles(const SkillDef& skill, int index);
    bool soulShackled(int enemyId) const;
    void recordSoulShackleDamage(const Enemy& source, float lostHp);
    void addSoulTear(const Enemy& e, bool primary);
    void advanceSoulShackles(float dt);
    bool canManifest(const DragonActor& owner, int slot) const;
    void advanceManifestations(float dt);
    void clearManifestations();
    void basicAttack(float dt);
    void advanceSteelAttack(float dt);
    void advanceCoreOverheat(float dt);
    bool placeDemonSpire(int skillIndex, const SkillDef& skill, bool aiChoice);
    void advanceDemonSpire(DragonActor& actor, float dt);
    void advanceHeatBladeStorm(float dt);
    void advanceHeatBladeFlight(Projectile& shot, float dt);
    void advanceCarpetCast(float dt, Vec2 recoveryInput);
    void advanceCarpetFlight(Projectile& shot, float dt);
    void clearCarpetBombardment();
    void advanceSteelBasicFlight(Projectile& shot, float dt);
    void advanceShatterburst(Projectile& shot, float dt);
    void advanceWingGust(Projectile& shot, float dt);
    void advanceWingBurn(Enemy& e, float dt);
    void beginBoneShot(int skillIndex, const Enemy& target, bool basic);
    void updateEnemies(float dt);
    void enemyAttack(Enemy& e);
    void resolveZone(const AttackZone& z, CombatMode mode);
    // 조작 드래곤과 동료 중 inside(드래곤 위치, 닿는 여유) 가 참인 드래곤에게 피해를 준다.
    // 회피 규칙은 예고 판정과 같다. maxHits 마리까지 맞히고 맞힌 수를 돌려준다.
    int hitDragons(const std::function<bool(Vec2, float)>& inside, float damage, CombatMode mode, int maxHits = 99);
    void updateEnemyShots(float dt, CombatMode mode);
    void resolveFurnaceGate(float dt);
    void advanceEmberSweep(float dt);
    void recordAbyssSkillHit(int skillIndex, bool& credited);
    void recordDelayedAbyssHit(int skillIndex,bool& credited,int defenseOwner);
    void recordAbyssBasicHit();
    void announceAbyssMark(int before);
    bool damageEnemy(Enemy& e, float raw, bool showNumber = true, bool detonatesCurse = false,
                     const MoltenCastRef& molten = {},bool terrain=false,bool shackleEcho=false);
    void damageDragon(float raw,bool hunter=false,bool ignoreArmor=false);
    float dragonDodgeChance() const;

    RectF bounds_{0.f, 0.f, 1280.f, 720.f};
    unsigned nextSoulfireCastId_ = 1;
    float sizeScale_ = 1.f;  // 보기 크기. 판정에 쓰는 몸·스킬 반경을 여기에 곱한다
    bool confining_ = false;   // 띠로 내려가는 중
    RectF confineBand_{};
    std::optional<RectF> projectileViewport_;
    Rng rng_;
    Rng soulfireVisualRng_{0xA65E10u};
    DragonActor dragon_;
    std::vector<Enemy> enemies_;
    void advanceSkyRifts(float dt);
    std::vector<SkyRiftZone> skyRifts_;
    void advanceTwinShears(float dt);
    bool twinShearCarries(int enemyId) const;
    std::vector<TwinShearZone> twinShears_;
    std::vector<AttackZone> zones_;
    std::vector<EnemyShot> enemyShots_;
    std::vector<Projectile> projectiles_;
    std::vector<DotZone> dots_;
    std::vector<Fx> fx_;
    std::vector<SoulShackle> soulShackles_;
    std::vector<AncestralManifestation> manifestations_;
    DragonActor* manifestationDamageActor_ = nullptr;
    DragonActor* manifestationOwner(int owner) {
        return owner==swappedAlly_ || owner<0 ? &dragon_ :
            owner<static_cast<int>(party_.size()) ? &party_[static_cast<size_t>(owner)].actor : nullptr;
    }
    struct ManifestationCredit {
        DragonActor*& slot;
        DragonActor* previous;
        ManifestationCredit(DragonActor*& where, DragonActor* owner):slot(where),previous(where) {
            if(owner) slot=owner;
        }
        ~ManifestationCredit(){slot=previous;}
    };
    std::vector<FloatText> texts_;
    std::vector<WorldEvent> events_;
    bool defenseCombat_ = false;
    Vec2 defenseCenter_{};
    float defenseRadius_=0.f, defenseGate_=0.f, defenseDragonReach_=-1.f;
    std::array<int,8> defenseOwners_{};
    std::array<bool,4> defenseTerrainGuard_{};
    bool onDefenseMap() const { return defenseCombat_ && defenseRadius_>0.f; }
    Vec2 limitDefenseMap(Vec2 pos,float margin=0.f) const;
    Vec2 clampDragonPosition(Vec2 pos) const;
    const RectF& projectileFlightBounds() const {
        return onDefenseMap() && projectileViewport_?*projectileViewport_:bounds_;
    }
    void confineDefenseEnemies();
    int defenseSpawnSlots_ = 0;
    int nextEnemyId_ = 1;
    CombatMode currentMode_ = CombatMode::SkillManual;
};

float mitigate(float raw, float def);

}  // namespace dt
