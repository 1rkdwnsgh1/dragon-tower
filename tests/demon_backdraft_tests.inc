static void testDemonBackdraft(Species demon) {
    const auto& def = speciesDef(demon);
    CHECK(def.skills.size() >= 5);
    if (def.skills.size() < 5) return;
    const auto& sk = def.skills[4];
    CHECK(sk.demonBackdraft && sk.kind == SkillKind::Line && sk.unlockLevel == 11);
    Species revenant{};
    const bool found = speciesFromKey("revenant", revenant);
    CHECK(found);
    if (found) {
        const auto& skills = speciesDef(revenant).skills;
        const auto ref = std::find_if(skills.begin(),skills.end(),[](const SkillDef& s) {
            return s.layeredBreath == "bonestorm" && s.sustainedBreath;
        });
        CHECK(ref != skills.end());
        if (ref != skills.end()) CHECK(std::fabs(ref->power-sk.power) < .001f);
    }
    BreathCast benchmark{};
    benchmark.sustained = true;
    CHECK(backdraft::firstHit == BreathCast::impactTime && backdraft::ticks == BreathCast::sustainedTicks &&
          backdraft::interval == BreathCast::tickInterval && std::fabs(backdraft::end-benchmark.length()) < .001f);
    CHECK(std::fabs(sk.radius - backdraft::baseRadius) < .001f &&
          std::fabs(sk.range - backdraft::baseRange) < .001f && !sk.detonatesCurse);
    // Wide near the mouth, long enough to match the image, and narrow at its transparent end.
    for (bool left : {false, true}) {
        const Vec2 ray = backdraft::direction(left, {left ? -100.f : 100.f, 32.f}, 50.f);
        const Vec2 normal = Vec2{-ray.y, ray.x} * (left ? -1.f : 1.f);
        for (float scale : {1.f, 1.5f}) {
            const auto contains = [&](float x, float y, float reach = 0.f) {
                return backdraft::intersects((ray*x + normal*y)*scale, ray,
                                             sk.range*scale, sk.radius*scale, reach*scale);
            };
            CHECK(contains(45.f, 83.f) && !contains(45.f, 108.f));
            CHECK(contains(45.f, 104.f, 10.f));
            CHECK(contains(490.f, 24.f) && !contains(490.f, 90.f));
            CHECK(contains(620.f, 0.f) && !contains(620.f, 45.f) && !contains(653.f, 0.f));
        }
    }
    const auto init = [&](World& w, bool left = false, float scale = 1.f, int level = 11) {
        w.setBounds(kDesk);
        w.setSizeScale(scale);
        w.setupDragon(demon, level, 0.f, {660.f, 395.f});
        w.setSlots({4, -1, -1, -1});
        w.dragon().basicCd = 10000.f;
        w.dragon().facing = {left ? -1.f : 1.f, 0.f};
    };
    const auto spawn = [&](World& w, Vec2 pos, int level = 11, EnemyKind kind = defaultMelee()) {
        auto& e = w.spawnEnemy(kind, level, pos, false);
        e.radius = 12.f;
        e.stun = 300.f;
        e.hp = e.maxHp = 1000.f;
        e.def = 0.f;
        return e.id;
    };
    const auto enemy = [](World& w, int id) -> Enemy& {
        auto& list = w.enemiesMutable();
        return *std::find_if(list.begin(), list.end(), [id](const Enemy& e) { return e.id == id; });
    };
    PlayerInput fire{};
    fire.skill[0] = true;
    const auto position = [&](World& w, bool left) {
        return backdraft::mouth(w.dragon().pos, left,
            cfg::kDragonRadius * 3.f * w.sizeScale() *
                def.anims[static_cast<int>(AnimState::Attack)].renderScale, cfg::kDragonRadius);
    };
    const auto flatCenter = [&](World& w) {
        return w.dragon().pos.y + cfg::kDragonRadius - 12.f*w.sizeScale();
    };
    World w;
    init(w);
    const Vec2 mouth = position(w, false);
    const int primary = spawn(w, {mouth.x+211.f, flatCenter(w)});
    const int behind = spawn(w, {mouth.x-105.f,flatCenter(w)+60.f});
    w.updateCombat(0.f, CombatMode::Direct, fire);
    CHECK(w.dragon().breath && w.dragon().breath->demonBackdraft);
    if (!w.dragon().breath) return;
    CHECK(w.dragon().breath->aim.x == 1.f && w.dragon().breath->aim.y == 0.f);
    CHECK(distance(w.dragon().breath->origin, mouth) < .001f);
    CHECK(w.dragon().breath->length() == backdraft::end);
    const int outside = spawn(w, mouth + Vec2{120.f,114.f});
    const int near = spawn(w, mouth + Vec2{48.f,66.f});  // Wider visible core right after the mouth.
    const int late = spawn(w, mouth + Vec2{169.f,-120.f});
    const int body = spawn(w, w.dragon().pos);
    const int seam = spawn(w, mouth + Vec2{5.f,-25.f});
    const int far = spawn(w, mouth + Vec2{498.f,0.f});
    const int thinTipOutside = spawn(w, mouth + Vec2{620.f,48.f});
    const auto start = w.dragon().pos;
    PlayerInput reverse{};
    reverse.moveX = -1.f;
    w.updateCombat(backdraft::firstHit-.001f, CombatMode::Direct, reverse);
    CHECK(enemy(w, primary).hp == 1000.f && distance(w.dragon().pos, start) < .001f &&
          w.dragon().facing.x > 0.f);
    const float tick = mitigate(w.dragon().attack() * sk.power / backdraft::ticks, 0.f);
    w.updateCombat(.0011f, CombatMode::Direct, {});
    CHECK(w.dragon().abyssLedger.marks == 1);
    CHECK(std::fabs(enemy(w, primary).hp - (1000.f - tick)) < .02f);
    for (int id : {near, body, seam, far})
        CHECK(std::fabs(enemy(w, id).hp - (1000.f - tick)) < .02f);
    for (int id : {behind, outside, thinTipOutside}) CHECK(enemy(w, id).hp == 1000.f);
    CHECK(enemy(w, primary).breathSlowLeft > 0.f && enemy(w, primary).breathMoveFactor == 0.f);
    enemy(w, late).pos = w.dragon().pos + Vec2{-18.f, 27.f};
    w.updateCombat((backdraft::ticks-1)*backdraft::interval + .001f, CombatMode::Direct, {});
    CHECK(w.dragon().breath && w.dragon().breath->ticksApplied == backdraft::ticks);
    CHECK(std::fabs(enemy(w, primary).hp - (1000.f - backdraft::ticks*tick)) < .03f);
    CHECK(std::fabs(enemy(w, late).hp - (1000.f - (backdraft::ticks-1)*tick)) < .03f);
    for (int id : {near, body, seam, far})
        CHECK(std::fabs(enemy(w, id).hp - (1000.f - backdraft::ticks*tick)) < .03f);
    for (int id : {behind, outside, thinTipOutside}) CHECK(enemy(w, id).hp == 1000.f);
    w.updateCombat(backdraft::end-(backdraft::firstHit+(backdraft::ticks-1)*backdraft::interval)+.01f,
                   CombatMode::Direct, {});
    CHECK(!w.dragon().breath);

    World locked;
    init(locked, false, 1.f, 10);
    spawn(locked, {790.f, 395.f});
    locked.updateCombat(0.f, CombatMode::Direct, fire);
    CHECK(!locked.dragon().breath);

    for (bool left : {false,true}) {
        const float sign = left ? -1.f : 1.f;
        for (float height : {-82.f, 0.f, 82.f}) {
            World test;
            init(test,left,1.5f);
            const Vec2 m = position(test,left);
            const int active = spawn(test, {m.x+sign*170.f, flatCenter(test)+height});
            const int reverseTarget = spawn(test, {m.x-sign*177.f,flatCenter(test)});
            test.updateCombat(0.f, CombatMode::Direct, fire);
            CHECK(test.dragon().breath && test.dragon().breath->facingLeft == left);
            if (!test.dragon().breath) continue;
            const Vec2 aim = test.dragon().breath->aim;
            CHECK(aim.x * sign > .7f);
            CHECK(height == 0.f ? aim.y == 0.f : aim.y * height > 0.f);
            CHECK(std::fabs(test.dragon().breath->radius-1.5f*sk.radius) < .01f);
            CHECK(std::fabs(test.dragon().breath->range-1.5f*sk.range) < .01f);
            test.updateCombat(backdraft::firstHit+.01f, CombatMode::Direct, {});
            CHECK(enemy(test,active).hp < 1000.f && enemy(test,reverseTarget).hp == 1000.f);
        }
    }
    // Real ticks share Revenant's level/role rules, without copying its curse detonation.
    for (bool left : {false, true}) {
        const float sign = left ? -1.f : 1.f;
        for (const auto& [kind, level] : {std::pair{defaultMelee(),10}, std::pair{defaultMelee(),11},
                                          std::pair{defaultMelee(),13}, std::pair{defaultMelee(),32},
                                          std::pair{defaultBoss(),10}}) {
            World control;
            init(control, left);
            const Vec2 pos{position(control,left).x + sign*154.f, flatCenter(control)};
            const int id = spawn(control, pos, level, kind);
            enemy(control,id).curseStacks = 3;
            enemy(control,id).curseRemaining = 5.f;
            control.updateCombat(0.f, CombatMode::Direct, fire);
            control.updateCombat(backdraft::firstHit-.001f, CombatMode::Direct, {});
            const Vec2 before = enemy(control,id).pos;
            control.updateCombat(.002f, CombatMode::Direct, {});
            const auto& hit = enemy(control,id);
            CHECK(std::fabs(hit.hp - (1000.f - tick)) < .02f && hit.curseStacks == 3);
            if (kind == defaultBoss()) {
                CHECK(hit.breathSlowLeft == 0.f && distance(hit.pos,before) < .01f);
            } else {
                const int gap = level - 11;
                const float expectedFactor = gap <= 0 ? 0.f : std::min(.75f,.30f+.05f*gap);
                CHECK(hit.breathSlowLeft > .24f && std::fabs(hit.breathMoveFactor-expectedFactor) < .001f);
                CHECK(std::fabs(hit.pos.x - before.x - (gap < 0 ? sign*12.f : 0.f)) < .01f);
            }
        }
    }

    World noTarget;
    init(noTarget);
    noTarget.updateCombat(0.f, CombatMode::Direct, fire);
    CHECK(noTarget.dragon().breath && noTarget.dragon().breath->aim.x == 1.f &&
          noTarget.dragon().breath->aim.y == 0.f);
}
