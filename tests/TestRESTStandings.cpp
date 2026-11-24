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
