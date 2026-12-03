static void testDemonBackdraft(Species demon) {
    const auto& def = speciesDef(demon);
    CHECK(def.skills.size() >= 5);
    if (def.skills.size() < 5) return;
    const auto& sk = def.skills[4];
    CHECK(sk.demonBackdraft && sk.kind == SkillKind::Line && sk.unlockLevel == 11);
    const auto init = [&](World& w, bool left = false, float scale = 1.f, int level = 11) {
        w.setBounds(kDesk);
        w.setSizeScale(scale);
        w.setupDragon(demon, level, 0.f, {660.f, 395.f});
        w.setSlots({4, -1, -1, -1});
        w.dragon().basicCd = 10000.f;
        w.dragon().facing = {left ? -1.f : 1.f, 0.f};
    };
    const auto spawn = [&](World& w, Vec2 pos) {
        auto& e = w.spawnEnemy(defaultMelee(), 1, pos, false);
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
    World w;
    init(w);
    const Vec2 mouth = position(w, false);
    const Vec2 ray = backdraft::direction(false), cross{-ray.y, ray.x};
    const Vec2 far = mouth + ray * 213.f;
    const int primary = spawn(w, far + cross * 10.f);
    const int behind = spawn(w, mouth - ray * 100.f);  // closer than the main target, on the wrong side
    const int outside = spawn(w, mouth + ray * 120.f + cross * 92.f);
    const int near = spawn(w, mouth + ray * 48.f + cross * 53.f);  // rejects cylindrical footprint
    const int late = spawn(w, mouth + ray * 169.f + cross * -104.f);
    w.updateCombat(0.f, CombatMode::Direct, fire);
    CHECK(w.dragon().breath && w.dragon().breath->demonBackdraft && w.dragon().breath->aim.x > 0.f);
    if (!w.dragon().breath) return;
    CHECK(distance(w.dragon().breath->origin, mouth) < .001f);
    CHECK(w.dragon().breath->length() == backdraft::end);
    const auto start = w.dragon().pos;
    PlayerInput reverse{};
    reverse.moveX = -1.f;
    w.updateCombat(.299f, CombatMode::Direct, reverse);
    CHECK(enemy(w, primary).hp == 1000.f && distance(w.dragon().pos, start) < .001f &&
          w.dragon().facing.x > 0.f);
    w.updateCombat(.0011f, CombatMode::Direct, {});
    const float tick = mitigate(w.dragon().attack() * sk.power / backdraft::ticks, 0.f);
    CHECK(std::fabs(enemy(w, primary).hp - (1000.f - tick)) < .01f);
    CHECK(enemy(w, near).hp == 1000.f && enemy(w, behind).hp == 1000.f && enemy(w, outside).hp == 1000.f);
    CHECK(enemy(w, primary).breathSlowLeft == 0.f);
    enemy(w, late).pos = mouth + ray * 118.f - cross * 12.f;
    w.updateCombat(.901f, CombatMode::Direct, {});
    CHECK(w.dragon().breath && w.dragon().breath->ticksApplied == backdraft::ticks);
    CHECK(std::fabs(enemy(w, primary).hp - (1000.f - 6.f * tick)) < .02f);
    CHECK(std::fabs(enemy(w, late).hp - (1000.f - 5.f * tick)) < .02f);
    CHECK(enemy(w, near).hp == 1000.f && enemy(w, behind).hp == 1000.f && enemy(w, outside).hp == 1000.f);
    w.updateCombat(.4f, CombatMode::Direct, {});
    CHECK(!w.dragon().breath);
    CHECK(std::fabs(enemy(w, primary).hp - (1000.f - 6.f * tick)) < .02f);
    World locked;
    init(locked, false, 1.f, 10);
    spawn(locked, {790.f, 395.f});
    locked.updateCombat(0.f, CombatMode::Direct, fire);
    CHECK(!locked.dragon().breath);
    World mirrored;
    init(mirrored, true, 1.5f);
    const auto mirrorMouth = position(mirrored, true);
    const auto mirrorRay = backdraft::direction(true);
    const int leftTarget = spawn(mirrored, mirrorMouth + mirrorRay * 160.f);
    const int rightTarget = spawn(mirrored, mirrorMouth - mirrorRay * 120.f);
    mirrored.updateCombat(0.f, CombatMode::Direct, fire);
    CHECK(mirrored.dragon().breath && mirrored.dragon().breath->facingLeft &&
          std::fabs(mirrored.dragon().breath->radius - 1.5f * sk.radius) < .01f);
    mirrored.updateCombat(.33f, CombatMode::Direct, {});
    CHECK(enemy(mirrored, leftTarget).hp < 1000.f && enemy(mirrored, rightTarget).hp == 1000.f);
}
