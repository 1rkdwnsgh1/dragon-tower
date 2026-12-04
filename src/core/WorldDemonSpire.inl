// Implementation included from World.cpp inside namespace dt.
bool World::placeDemonSpire(int skillIndex, const SkillDef& skill, bool aiChoice) {
    auto& actor = dragon_;
    if (speciesDef(actor.species).key != "demon" || !actor.alive || actor.flying || actor.held ||
        actor.dashTime > 0.f || actor.demonSpire || (actor.riftLash && !actor.riftLash->hit)) return false;

    const float scale = sizeScale_;
    const float reach = skill.range * (skill.scaleWithSize ? scale : 1.f);
    if (reach <= 0.f) return false;
    const float direction = actor.facing.x < 0.f ? -1.f : 1.f;
    const float margin = std::min(bounds_.w * .5f, 24.f * scale);
    const float x = std::clamp(actor.pos.x + direction * demonSpire::placement * scale,
                               bounds_.x + margin, bounds_.right() - margin);
    const float y = std::clamp(actor.pos.y + cfg::kDragonRadius, bounds_.y, bounds_.bottom());
    const Vec2 foot{x, y};
    // Direct players can pre-place; auto-cast uses the same center test as acquisition.
    if (aiChoice && std::none_of(enemies_.begin(), enemies_.end(), [&](const Enemy& e) {
            return e.alive && !e.hopping() && distance(foot, e.pos) <= reach;
        })) return false;
    actor.demonSpire.emplace();
    auto& spire = *actor.demonSpire;
    spire.foot = foot;
    spire.scale = scale;
    spire.attackRadius = reach;
    spire.skillIndex = skillIndex;
    spire.playerOwned = swappedAlly_ < 0;
    spire.damage = actor.attack() * skill.power;
    actor.animTime = 0.f;
    return true;
}

void World::advanceDemonSpire(DragonActor& actor, float dt) {
    if (!actor.demonSpire || dt <= 0.f) return;
    auto& spire = *actor.demonSpire;
    const float end = spire.age + dt;
    constexpr float epsilon = 1.e-6f;
    const auto eligible = [&](const Enemy& e) {
        return e.alive && !e.hopping() && distance(spire.foot, e.pos) <= spire.attackRadius;
    };
    const auto pruneLinks = [&] {
        auto it = std::remove_if(spire.links.begin(), spire.links.end(), [&](demonSpire::Link& link) {
            const Enemy* e = findEnemy(link.target);
            if (!e || !eligible(*e)) return true;
            link.contact = e->pos;
            return false;
        });
        spire.links.erase(it, spire.links.end());
    };
    while (true) {
        const float at = spire.fired ? spire.nextFire + demonSpire::linkTime : spire.nextFire;
        if (at > end + epsilon || at > spire.expiresAt + epsilon) break;
        if (!spire.fired) {
            spire.fired = true;
            for (const Enemy& e : enemies_)
                if (eligible(e)) spire.links.push_back({e.id, e.pos});
        } else {
            pruneLinks();
            spire.impacts.clear();
            for (const auto& link : spire.links) {
                // Damage can spawn enemies and reallocate enemies_; resolve IDs afresh.
                if (Enemy* e = findEnemy(link.target); e && eligible(*e) && damageEnemy(*e,spire.damage)) {
                    spire.impacts.push_back(link.contact);
                    spire.expiresAt = std::min(demonSpire::maxLifetime,spire.expiresAt + demonSpire::extensionPerBurst);
                    if (spire.playerOwned) recordAbyssSkillHit(spire.skillIndex,spire.passiveCredited);
                }
            }
            if (!spire.impacts.empty()) spire.lastImpactAt = at;
            spire.links.clear();
            spire.fired = false;
            spire.nextFire = at + demonSpire::rearm;
        }
    }
    spire.age = std::min(end,spire.expiresAt);
    if (spire.age >= spire.lastImpactAt + demonSpire::impactLife) spire.impacts.clear();
    if (spire.age + epsilon >= spire.expiresAt) { actor.demonSpire.reset(); return; }
    if (spire.fired) pruneLinks();
}
