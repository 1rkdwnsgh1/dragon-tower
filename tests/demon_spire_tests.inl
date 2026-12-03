static void testDemonSpire(Species species) {
    const auto& skills = speciesDef(species).skills;
    CHECK(skills.size() > 5);
    if (skills.size() <= 5) return;
    const auto& skill = skills[5];
    CHECK(skill.demonSpire && skill.unlockLevel == 12);
    const auto setup = [&](World& w, int level = 12, float scale = 1.f) {
        w.setBounds(kDesk);
        w.setSizeScale(scale);
        w.setupDragon(species, level, 0.f, {400.f, 400.f});
        w.setSlots({5, -1, -1, -1});
        w.dragon().basicCd = 1000.f;
    };
    const auto add = [](World& w, float x, float y) {
        auto& e = w.spawnEnemy(defaultMelee(), 1, {x,y}, false);
        e.radius = 8.f;
        e.stun = 99.f;
        e.hp = e.maxHp = 5000.f;
        e.def = 0.f;
        return e.id;
    };
    const auto find = [](World& w, int id) -> Enemy& {
        return *std::find_if(w.enemiesMutable().begin(), w.enemiesMutable().end(),
            [&](const Enemy& e) { return e.id == id; });
    };
    const auto tick = [](World& w, float dt, const PlayerInput& in = {}) {
        w.updateCombat(dt, CombatMode::Direct, in);
    };
    PlayerInput cast;
    cast.skill[0] = true;
    World w;
    setup(w);
    const int first = add(w, 613.f, 400.f);
    const int second = add(w, 694.f, 401.f);
    const int third = add(w, 745.f, 435.f);
    tick(w, 0.f, cast);
    CHECK(w.dragon().demonSpire.has_value());
    if (!w.dragon().demonSpire) return;
    const auto& spire = *w.dragon().demonSpire;
    const auto foot = spire.foot;
    CHECK(std::fabs(foot.x - (400.f + demonSpire::placement)) < .01f);
    CHECK(std::fabs(foot.y - (400.f + cfg::kDragonRadius)) < .01f);
    CHECK(spire.skillIndex == 5 && spire.playerOwned && !spire.passiveCredited && w.dots().empty());
    CHECK(!w.skillReady(5));
    tick(w, .549f);
    CHECK(spire.nextShot == 0 && !spire.bolt);
    tick(w, .001f);
    CHECK(spire.nextShot == 1 && spire.bolt && spire.bolt->target == first);
    CHECK(find(w, first).hp == 5000.f);
    w.dragon().pos.x -= 100.f;
    tick(w, .30f);
    const float one = 5000.f - mitigate(w.dragon().attack() * skill.power, 0.f);
    CHECK(std::fabs(find(w, first).hp - one) < .01f && find(w, second).hp == 5000.f);
    CHECK(distance(spire.foot, foot) < .01f && spire.impactLeft > 0.f);

    find(w, first).pos.x = 1100.f;
    tick(w, .51f);
    CHECK(spire.nextShot == 2 && spire.bolt && spire.bolt->target == second);
    find(w, second).alive = false;
    tick(w, .30f);
    CHECK(!spire.bolt && find(w, third).hp == 5000.f);
    tick(w, .51f);
    CHECK(spire.nextShot == 3 && spire.bolt && spire.bolt->target == third);
    tick(w, .48f);
    CHECK(std::fabs(find(w, third).hp - one) < .01f);
    CHECK(w.dots().empty() && w.projectiles().empty());
    w.dragon().skillCd[5] = 0.f;
    tick(w, 0.f, cast);
    CHECK(w.dragon().demonSpire && spire.nextShot == 3);
    w.updateFx(0.f, true);
    CHECK(!w.dragon().demonSpire);

    World coarse;
    setup(coarse);
    const int still = add(coarse, 590.f, 430.f);
    tick(coarse, 0.f, cast);
    tick(coarse, demonSpire::lifetime);
    CHECK(!coarse.dragon().demonSpire);
    CHECK(std::fabs(find(coarse, still).hp - (5000.f - 5.f * (5000.f - one))) < .01f);

    World quiet;
    setup(quiet, 12, 1.5f);
    quiet.dragon().facing = {-1.f, 0.f};
    tick(quiet, 0.f, cast);
    CHECK(quiet.dragon().demonSpire && !quiet.skillReady(5));
    if (quiet.dragon().demonSpire) {
        const auto& s = *quiet.dragon().demonSpire;
        CHECK(std::fabs(s.foot.x - (400.f - demonSpire::placement * 1.5f)) < .01f);
        CHECK(std::fabs(s.attackRadius - skill.range * 1.5f) < .01f);
        tick(quiet, .55f);
        CHECK(s.nextShot == 1 && !s.bolt);
    }

    World locked;
    setup(locked, 11);
    tick(locked, 0.f, cast);
    CHECK(!locked.dragon().demonSpire);
}
