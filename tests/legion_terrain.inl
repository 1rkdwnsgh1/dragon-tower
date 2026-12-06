
static void testLegionTerrain() {
    std::puts("[legion terrain vents/slag guard, fissure/seal, lantern branches and eclipse]");
    std::vector<DragonRecord> roster(4);
    const char* keys[]={"steel_dragon","demon","revenant","shadow"};
    for(int i=0;i<4;++i) {
        if(!speciesFromKey(keys[i],roster[i].species)) return;
        roster[i].alive=true;roster[i].id=i+1;roster[i].level=1;
    }
    LegionDefense run;
    run.reset(roster);
    for(int i=0;i<4;++i) CHECK(run.terrainSkin(i)==i+1 && run.terrainActive(i));
    CHECK(run.swapSlots(0,1) && run.terrainSkin(0)==2 && run.terrainSkin(1)==1);
    CHECK(run.swapSlots(0,1) && run.setPost(0,LegionDefense::Post::Hold) && run.start());
    auto& w=run.world();
    auto* steel=run.actor(0);
    auto* wraith=run.actor(2);
    CHECK(steel && wraith && w.defenseTerrainGuard(0));
    if(!steel || !wraith) return;
    const float full=steel->hp;
    AttackZone hit;hit.shape=ZoneShape::Circle;hit.a=steel->pos;hit.damage=25.f;hit.radius=5.f;
    w.debugResolveZone(hit,CombatMode::Direct);
    CHECK(std::abs(steel->hp-full)<.01f && !w.defenseTerrainGuard(0));
    w.debugResolveZone(hit,CombatMode::Direct);
    CHECK(steel->hp<full);
    const float after=steel->hp;
    w.setDefenseTerrainGuard(0,true);
    hit.defenseHunter=true;hit.defenseVictim=-1;
    w.debugResolveZone(hit,CombatMode::Direct);
    CHECK(steel->hp<after && w.defenseTerrainGuard(0));
    const auto cue=[&](int sprite,LegionDefense::TerrainCue type){
        const auto& fx=run.terrainEffects();
        return std::any_of(fx.begin(),fx.end(),[&](const auto& p){return p.sprite==sprite&&p.cue==type&&p.time>0.f;});
    };
    EnemyKind shooter; CHECK(enemyFromKey("elite-goblin",shooter));
    const auto spawn=[&](int lane,Vec2 p,EnemyKind k,bool hunter=false) {
        auto& a=w.spawnEnemy(k,16,p,false);a.defenseLane=lane;a.defenseHunter=hunter;
        a.stun=8.f;a.hp=a.maxHp=1600.f;a.attackCd=.05f;
        return a.id;
    };
    const auto get=[&](int id)->const Enemy* {
        for(const auto& a:w.enemies()) if(a.id==id)return &a;return nullptr;
    };
    const auto steelNode=LegionDefense::terrainAnchor(0);
    const auto abyss=LegionDefense::terrainAnchor(1);
    const auto demonInner=LegionDefense::terrainAnchor(1,true);
    const auto steelId=spawn(0,steelNode,defaultMelee());
    const auto demonId=spawn(1,abyss-Vec2{70.f,0.f},defaultMelee());
    const auto sealId=spawn(1,demonInner,defaultMelee());
    const auto hunterId=spawn(1,demonInner+Vec2{9.f,0.f},defaultMelee(),true);
    const auto canopyId=spawn(3,LegionDefense::terrainAnchor(3,true),shooter);
    const auto ambushId=spawn(3,LegionDefense::terrainAnchor(3),defaultMelee());
    const float sealD=distance(get(sealId)->pos,LegionDefense::center);
    const float pullD=distance(get(demonId)->pos,abyss);
    const auto hurtHP=wraith->stats.maxHp*.55f;wraith->hp=hurtHP;
    auto& killed=w.spawnEnemy(defaultMelee(),1,LegionDefense::terrainAnchor(2,true));killed.defenseLane=2;
    w.debugDamageEnemy(killed,1.e6f);
    run.tick(.05f);
    CHECK(cue(0,LegionDefense::TerrainCue::Warning) && get(steelId)->terrainSlow>0.f);
    CHECK(cue(4,LegionDefense::TerrainCue::Impact));
    CHECK(cue(5,LegionDefense::TerrainCue::Impact) && !(get(hunterId)->terrainEntered&2u));
    CHECK(cue(7,LegionDefense::TerrainCue::Impact) && (get(canopyId)->terrainEntered&4u));
    CHECK(get(canopyId)->attackCd>=.7f);
    CHECK(run.terrainSouls(2)==1 && cue(2,LegionDefense::TerrainCue::Flight));
    for(int i=0;i<14;++i) run.tick(.05f);
    CHECK(get(steelId)->hp<1600.f && cue(0,LegionDefense::TerrainCue::Impact));
    CHECK(distance(get(demonId)->pos,abyss)<pullD-20.f && cue(1,LegionDefense::TerrainCue::Impact));
    CHECK(distance(get(sealId)->pos,LegionDefense::center)>sealD+50.f);
    CHECK((get(ambushId)->terrainEntered&1u) && get(ambushId)->hp<1600.f);
    CHECK(run.terrainSouls(2)==0 && std::abs(wraith->hp-hurtHP)<.01f);
    for(int i=0;i<9;++i) run.tick(.05f);
    CHECK(wraith->hp>hurtHP && run.terrainSouls(2)==0);
    CHECK(cue(6,LegionDefense::TerrainCue::Impact));
    wraith->hp=wraith->stats.maxHp;
    const auto soulTarget=spawn(2,LegionDefense::terrainAnchor(2,true)+Vec2{50.f,0.f},defaultMelee());
    auto& killed2=w.spawnEnemy(defaultMelee(),1,LegionDefense::terrainAnchor(2,true));killed2.defenseLane=2;
    w.debugDamageEnemy(killed2,1.e6f);
    bool sawShot=false;
    for(int i=0;i<45;++i) {
        run.tick(.05f);
        sawShot|=cue(6,LegionDefense::TerrainCue::Impact);
    }
    CHECK(sawShot && get(soulTarget)->hp<1600.f && run.terrainSouls(2)==0);
    for(auto idx:run.regions()[1].members) if(auto* d=run.actor(idx)) {d->alive=false;d->hp=0.f;}
    run.tick(.05f);
    CHECK(!run.terrainActive(1) && run.terrainSkin(1)==2 && run.owners()[2]!=1);
}
