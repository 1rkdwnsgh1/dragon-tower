#pragma once

#include <array>
#include <cstddef>
#include <optional>

#include "core/MathUtil.h"

namespace dt::demonSpire {

// Ground anchor, elevated source and scheduled shots share one world scale.
inline constexpr float placement = 102.f;
inline constexpr float apex = 64.f;
inline constexpr float boltSpeed = 620.f;
inline constexpr float boltLifetime = .55f;
inline constexpr float impactLife = .22f;
inline constexpr float lifetime = 4.58f;
inline constexpr std::array<float, 5> fireTimes{{.55f, 1.36f, 2.17f, 2.98f, 3.79f}};

struct Bolt {
    int target = 0;
    Vec2 position;
    Vec2 direction;
    float left = boltLifetime;
};

struct Spire {
    Vec2 foot;
    Vec2 castFrom;
    float scale = 1.f;
    float attackRadius = 0.f;
    int skillIndex = -1;
    bool playerOwned = false;
    bool passiveCredited = false;
    float damage = 0.f;
    float age = 0.f;
    std::size_t nextShot = 0;
    std::optional<Bolt> bolt;
    float impactLeft = 0.f;
    Vec2 impact;
    Vec2 impactDirection;

    Vec2 nozzle() const { return foot - Vec2{0.f, apex * scale}; }
};

}  // namespace dt::demonSpire
