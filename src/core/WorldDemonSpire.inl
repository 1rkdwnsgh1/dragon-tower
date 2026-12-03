// Implementation included from World.cpp inside namespace dt.
bool World::placeDemonSpire(int skillIndex, const SkillDef& skill, bool aiChoice) {
    auto& actor = dragon_;
    if (speciesDef(actor.species).key != "demon" || !actor.alive || actor.flying || actor.held ||
        actor.dashTime > 0.f || actor.demonSpire || (actor.riftLash && !actor.riftLash->hit)) return false;

    const float scale = sizeScale_;
    const float reach = skill.range * (skill.scaleWithSize ? scale : 1.f);
    if (reach <= 0.f) return false;
    const float direction = actor.facing.x < 0.f ? -1.f : 1.f;
    const Vec2 castFrom = actor.pos + Vec2{direction * 22.f * scale, -14.f * scale};
    const float margin = std::min(bounds_.w * .5f, 24.f * scale);
    const float x = std::clamp(actor.pos.x + direction * demonSpire::placement * scale,
                               bounds_.x + margin, bounds_.right() - margin);
    const float y = std::clamp(actor.pos.y + cfg::kDragonRadius, bounds_.y, bounds_.bottom());
    const Vec2 foot{x, y};
    // Direct players can prepare an empty position; AI keeps its cooldown if it has no shot.
    if (aiChoice && !nearestEnemy(foot, reach)) return false;
    actor.demonSpire.emplace();
    auto& spire = *actor.demonSpire;
    spire.foot = foot;
    spire.castFrom = castFrom;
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
    const float end = std::min(spire.age + dt, demonSpire::lifetime);
    auto advanceBolt = [&](float elapsed) {
        spire.impactLeft = std::max(0.f, spire.impactLeft - elapsed);
        if (!spire.bolt || elapsed <= 0.f) return;
        auto& bolt = *spire.bolt;
        Enemy* enemy = findEnemy(bolt.target);
        if (!enemy || enemy->hopping()) {
            spire.bolt.reset();
            return;
        }
        const Vec2 delta = enemy->pos - bolt.position;
        const float length = delta.length();
        const float speed = demonSpire::boltSpeed * spire.scale;
        const float travel = std::min(bolt.left, elapsed);
        const Vec2 aim = length > .001f ? delta * (1.f / length) : bolt.direction;
        const float arrival = std::max(0.f, length - enemy->radius * .47f) / speed;
        if (arrival <= travel) {
            spire.impact = bolt.position + aim * (arrival * speed);
            spire.impactDirection = aim;
            spire.impactLeft = std::max(0.f, demonSpire::impactLife - (elapsed - arrival));
            spire.bolt.reset();
            if (damageEnemy(*enemy, spire.damage) && spire.playerOwned)
                recordAbyssSkillHit(spire.skillIndex, spire.passiveCredited);
            return;
        }
        bolt.position += aim * (travel * speed);
        bolt.direction = aim;
        bolt.left -= travel;
        if (bolt.left <= 1.e-6f) spire.bolt.reset();
    };

    float cursor = spire.age;
    while (spire.nextShot < demonSpire::fireTimes.size() &&
           end + 1.e-6f >= demonSpire::fireTimes[spire.nextShot]) {
        const float mark = std::min(end, demonSpire::fireTimes[spire.nextShot++]);
        advanceBolt(mark - cursor);
        cursor = mark;
        if (Enemy* e = nearestEnemy(spire.foot, spire.attackRadius)) {
            const Vec2 origin = spire.nozzle();
            spire.bolt = demonSpire::Bolt{e->id, origin, (e->pos - origin).normalized()};
        }
    }
    advanceBolt(end - cursor);
    spire.age = end;
    if (spire.age + 1.e-6f >= demonSpire::lifetime) actor.demonSpire.reset();
}
