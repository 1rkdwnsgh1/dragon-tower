
static void testLegionBalance() {
    std::puts("[legion growth and final intervention balance]");
    std::vector<DragonRecord> lineup(4);
    const char* names[]={"steel_dragon","demon","revenant","shadow"};
    for(int i=0;i<4;++i) {
        if(!speciesFromKey(names[i],lineup[i].species)) return;
        lineup[i].id=i+1;lineup[i].alive=true;
    }
    for(int level: {15,20,25}) {
        for(auto& d:lineup) d.level=level;
        LegionDefense before;
        before.reset(lineup);
        const float baseAtk=before.actor(0)->stats.atk,baseHP=before.actor(0)->stats.maxHp;
        bool growth=false;
        for(int k=0;k<12000;++k) {
            if(before.phase()==LegionDefense::Phase::Deploy) {
                if(before.wave()==2 && !growth) {
                    growth=true;
                    CHECK(before.resolve()==1);
                    CHECK(std::abs(before.actor(0)->stats.atk-baseAtk*1.03f)<.01f);
                    CHECK(std::abs(before.actor(0)->stats.maxHp-baseHP*1.04f)<.01f);
                    const auto hp=before.actor(0)->hp;
                    CHECK(before.swapSlots(0,1) && before.swapSlots(0,1));
                    CHECK(std::abs(before.actor(0)->hp-hp)<.01f);
                }
                if(before.wave()==6) break;
                CHECK(before.start());
            }
            if(before.phase()!=LegionDefense::Phase::Fighting) break;
            before.tick(.04f);
        }
        CHECK(growth && before.wave()==6 && before.phase()==LegionDefense::Phase::Deploy);
        if(before.wave()!=6 || before.phase()!=LegionDefense::Phase::Deploy) continue;
        CHECK(std::abs(before.actor(0)->stats.atk-1.15f*baseAtk)<.01f);
        CHECK(before.finalGuardStock()==1 && !before.spendFinalGuardStock());
        for(int mode=0;mode<=4;++mode) {
            auto play=before;
            SaveData inventory;
            if(mode!=4) {
                inventory.potionSmall=2;inventory.potionLarge=1;inventory.potionGuard=1;
                inventory.potionFury=1;inventory.potionSwift=1;
            }
            Game game;game.init(inventory,kDesk);
            CHECK(play.start() && play.hurricaneGauge()==100.f);
            int bottles=0,casts=0,high=0;
            float guardAt=-1.f,windAt=-1.f,healAt=-1.f;
            for(int step=0;step<4000 && play.phase()==LegionDefense::Phase::Fighting;++step) {
                int nearby=0,injured=0;
                float lowest=1.f;
                for(const auto& e:play.world().enemies()) if(e.alive) {
                    const float x=std::abs(e.pos.x-LegionDefense::center.x);
                    nearby+=e.defenseSiege && x<445.f;
                }
                for(int i=0;i<4;++i) if(const auto* d=play.actor(i);d && d->alive) {
                    lowest=std::min(lowest,d->hp/d->stats.maxHp);
                    injured+=d->hp<d->stats.maxHp*.72f;
                }
                const auto sip=[&](PotionKind k) {if(!game.drinkLegionPotion(play,k)) return false; ++bottles; return true;};
                if((mode&1) || mode==4) {
                    if(play.nextSiegeShock()>=0.f && play.nextSiegeShock()<1.5f && guardAt<0.f && sip(PotionKind::Guard)) {
                        guardAt=play.age();
                        CHECK(play.finalGuardStock()==0 && game.save().potionGuard==inventory.potionGuard);
                    }
                    if(nearby>=3 && game.save().potionFury>0) sip(PotionKind::Fury);
                    if(injured>=2 && lowest<.52f) {
                        const auto heal=lowest<.35f?PotionKind::Large:PotionKind::Small;
                        if((sip(heal) || (heal!=PotionKind::Small && sip(PotionKind::Small))) && healAt<0.f)
                            healAt=play.age();
                    }
                }
                if(((mode&2) || mode==4) && play.hurricaneReady() &&
                   (nearby>=3 || (nearby>=2 && play.integrity()<12) ||
                    (play.age()>16.f && play.world().aliveEnemyCount()>=5))) {
                    if(play.castHurricane()) {
                        ++casts;if(windAt<0.f) windAt=play.age();
                    }
                }
                play.tick(.04f);
                high=std::max(high,play.world().aliveEnemyCount());
            }
            std::printf("  level %d mode %d: %s integrity=%d dragons=%d casts=%d bottles=%d time=%.1f peak=%d [guard=%.1f H=%.1f heal=%.1f]\n",
                level,mode,play.phase()==LegionDefense::Phase::Victory?"win":"loss",play.integrity(),play.liveDefenders(),
                casts,bottles,play.age(),high,guardAt,windAt,healAt);
            CHECK(high<=LegionDefense::maxEnemies);
            if(mode==3) {
                CHECK(play.phase()==LegionDefense::Phase::Victory && casts>0 && bottles>0);
                CHECK(play.integrity()>0 && play.liveDefenders()>=2);
            } else if(mode==4) {
                CHECK(play.phase()==LegionDefense::Phase::Victory && casts>0 && bottles==1);
                CHECK(game.save().potionGuard==0 && !game.consumeSaveRequest());
            } else if(mode==0 || mode==1 || (level==20 && mode==2)) {
                CHECK(play.phase()==LegionDefense::Phase::Defeat);
            }
        }
    }
}
