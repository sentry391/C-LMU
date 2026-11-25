#include "ui/BroadcastEvents.h"
#include "ui/BroadcastOverlayModel.h"
#include <doctest/doctest.h>
#include "core/RESTReader.h"

TEST_CASE("REST standings uses actual LMU timing fields and preserves zeros") {
    RESTReader reader;
    auto state = reader.parseStandings(R"([{"slotID":7,"carNumber":"007","vehicleName":"Car A","fullTeamName":"Team B","pitstops":0,"fuelFraction":0.42,"veFraction":0.0,"carVelocity":{"velocity":0.0}}])");
    REQUIRE(state.drivers.size() == 1);
    const auto& d = state.drivers.front();
    CHECK(d.id == 7);
    CHECK(d.carNumber == "007");
    CHECK(d.carName == "Car A");
    CHECK(d.team == "Team B");
    CHECK(d.hasPitStops);
    CHECK(d.pitStops == 0);
    CHECK(d.hasSpeed);
    CHECK(d.speed == 0.0f);
    CHECK(d.hasFuelPercent);
    CHECK(d.fuelPercent == doctest::Approx(42.0f));
    REQUIRE(d.virtualEnergyPercent.has_value());
    CHECK(*d.virtualEnergyPercent == 0.0f);
}

TEST_CASE("REST standings distinguishes missing and invalid data from zero") {
    RESTReader reader;
    auto state = reader.parseStandings(R"([{"slotID":2,"fuelFraction":null,"veFraction":-1,"pitstops":null},{"slotID":3,"carNumber":33,"carVelocity":{"x":3,"y":4,"z":0},"fuelFraction":0.0,"veFraction":0.75,"pitstops":2}])");
    REQUIRE(state.drivers.size() == 2);
    const auto& missing = state.drivers[0];
    CHECK_FALSE(missing.hasFuelPercent);
    CHECK_FALSE(missing.hasSpeed);
    CHECK_FALSE(missing.hasPitStops);
    CHECK_FALSE(missing.virtualEnergyPercent.has_value());
    const auto& valid = state.drivers[1];
    CHECK(valid.carNumber == "33");
    CHECK(valid.hasSpeed);
    CHECK(valid.speed == doctest::Approx(18.0f));
    CHECK(valid.hasFuelPercent);
    CHECK(valid.fuelPercent == 0.0f);
    REQUIRE(valid.virtualEnergyPercent.has_value());
    CHECK(*valid.virtualEnergyPercent == doctest::Approx(75.0f));
    CHECK(valid.pitStops == 2);
}

#include "core/Standings.h"

TEST_CASE("Multiclass REST standings calculates class rank and official lap deficits") {
    RESTReader reader;
    auto state = reader.parseStandings(R"([{"slotID":11,"position":4,"carClass":"LMGT3","lapsBehindLeader":2,"lapsBehindNext":0,"timeBehindNext":1.5},{"slotID":2,"position":1,"carClass":"Hypercar"},{"slotID":9,"position":3,"carClass":"LMGT3"},{"slotID":5,"position":2,"carClass":"Hypercar"},{"slotID":99,"position":0,"carClass":"LMGT3"}])");
    REQUIRE(state.drivers.size()==5);
    CHECK(state.drivers[0].positionClass==2);
    CHECK(state.drivers[1].positionClass==1);
    CHECK(state.drivers[2].positionClass==1);
    CHECK(state.drivers[3].positionClass==2);
    CHECK(state.drivers[4].positionClass==0);
    REQUIRE(state.drivers[0].lapsBehindLeader.has_value());
    CHECK(*state.drivers[0].lapsBehindLeader==2);
    CHECK(state.drivers[0].hasGapNext);
    CHECK(state.drivers[0].gapNext==doctest::Approx(1.5f));
}

TEST_CASE("Timing table orders actual race numbers and keeps missing lap times last") {
    std::vector<DriverInfo> d(4);
    d[0].id=1; d[0].carNumber="51"; d[0].bestLapTime=90;
    d[1].id=2; d[1].carNumber="007"; d[1].bestLapTime=100;
    d[2].id=3; d[2].carNumber="12";
    d[3].id=4; d[3].carNumber="2"; d[3].bestLapTime=95;
    standings::sort(d,standings::Column::Number,true,true);
    CHECK(d[0].id==4); CHECK(d[1].id==2); CHECK(d[2].id==3); CHECK(d[3].id==1);
    standings::sort(d,standings::Column::Best,false,true);
    CHECK(d[0].id==2); CHECK(d[1].id==4); CHECK(d[2].id==1); CHECK(d[3].id==3);
    standings::sort(d,standings::Column::Best,true,true);
    CHECK(d[0].id==1); CHECK(d[3].id==3);
}

TEST_CASE("Timing gaps sort seconds ahead of lap deficits, unknown last") {
    std::vector<DriverInfo> d(4);
    d[0].id=1; d[0].position=1;
    d[1].id=2; d[1].position=2; d[1].hasGapLeader=true; d[1].gapLeader=4.5f;
    d[2].id=3; d[2].position=3; d[2].lapsBehindLeader=1; d[2].gapLeader=0.2f;
    d[3].id=4; d[3].position=4;
    standings::sort(d,standings::Column::Gap,true,true);
    CHECK(d[0].id==1); CHECK(d[1].id==2); CHECK(d[2].id==3); CHECK(d[3].id==4);
    standings::sort(d,standings::Column::Gap,false,true);
    CHECK(d[0].id==3); CHECK(d[1].id==2); CHECK(d[2].id==1); CHECK(d[3].id==4);
}


TEST_CASE("Broadcast overlay visibility excludes replay and stale data") {
    using broadcast_overlay::visible;
    CHECK(visible(true,true,true,false,true));
    CHECK_FALSE(visible(false,true,true,false,true));
    CHECK_FALSE(visible(true,true,false,false,true));
    CHECK(visible(true,false,false,false,true));
    CHECK_FALSE(visible(true,false,true,true,true));
    CHECK_FALSE(visible(true,false,true,false,false));
}
TEST_CASE("Broadcast leaders sort classified drivers and never invent gaps") {
    std::vector<DriverInfo> rows(7);
    for (int i=0;i<7;++i) {
        rows[i].id=i+1; rows[i].position=7-i; rows[i].name="Driver";
    }
    rows[0].position=0;
    auto leaders=broadcast_overlay::leaders(rows);
    REQUIRE(leaders.size()==5);
    CHECK(leaders.front().position==1);
    CHECK(leaders.back().position==5);
    CHECK(broadcast_overlay::leaderGap(leaders.front())=="LEADER");
    CHECK(broadcast_overlay::leaderGap(leaders[1]).empty());
    leaders[1].lapsBehindLeader=2;
    CHECK(broadcast_overlay::leaderGap(leaders[1])=="+2L");
    CHECK(broadcast_overlay::remaining(3661)=="01:01:01");
    CHECK(broadcast_overlay::remaining(0).empty());
}

TEST_CASE("Broadcast layout editing allows offline positioning but not replay") {
    using broadcast_overlay::showPanel;
    CHECK(showPanel(true,true,false,false,false,true));
    CHECK_FALSE(showPanel(false,true,false,false,false,true));
    CHECK_FALSE(showPanel(true,true,true,true,true,true));
    CHECK_FALSE(showPanel(true,true,false,false,false,false));
    CHECK(showPanel(true,true,true,false,true,false));
}


TEST_CASE("Air status distinguishes confirmed replay from uncertain transitions") {
    using broadcast_overlay::AirStatus;
    using broadcast_overlay::airStatus;
    CHECK(airStatus(false,ReplayState::PLAYING,true,false)==AirStatus::Hidden);
    CHECK(airStatus(true,ReplayState::IDLE,true,false)==AirStatus::Live);
    CHECK(airStatus(true,ReplayState::IDLE,false,false)==AirStatus::Hidden);
    CHECK(airStatus(true,ReplayState::IDLE,false,true)==AirStatus::Preview);
    CHECK(airStatus(true,ReplayState::ENTERING_REPLAY,true,false)==AirStatus::Transition);
    CHECK(airStatus(true,ReplayState::SEEKING,false,false)==AirStatus::Replay);
    CHECK(airStatus(true,ReplayState::FOCUSING,true,false)==AirStatus::Replay);
    CHECK(airStatus(true,ReplayState::FOCUSING_CAMERA,true,false)==AirStatus::Replay);
    CHECK(airStatus(true,ReplayState::PLAYING,true,false)==AirStatus::Replay);
    CHECK(airStatus(true,ReplayState::RETURNING_TO_LIVE,true,false)==AirStatus::Transition);
    CHECK(airStatus(true,ReplayState::COOLDOWN,false,false)==AirStatus::Hidden);
    CHECK(airStatus(true,ReplayState::COOLDOWN,true,false)==AirStatus::Live);
}


TEST_CASE("Timing tower shows five independent ranks per known category") {
    using namespace broadcast_overlay;
    std::vector<DriverInfo> all(12);
    for (int i=0;i<12;++i) {
        all[i].id=i+1;
        all[i].position=12-i;
        all[i].name="Driver";
        all[i].category=i%2 ? Category::LMGT3 : Category::HYPERCAR;
    }
    auto groups=towerGroups(all,TowerMode::Classes,Category::UNKNOWN,0);
    REQUIRE(groups.size()==2);
    CHECK(groups[0].category==Category::HYPERCAR);
    CHECK(groups[1].category==Category::LMGT3);
    for (const auto& g : groups) {
        REQUIRE(g.rows.size()==5);
        CHECK(g.rows.front().positionClass==1);
        CHECK(g.rows.back().positionClass==5);
    }
    CHECK(towerGroups(all,TowerMode::Overall,Category::UNKNOWN,0)[0].rows.size()==5);
    CHECK(towerGroups(all,TowerMode::Rotate,Category::UNKNOWN,1)[0].category==Category::LMGT3);
    CHECK(towerGroups(all,TowerMode::FocusedClass,Category::HYPERCAR,0)[0].category==Category::HYPERCAR);
    CHECK(towerGroups(all,TowerMode::FocusedClass,Category::LMP2,0).empty());
}
TEST_CASE("Class gap never presents overall or ambiguous lapped seconds as class gap") {
    using broadcast_overlay::classGap;
    DriverInfo leader, follower;
    leader.id=10; leader.position=4; leader.category=Category::LMGT3;
    follower.id=11; follower.position=7; follower.category=Category::LMGT3;
    leader.hasGapLeader=follower.hasGapLeader=true;
    leader.gapLeader=10; follower.gapLeader=13.5f;
    CHECK(classGap(leader,&leader)=="LEADER");
    CHECK(classGap(follower,&leader).empty());
    leader.lapsBehindLeader=0; follower.lapsBehindLeader=0;
    CHECK(classGap(follower,&leader)=="+3.5s");
    follower.lapsBehindLeader=2;
    CHECK(classGap(follower,&leader)=="+2L");
    leader.lapsBehindLeader=2;
    CHECK(classGap(follower,&leader).empty());
    follower.category=Category::LMP2;
    CHECK(classGap(follower,&leader).empty());
}


TEST_CASE("Broadcast battle requires adjacent class ranks and known same-lap interval") {
    using namespace broadcast_overlay;
    std::vector<DriverInfo> all(3);
    for (int i=0;i<3;++i) {
        all[i].id=i+1; all[i].position=i+1; all[i].name="Driver";
        all[i].category=Category::LMGT3; all[i].status=DriverStatus::RUNNING;
        all[i].lapsBehindLeader=2;
    }
    all[0].category=Category::HYPERCAR;
    all[2].hasGapNext=true; all[2].gapNext=0.7f; all[2].lapsBehindNext=0;
    auto b=battleForCamera(all,3);
    REQUIRE(b.has_value());
    CHECK(b->ahead.id==2); CHECK(b->behind.id==3);
    CHECK_FALSE(battleForCamera(all,1).has_value());
    all[2].lapsBehindLeader=3;
    CHECK_FALSE(battleForCamera(all,3).has_value());
    all[2].lapsBehindLeader=2; all[2].isPitting=true;
    CHECK_FALSE(battleForCamera(all,3).has_value());
    CHECK(pitForCamera(all,3).has_value());
    CHECK_FALSE(pitForCamera(all,2).has_value());
    all[2].inGarageStall=true;
    CHECK_FALSE(pitForCamera(all,3).has_value());
}
TEST_CASE("Fastest lap graphic seeds records and announces only observed new class records") {
    using namespace broadcast_overlay;
    FastestTracker tracker;
    GameState s;
    s.trackName="Track"; s.session="Race"; s.gameTime=100;
    DriverInfo d; d.id=4; d.name="Driver"; d.category=Category::LMGT3;
    d.bestLapTime=100; d.lapsCompleted=1; s.drivers={d};
    CHECK_FALSE(tracker.update(s).has_value());
    s.gameTime=200; s.drivers[0].bestLapTime=99; s.drivers[0].lapsCompleted=2;
    auto event=tracker.update(s); REQUIRE(event.has_value());
    CHECK(event->improvement==doctest::Approx(1));
    CHECK_FALSE(tracker.update(s).has_value());
    s.gameTime=300; s.drivers[0].name="New occupant"; s.drivers[0].bestLapTime=98; s.drivers[0].lapsCompleted=3;
    CHECK_FALSE(tracker.update(s).has_value());
    s.gameTime=10; s.drivers[0].bestLapTime=97;
    CHECK_FALSE(tracker.update(s).has_value());
    tracker.reset(); CHECK_FALSE(tracker.update(s).has_value());
}


TEST_CASE("Broadcast tower height accounts for extra classes and actual font and table padding") {
    using broadcast_overlay::towerMinimumHeight;
    auto one=towerMinimumHeight(1,5,16,4,2,12,0);
    auto three=towerMinimumHeight(3,15,16,4,2,12,0);
    CHECK(three-one>=10*28);
    CHECK(towerMinimumHeight(3,15,20,4,2,12,0)>three);
    CHECK(towerMinimumHeight(3,15,16,4,2,12,20)==doctest::Approx(three+20));
}
TEST_CASE("Broadcast session boundary invalidates pending graphics") {
    using broadcast_overlay::sessionChanged;
    GameState s; s.trackName="Spa";s.session="Race";s.gameTime=120;
    CHECK_FALSE(sessionChanged("Spa","Race",119,s));
    CHECK(sessionChanged("Spa","Race",300,s));
    CHECK(sessionChanged("Le Mans","Race",119,s));
    CHECK(sessionChanged("Spa","Practice",119,s));
    s.gameTime=-1;CHECK(sessionChanged("Spa","Race",0,s));
}


TEST_CASE("On Camera scale and independent opacity are bounded") {
    using namespace broadcast_overlay;
    CHECK(cameraScale(100)==doctest::Approx(1.0f));
    CHECK(cameraScale(1)==doctest::Approx(0.7f));
    CHECK(cameraScale(250)==doctest::Approx(1.5f));
    CHECK(cameraOpacity(-1,37)==37);
    CHECK(cameraOpacity(0,100)==0);
    CHECK(cameraOpacity(60,37)==60);
    CHECK(cameraOpacity(150,37)==100);
}
