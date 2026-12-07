
static void testLegionHurricane() {
    std::puts("[legion hurricane: charging, player trigger, four roads, carry and release]");
    using H=LegionDefense::HurricanePhase;
    std::vector<DragonRecord> roster(4);
    const char* keys[]={"steel_dragon","demon","revenant","shadow"};
    for(int i=0;i<4;++i) {
        CHECK(speciesFromKey(keys[i],roster[i].species));
        roster[i].alive=true;roster[i].id=i+1;roster[i].level=5;
    }
    LegionDefense run;
    run.reset(roster);
    CHECK(!run.castHurricane() && run.hurricaneGauge()==0.f);
    CHECK(run.start() && !run.hurricaneReady());
    auto& w=run.world();
    for(int i=0;i<4;++i) {
        auto* d=run.actor(i);
        CHECK(d);
        d->basicCd=60.f;
        for(auto& cd:d->skillCd) cd=60.f;
    }
    const auto get=[&](int id)->const Enemy* {
        for(const auto& e:w.enemies()) if(e.id==id) return &e;
        return nullptr;
    };
    const auto spawn=[&](int lane,Vec2 p,EnemyKind kind=defaultMelee(),bool hunter=false) {
        auto& e=w.spawnEnemy(kind,3,p,false);e.defenseLane=lane;e.stun=8.f;e.attackCd=8.f;
        e.hp=e.maxHp=1600.f;e.def=0.f;e.defenseHunter=hunter;return e.id;
    };
    // Empty playing time does not charge. Normal enemy kill, not leak, contributes 3%.
    run.tick(.05f);
    CHECK(run.hurricaneGauge()==0.f);
    {
        auto& e=w.spawnEnemy(defaultMelee(),1,LegionDefense::route(0,0,300.f),false);
        w.debugDamageEnemy(e,1.e6f);run.tick(.05f);
        CHECK(std::abs(run.hurricaneGauge()-3.f)<.001f);
    }
    for(int i=0;i<34;++i) {
        auto& e=w.spawnEnemy(defaultMelee(),1,LegionDefense::route(0,0,530.f),false);
        w.debugDamageEnemy(e,1.e6f);
    }
    std::array<int,4> normals{};
    std::array<Vec2,4> before{};
    for(int i=0;i<4;++i) {
        before[i]=LegionDefense::route(i,0,255.f);
        normals[i]=spawn(i,before[i]);
    }
    const auto hunter=spawn(0,before[0]+Vec2{18.f,0.f},defaultMelee(),true);
    const auto boss=spawn(1,before[1]-Vec2{12.f,0.f},defaultBoss());
    const auto outside=spawn(0,before[0]+Vec2{0.f,-143.f});
    run.tick(.05f);
    CHECK(run.hurricaneReady() && run.hurricaneGauge()==100.f);
    std::array<Vec2,4> start{};
    for(int i=0;i<4;++i) {
        start[i]=run.actor(i)->pos;
        CHECK(std::abs(start[i].x-LegionDefense::center.x)<=LegionDefense::dragonFront+.001f);
    }
    CHECK(run.castHurricane() && run.hurricanePhase()==H::Gather);
    CHECK(!run.castHurricane() && run.hurricaneGauge()==0.f);
    for(int i=0;i<13;++i) run.tick(.05f);
    for(int i=0;i<4;++i) CHECK(distance(run.actor(i)->pos,LegionDefense::center)<55.f);
    CHECK(run.hurricanePhase()==H::Gather);
    CHECK(std::all_of(run.hurricaneWinds().begin(),run.hurricaneWinds().end(),[](const auto& wind){return wind.live;}));
    CHECK(!get(normals[0])->defenseHurricaneCarried);
    std::array<bool,4> carried{};
    std::array<float,4> outward{};
    CHECK(std::abs(LegionDefense::hurricaneTravel-4.74f)<.001f);
    float afterOneSecond=0.f;
    for(int step=0;step<79;++step) {
        run.tick(.05f);
        if(step==24) afterOneSecond=run.hurricaneWinds()[0].at.x-LegionDefense::center.x;
        for(int i=0;i<4;++i) if(const auto* e=get(normals[i]);e && e->defenseHurricaneCarried) {
            carried[i]=true;
            const float sign=(i==0 || i==3)?1.f:-1.f;
            outward[i]=std::max(outward[i],(e->pos.x-before[i].x)*sign);
        }
    }
    CHECK(run.hurricanePhase()==H::Surge);
    CHECK(afterOneSecond>90.f && afterOneSecond<LegionDefense::dragonFront);
    for(int i=0;i<4;++i) {
        if(!carried[i]) {
            const auto* e=get(normals[i]);
            std::printf("  uncarried lane %d: hp %.1f, pos %.1f/%.1f (road %.1f/%.1f), visited %.1f\n",
                i,e?e->hp:-1.f,e?e->pos.x:0.f,e?e->pos.y:0.f,before[i].x,before[i].y,run.hurricaneWinds()[i].at.x);
        }
        CHECK(get(normals[i]) && carried[i]);
        CHECK(get(normals[i])->hp<1600.f && run.damageDone(i)>0.f);
        const float sign=(i==0 || i==3)?1.f:-1.f;
        CHECK(outward[i]>10.f);
        CHECK((run.hurricaneWinds()[i].at.x-LegionDefense::center.x)*sign>LegionDefense::dragonFront);
        CHECK(std::abs(run.actor(i)->pos.x-LegionDefense::center.x)<=LegionDefense::dragonFront+.001f);
    }
    CHECK(get(hunter) && !get(hunter)->defenseHurricaneCarried && get(hunter)->hp<1600.f &&
        std::abs(get(hunter)->pos.x-before[0].x-18.f)<.1f);
    CHECK(get(boss) && !get(boss)->defenseHurricaneCarried && get(boss)->hp<1600.f &&
        std::abs(get(boss)->pos.x-before[1].x+12.f)<.1f);
    CHECK(get(outside) && !get(outside)->defenseHurricaneCarried && get(outside)->hp>=1590.f);
    for(int i=0;i<23;++i) run.tick(.05f);
    CHECK(run.hurricanePhase()==H::Return && run.hurricaneGauge()==0.f);
    for(int i=0;i<4;++i) CHECK(!get(normals[i])->defenseHurricaneCarried);
    for(int i=0;i<12;++i) run.tick(.05f);
    CHECK(run.hurricanePhase()==H::Idle);
    for(int i=0;i<4;++i) CHECK(!run.actor(i)->defenseHurricane && distance(run.actor(i)->pos,start[i])<18.f);

    // Missing road stays uncovered; the two surviving dragons cannot create winds on behalf of the fallen.
    run.reset(roster);CHECK(run.start());
    run.actor(1)->alive=run.actor(3)->alive=false;
    for(int i=0;i<34;++i) {
        auto& e=w.spawnEnemy(defaultMelee(),1,LegionDefense::route(0,0,520.f),false);w.debugDamageEnemy(e,1.e6f);
    }
    spawn(0,LegionDefense::route(0,0,400.f));
    run.tick(.05f);CHECK(run.castHurricane());
    for(int i=0;i<21;++i) run.tick(.05f);
    CHECK(run.hurricaneWinds()[0].live && run.hurricaneWinds()[2].live &&
        !run.hurricaneWinds()[1].live && !run.hurricaneWinds()[3].live);
    run.actor(2)->alive=false;run.tick(.05f);
    CHECK(run.hurricaneWinds()[0].live && !run.hurricaneWinds()[2].live);
    run.actor(0)->alive=false;run.tick(.05f);
    CHECK(run.phase()==LegionDefense::Phase::Defeat && run.hurricanePhase()==H::Idle);
    CHECK(std::none_of(w.enemies().begin(),w.enemies().end(),[](const auto& e){return e.defenseHurricaneCarried;}));

    // Charge survives an intermission, but never fires without two living dragons and a threat.
    run.reset({roster.front()});CHECK(run.start());
    for(int i=0;i<34;++i) {
        auto& e=w.spawnEnemy(defaultMelee(),1,LegionDefense::route(0,0,500.f),false);w.debugDamageEnemy(e,1.e6f);
    }
    spawn(0,LegionDefense::route(0,0,280.f));
    run.tick(.05f);
    CHECK(run.hurricaneGauge()==100.f && !run.hurricaneReady() && !run.castHurricane());
    for(int i=0;i<1500 && run.phase()==LegionDefense::Phase::Fighting;++i) {
        for(auto& e:w.enemiesMutable()) if(e.alive) w.debugDamageEnemy(e,1.e6f);
        run.tick(.05f);
    }
    CHECK(run.phase()==LegionDefense::Phase::Deploy && run.wave()==2 && run.hurricaneGauge()==100.f);
    CHECK(run.start() && !run.castHurricane());
    run.reset(roster);CHECK(run.hurricaneGauge()==0.f && !run.castHurricane());
    // Actual six-wave game, no seeded charge or monsters; activate via the same entry point.
    for(auto& d:roster) d.level=20;
    run.reset(roster);
    int casts=0, firstWave=0, readyWave=0;float firstAge=0.f;
    for(int i=0;i<20000;++i) {
        if(run.phase()==LegionDefense::Phase::Deploy) CHECK(run.start());
        else if(run.phase()!=LegionDefense::Phase::Fighting) break;
        if(!readyWave && run.hurricaneReady()) readyWave=run.wave();
        if(w.aliveEnemyCount()>=2 && run.hurricaneReady() && run.castHurricane()) {
            if(casts++==0){firstWave=run.wave();firstAge=run.age();}
        }
        run.tick(.05f);
    }
    std::printf("  natural defense run: %d hurricane casts, first wave %d at %.1fs, final integrity %d\n",
        casts,firstWave,firstAge,run.integrity());
    CHECK(casts>=2 && readyWave>0 && readyWave<=2);
    CHECK(run.wave()==LegionDefense::waves && run.phase()!=LegionDefense::Phase::Fighting && run.hurricanePhase()==H::Idle);

}
