static void testShadowExtendedKit() {
    Species shadow;
    if(!speciesFromKey("shadow",shadow)) return;
    const SpeciesDef& sp=speciesDef(shadow);
    CHECK(sp.skills.size()==13);
    if(sp.skills.size()!=13) return;
    CHECK(skillIsPassive(sp.skills[4].kind) && sp.skills[12].ultimate);
    CHECK(!skillUnlockedAt(sp,12,19) && skillUnlockedAt(sp,12,20));
    for(int i=6;i<=12;++i) {
        const auto& skill=sp.skills[static_cast<size_t>(i)];
        CHECK(!skill.fx.empty() && !skill.motion.empty() && skill.motionFrames==12);
        CHECK(skillUnlockedAt(sp,i,20));
    }
    CHECK(sp.skills[6].kind==SkillKind::Zone && sp.skills[7].kind==SkillKind::Haste &&
          sp.skills[8].kind==SkillKind::Heal && sp.skills[9].kind==SkillKind::Projectile &&
          sp.skills[10].kind==SkillKind::Burst && sp.skills[11].usesTimedHit());
    const auto quiet=[](World& w,Enemy& e) {
        const int id=e.id;e.hp=e.maxHp=100000.f;e.stun=20.f;e.attackCd=999.f;return id;
    };
    const auto hp=[](World& w,int id) {
        for(const auto& e:w.enemies()) if(e.id==id) return e.hp;
        return 0.f;
    };
    {
        World w;w.setBounds({0,0,1600,900});w.setupDragon(shadow,20,0.f,{800,400});w.dragon().basicCd=999.f;
        const int inner=quiet(w,w.spawnEnemy(defaultMelee(),1,{883,400},false));
        const int outer=quiet(w,w.spawnEnemy(defaultMelee(),1,{990,400},false));
        const int far=quiet(w,w.spawnEnemy(defaultMelee(),1,{1190,400},false));
        PlayerInput in;in.ultimate=true;w.updateCombat(0.f,CombatMode::Direct,in);
        CHECK(w.dragon().skillCast && w.dragon().skillCast->shadowEclipse);
        for(int i=0;i<14;++i) w.updateCombat(.05f,CombatMode::Direct,{});
        CHECK(hp(w,inner)==100000.f && hp(w,outer)==100000.f);
        w.updateCombat(.08f,CombatMode::Direct,{});
        CHECK(hp(w,inner)<hp(w,outer) && hp(w,outer)<100000.f && hp(w,far)==100000.f);
        const float after=hp(w,inner);
        for(int i=0;i<12;++i) w.updateCombat(.05f,CombatMode::Direct,{});
        CHECK(hp(w,inner)==after);
    }
    {
        World w;w.setBounds({0,0,1600,900});w.setupDragon(shadow,20,0.f,{750,400});w.setSlots({9,-1,-1,-1});
        w.dragon().basicCd=999.f;
        const int first=quiet(w,w.spawnEnemy(defaultMelee(),1,{830,400},false));
        const int near=quiet(w,w.spawnEnemy(defaultMelee(),1,{868,436},false));
        const int far=quiet(w,w.spawnEnemy(defaultMelee(),1,{1045,400},false));
        PlayerInput in;in.skill[0]=true;w.updateCombat(0.f,CombatMode::Direct,in);
        for(int i=0;i<20;++i) w.updateCombat(.02f,CombatMode::Direct,{});
        CHECK(hp(w,first)<hp(w,near) && hp(w,near)<100000.f && hp(w,far)==100000.f);
        for(const auto& e:w.enemies()) if(e.id==near) CHECK(e.breathSlowLeft>0.f && e.breathMoveFactor==.68f);
    }
}
