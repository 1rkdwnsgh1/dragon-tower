static void testDemonSpire(Species species) {
    const auto& skills = speciesDef(species).skills;
    CHECK(skills.size() > 5);
    if (skills.size() <= 5) return;
    const auto& skill = skills[5];
    CHECK(skill.demonSpire && skill.unlockLevel == 12);
    CHECK(std::fabs(skill.power - 3.1f) < .001f);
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
    const int a = add(w, 592.f, 475.f), b = add(w, 660.f, 370.f);
    const int exits = add(w, 698.f, 410.f), removed = add(w, 632.f, 430.f);
    const int outside = add(w, 850.f, 405.f);
    const float attackAtCast = w.dragon().attack();
    tick(w, 0.f, cast);
    CHECK(w.dragon().demonSpire);
    if (!w.dragon().demonSpire) return;
    auto& spire = *w.dragon().demonSpire;
    const Vec2 fixed = spire.foot;
    CHECK(std::fabs(fixed.x - (400.f + demonSpire::placement)) < .01f);
    CHECK(std::fabs(fixed.y - (400.f + cfg::kDragonRadius)) < .01f);
    CHECK(spire.skillIndex == 5 && spire.playerOwned && !spire.passiveCredited);
    CHECK(!w.skillReady(5));
    tick(w, demonSpire::fireTime - .01f);
    CHECK(!spire.fired && spire.links.empty());
    tick(w, .011f);
    CHECK(spire.fired && spire.links.size() == 4);
    CHECK(find(w,a).hp == 5000.f && find(w,b).hp == 5000.f);
    w.dragon().pos.x -= 100.f;
    find(w,a).pos.x += 26.f;
    find(w,exits).pos.x = 850.f;
    find(w,removed).alive = false;
    find(w,outside).pos.x = 660.f; // Arriving after acquisition never replaces a lost target.
    tick(w, .16f);
    CHECK(distance(spire.foot,fixed) < .001f && spire.links.size() == 2);
    for (const auto& link : spire.links)
        CHECK((link.target == a || link.target == b) && distance(link.contact, find(w,link.target).pos) < .001f);
    find(w,exits).pos.x = 690.f; // Re-entry does not restore a broken beam.
    tick(w, .35f);
    CHECK(spire.links.size() == 2 && find(w,a).hp == 5000.f && find(w,b).hp == 5000.f);
    tick(w, .50f);
    const float expected = 5000.f - mitigate(attackAtCast * skill.power, 0.f);
    CHECK(!spire.fired && spire.links.empty() && spire.impacts.size() == 2 &&
          std::abs(spire.expiresAt - (demonSpire::lifetime + 2*demonSpire::extensionPerBurst)) < .001f);
    CHECK(std::fabs(find(w,a).hp - expected) < .01f && std::fabs(find(w,b).hp - expected) < .01f);
    CHECK(find(w,exits).hp == 5000.f && find(w,outside).hp == 5000.f);
    CHECK(w.dragon().abyssLedger.marks == 1 && w.dots().empty() && w.projectiles().empty());
    tick(w, .70f);
    CHECK(spire.impacts.empty() && std::fabs(find(w,a).hp - expected) < .01f);
    CHECK(spire.fired && spire.links.size() == 4);
    tick(w, .36f);
    CHECK(std::fabs(find(w,a).hp - (expected - (5000.f-expected))) < .025f);
    CHECK(std::fabs(find(w,outside).hp - expected) < .025f);
    CHECK(w.dragon().abyssLedger.marks == 1);
    w.dragon().skillCd[5] = 0.f;
    tick(w, 0.f, cast);
    CHECK(w.dragon().demonSpire && distance(w.dragon().demonSpire->foot,fixed) < .001f);
    w.updateFx(0.f, true);
    CHECK(!w.dragon().demonSpire);

    World coarse;
    setup(coarse);
    std::vector<int> pack;
    for (int i = 0; i < 9; ++i) pack.push_back(add(coarse, 549.f + i*17.f, 390.f + (i%3)*35.f));
    tick(coarse, 0.f, cast);
    tick(coarse, demonSpire::lifetime);
    CHECK(coarse.dragon().demonSpire && coarse.dragon().abyssLedger.marks == 1);
    CHECK(coarse.dragon().demonSpire &&
          std::fabs(coarse.dragon().demonSpire->expiresAt - 2.f*demonSpire::lifetime) < .001f);
    for (int id : pack) CHECK(std::fabs(find(coarse,id).hp - (5000.f-3.f*(5000.f-expected))) < .03f);
    tick(coarse, demonSpire::lifetime - .012f);
    CHECK(coarse.dragon().demonSpire);
    tick(coarse, .025f);
    CHECK(!coarse.dragon().demonSpire);

    World quiet;
    setup(quiet, 12, 1.5f);
    quiet.dragon().facing = {-1.f, 0.f};
    tick(quiet, 0.f, cast);
    CHECK(quiet.dragon().demonSpire && !quiet.skillReady(5));
    if (quiet.dragon().demonSpire) {
        const auto& s = *quiet.dragon().demonSpire;
        CHECK(std::fabs(s.foot.x - (400.f - demonSpire::placement*1.5f)) < .01f);
        CHECK(std::fabs(s.attackRadius - skill.range*1.5f) < .01f);
        tick(quiet, demonSpire::fireTime + .01f);
        CHECK(s.fired && s.links.empty());
        tick(quiet, demonSpire::detonationTime);
        CHECK(s.impacts.empty() && s.expiresAt == demonSpire::lifetime);
        tick(quiet, demonSpire::lifetime);
        CHECK(!quiet.dragon().demonSpire);
    }
    // Exercise the actual Desktop stop command, before any follow-up frame.
    SaveData save;
    save.hasDragon = true;
    save.dragon.species = species;
    save.dragon.level = 12;
    save.dragon.id = 1;
    save.dragon.slots = {5,-1,-1,-1};
    save.activeIndex = 0;
    save.stable = {save.dragon};
    save.nextDragonId = 2;
    Game game;
    game.init(save,kDesk);
    game.setHuntMode(CombatMode::Direct);
    game.startHunt();
    CHECK(game.hunting());
    game.world().setBounds(kDesk);
    game.world().dragon().pos = {400.f,400.f};
    game.world().dragon().facing = {1.f,0.f};
    game.world().dragon().basicCd = 100.f;
    add(game.world(),580.f,405.f);
    game.update(0.f,cast,false,true);
    game.update(demonSpire::fireTime+.015f,{},false,true);
    CHECK(game.world().dragon().demonSpire && !game.world().dragon().demonSpire->links.empty());
    game.stopHunt();
    CHECK(!game.hunting() && !game.world().dragon().demonSpire);
    game.update(.10f,{},false,true);
    CHECK(!game.world().dragon().demonSpire);

    World locked;
    setup(locked, 11);
    tick(locked, 0.f, cast);
    CHECK(!locked.dragon().demonSpire);
}
