#pragma once

#include <vector>
#include "core/MathUtil.h"

namespace dt::demonSpire {

inline constexpr float placement = 102.f;
inline constexpr float apex = 70.f;
inline constexpr float fireTime = .67f, detonationTime = 1.57f, impactLife = .38f;
inline constexpr float lifetime = 4.58f;
inline constexpr float maxLifetime = lifetime * 2.f;
inline constexpr float extensionPerBurst = .75f;
inline constexpr float rearm = .22f;
inline constexpr float linkTime = detonationTime - fireTime;

struct Link {
    int target = 0;
    Vec2 contact;
};
struct Spire {
    Vec2 foot;
    float scale = 1.f;
    float attackRadius = 0.f;
    int skillIndex = -1;
    bool playerOwned = false;
    bool passiveCredited = false;
    float damage = 0.f;
    float age = 0.f;
    float expiresAt = lifetime;
    float nextFire = fireTime;
    float lastImpactAt = -impactLife;
    bool fired = false;
    std::vector<Link> links;
    std::vector<Vec2> impacts;

    Vec2 nozzle() const { return foot - Vec2{0.f, apex * scale}; }
};

}  // namespace dt::demonSpire
