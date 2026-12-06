static void testShadowEchoDash() {
    Species sid{};
    CHECK(speciesFromKey("shadow",sid));
    const auto& skills=speciesDef(sid).skills;
    CHECK(skills.size()>5);
    if(skills.size()<=5)return;
    CHECK(skills[5].usesShadowEcho()&&skills[5].unlockLevel==9);
    auto setup=[&](World& w) {
        w.setBounds(kDesk); w.setupDragon(sid,9,0.f,{350.f,380.f});
        w.setSlots({5,-1,-1,-1}); w.dragon().basicCd=1000.f;
        for(const Vec2 p : {Vec2{475.f,380.f},Vec2{510.f,490.f},Vec2{525.f,475.f}}){
            auto& e=w.spawnEnemy(defaultMelee(),1,p,false);
            e.stun=100.f;e.hp=e.maxHp=1000.f;e.def=0.f;e.radius=8.f;
        }
    };
    PlayerInput press;
    press.skill[0]=true; press.moveX=1.f;
    World w;setup(w);
    w.updateCombat(0.f,CombatMode::Direct,press);
    CHECK(w.dragon().skillCast&&w.dragon().skillCast->shadowEcho);
    if(!w.dragon().skillCast || !w.dragon().skillCast->shadowEcho)return;
    w.updateCombat(.18f,CombatMode::Direct,{});
    CHECK(std::fabs(w.dragon().pos.x-350.f)<.01f);
    w.updateCombat(.29f,CombatMode::Direct,{});
    CHECK(std::fabs(w.dragon().pos.x-568.f)<.01f);
    CHECK(w.enemies()[0].hp==1000.f);
    w.enemiesMutable()[1].pos.y=383.f; // enter the fixed path after traversal
    w.updateCombat(.159f,CombatMode::Direct,{});
    CHECK(w.enemies()[0].hp==1000.f&&w.enemies()[1].hp==1000.f);
    w.updateCombat(.002f,CombatMode::Direct,{});
    CHECK(w.enemies()[0].hp<1000.f && w.enemies()[1].hp<1000.f && w.enemies()[2].hp==1000.f);
    const float hp=w.enemies()[0].hp;
    w.updateCombat(.5f,CombatMode::Direct,{});
    CHECK(w.enemies()[0].hp==hp && !w.dragon().skillCast);

    World dead;setup(dead);
    dead.updateCombat(0.f,CombatMode::Direct,press);
    dead.dragon().alive=false;
    dead.updateCombat(.8f,CombatMode::Direct,{});
    CHECK(dead.enemies()[0].hp==1000.f&&!dead.dragon().skillCast);
    CHECK(std::fabs(dead.dragon().pos.x-350.f)<.01f);

    World automatic;setup(automatic);
    automatic.updateCombat(0.f,CombatMode::Auto,{});
    CHECK(automatic.dragon().skillCast&&automatic.dragon().skillCast->shadowEcho);
    automatic.updateCombat(.68f,CombatMode::Auto,{});
    CHECK(automatic.enemies()[0].hp<1000.f);
}
