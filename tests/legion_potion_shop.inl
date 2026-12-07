static void testLegionPotionShop() {
    SaveData save;
    save.hasDragon=true;
    DragonRecord d;
    d.species=Species::Fire;d.level=9;d.alive=true;
    for(int i=0;i<4;++i) {d.id=17+i;save.stable.push_back(d);}
    save.activeIndex=0;save.dragon=save.stable.front();
    save.credits=650;save.potionSmall=1;save.potionFury=2;save.potionGuard=1;save.potionSwift=1;
    Game game;game.init(save,kDesk);game.consumeSaveRequest();
    LegionDefense run;run.reset(save.stable);
    CHECK(game.legionPotionBlockedReason(run,PotionKind::Small)!=nullptr);
    CHECK(!game.drinkLegionPotion(run,PotionKind::Small));
    CHECK(game.save().potionSmall==1 && !game.consumeSaveRequest());
    CHECK(run.start());
    auto* a=run.actor(0); auto* b=run.actor(1); auto* c=run.actor(2); auto* fallen=run.actor(3);
    CHECK(a && b && c && fallen);
    if(!a || !b || !c || !fallen)return;
    CHECK(game.legionPotionBlockedReason(run,PotionKind::Small)!=nullptr);
    CHECK(!game.drinkLegionPotion(run,static_cast<PotionKind>(100)));
    CHECK(!game.drinkLegionPotion(run,PotionKind::Small) && game.save().potionSmall==1);
    const float originalMain=game.world().dragon().hp;
    for(auto* actor:{a,b,c,fallen}) actor->hp=actor->stats.maxHp*.50f;
    CHECK(game.buy(ShopItem::PotionSmall));
    CHECK(game.save().potionSmall==2 && game.save().credits==650-cfg::kPotionSmallPrice);
    CHECK(game.consumeSaveRequest());
    CHECK(game.drinkLegionPotion(run,PotionKind::Small));
    CHECK(game.save().potionSmall==1 && game.consumeSaveRequest());
    for(auto* actor:{a,b,c,fallen}) CHECK(std::fabs(actor->hp-actor->stats.maxHp*.8f)<.01f);
    CHECK(game.world().dragon().hp==originalMain);
    fallen->alive=false;fallen->hp=0.f;
    CHECK(game.drinkLegionPotion(run,PotionKind::Small));
    CHECK(game.save().potionSmall==0 && fallen->hp==0.f);
    for(auto* actor:{a,b,c}) CHECK(actor->hp==actor->stats.maxHp);

    a->furyTime=1.f;
    CHECK(game.drinkLegionPotion(run,PotionKind::Fury) && game.save().potionFury==1);
    CHECK(game.drinkLegionPotion(run,PotionKind::Guard));
    CHECK(game.drinkLegionPotion(run,PotionKind::Swift));
    for(auto* actor:{a,b,c}) {
        CHECK(actor->furyTime==cfg::kFuryTime);
        CHECK(actor->guardTime==cfg::kGuardTime);
        CHECK(actor->swiftTime==cfg::kSwiftTime);
    }
    CHECK(fallen->furyTime==0.f && fallen->guardTime==0.f && fallen->swiftTime==0.f);
    CHECK(game.world().dragon().furyTime==0.f);
    CHECK(!game.drinkLegionPotion(run,PotionKind::Fury) && game.save().potionFury==1);
    CHECK(game.buy(ShopItem::PotionLarge));
    CHECK(!game.drinkLegionPotion(run,PotionKind::Large));
    CHECK(fallen->hp==0.f&&game.save().potionLarge==1);
    const auto snap=game.snapshotForSave();
    CHECK(snap.potionSmall==0 && snap.potionLarge==1 &&
          snap.credits==650-cfg::kPotionSmallPrice-cfg::kPotionLargePrice);
    CHECK(std::fabs(snap.dragon.hp-originalMain)<.01f);
}
