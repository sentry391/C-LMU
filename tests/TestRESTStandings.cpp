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
