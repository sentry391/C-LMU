#include <doctest/doctest.h>
#include "core/HybridReader.h"
#include "data/types.h"

// HybridReader::mergeTelemetry contract tests.
//   A. SHM (telemetry) -> REST: every telemetry-only field must reach the
//      REST driver (battery, compounds, tyre pressure/temp/wear).
//   B. Ids must line up (REST slotId == SHM mID); when they do not, the name
//      fallback must still attach the telemetry to the right driver.
//   C. Never inherit stale slot telemetry: an id that matches no SHM driver
//      (or that belongs to a different driver) must leave REST data untouched.
//   D. Battery/compound/tyre defaults stay 0/empty until a valid SHM frame.

namespace {

DriverInfo makeDriver(int id, const char* name) {
    DriverInfo d;
    d.id = id;
    d.name = name;
    return d;
}

void fillShm(DriverInfo& d) {
    d.batteryPercent = 78.5f;
    d.batterySoC = 0.79f;
    d.frontTireCompound = "Soft";
    d.rearTireCompound = "Soft";
    for (int i = 0; i < 4; ++i) {
        d.wheels[i].pressure = 99.0f + static_cast<float>(i);
        d.wheels[i].temperature = { 330.0f + i, 331.0f + i, 332.0f + i };
        d.wheels[i].wear = 0.5f - 0.1f * static_cast<float>(i);
    }
    d.wheelSurface = { SurfaceType::DRY, SurfaceType::DRY, SurfaceType::DRY, SurfaceType::DRY };
    d.wheelFlat = { false, false, false, false };
    d.wheelDetached = { false, false, false, false };
}

} // namespace

TEST_CASE("HybridReader merge - SHM enriches REST with battery/compounds/tyres") {
    GameState rest;
    GameState shm;
    rest.drivers.push_back(makeDriver(7, "Alice"));
    shm.drivers.push_back(makeDriver(7, "Alice"));
    fillShm(shm.drivers[0]);

    int merged = HybridReader::mergeTelemetry(rest, shm);
    REQUIRE(merged == 1);

    const DriverInfo& d = rest.drivers[0];
    CHECK(d.batteryPercent == doctest::Approx(78.5f));
    CHECK(d.batterySoC == doctest::Approx(0.79f));
    CHECK(d.frontTireCompound == "Soft");
    CHECK(d.rearTireCompound == "Soft");

    // Wheels FL..RR pressure/temp/wear all arrive.
    for (int i = 0; i < 4; ++i) {
        INFO("wheel index ", i);
        CHECK(d.wheels[i].pressure == doctest::Approx(99.0f + static_cast<float>(i)));
        CHECK(d.wheels[i].temperature[1] == doctest::Approx(331.0f + i));
        CHECK(d.wheels[i].wear == doctest::Approx(0.5f - 0.1f * static_cast<float>(i)));
    }
}

TEST_CASE("HybridReader merge - id must match, name fallback when it does not") {
    // REST slotId 7, SHM mID 3 (unrelated): id mismatch -> name fallback.
    GameState rest;
    GameState shm;
    rest.drivers.push_back(makeDriver(7, "Alice"));
    shm.drivers.push_back(makeDriver(3, "Alice"));
    fillShm(shm.drivers[0]);

    int merged = HybridReader::mergeTelemetry(rest, shm);
    CHECK(merged == 1);
    CHECK(rest.drivers[0].batteryPercent == doctest::Approx(78.5f));
    CHECK(rest.drivers[0].wheels[2].pressure == doctest::Approx(101.0f));
}

TEST_CASE("HybridReader merge - stale slot telemetry is never inherited") {
    // REST slot 5 is occupied by "Bob"; the SHM feed has no driver that
    // matches (id 8, name "Carl"). The merge must be a no-op for Bob, so a
    // slot id reused by a different car never inherits stale battery/tyres.
    GameState rest;
    GameState shm;
    rest.drivers.push_back(makeDriver(5, "Bob"));
    shm.drivers.push_back(makeDriver(8, "Carl"));
    fillShm(shm.drivers[0]);

    int merged = HybridReader::mergeTelemetry(rest, shm);
    CHECK(merged == 0);
    CHECK(rest.drivers[0].batteryPercent == 0.0f);
    CHECK(rest.drivers[0].frontTireCompound.empty());
    CHECK(rest.drivers[0].wheels[0].pressure == 0.0f);
    CHECK(rest.drivers[0].wheels[0].wear == 0.0f);
}

TEST_CASE("HybridReader merge - defaults are 0/empty until a valid SHM frame") {
    // No SHM feed yet (telemetry.drivers empty): merge is a no-op.
    GameState rest;
    GameState shm;
    rest.drivers.push_back(makeDriver(2, "Dan"));

    int merged = HybridReader::mergeTelemetry(rest, shm);
    CHECK(merged == 0);
    CHECK(rest.drivers[0].batteryPercent == 0.0f);
    CHECK(rest.drivers[0].frontTireCompound.empty());
    CHECK(rest.drivers[0].wheels[3].wear == 0.0f);
}

TEST_CASE("HybridReader merge - REST-only data is preserved alongside SHM") {
    GameState rest;
    GameState shm;
    rest.drivers.push_back(makeDriver(9, "Eve"));
    rest.drivers[0].fuelPercent = 42.0f; // REST-only scoring data
    shm.drivers.push_back(makeDriver(9, "Eve"));
    fillShm(shm.drivers[0]);

    int merged = HybridReader::mergeTelemetry(rest, shm);
    CHECK(merged == 1);
    const DriverInfo& d = rest.drivers[0];
    CHECK(d.fuelPercent == doctest::Approx(42.0f)); // REST value survives
    CHECK(d.batteryPercent == doctest::Approx(78.5f)); // SHM value merged
    CHECK(d.wheels[0].wear == doctest::Approx(0.5f));
}

TEST_CASE("Hybrid merge preserves explicit REST zero fuel and virtual energy") {
    GameState rest, shm;
    auto d = makeDriver(7, "Alice");
    d.hasFuelPercent = true;
    d.fuelPercent = 0.0f;
    d.virtualEnergyPercent = 36.0f;
    rest.drivers.push_back(d);
    d.fuelPercent = 70.0f;
    d.virtualEnergyPercent.reset();
    shm.drivers.push_back(d);
    REQUIRE(HybridReader::mergeTelemetry(rest, shm) == 1);
    CHECK(rest.drivers[0].fuelPercent == 0.0f);
    REQUIRE(rest.drivers[0].virtualEnergyPercent.has_value());
    CHECK(*rest.drivers[0].virtualEnergyPercent == 36.0f);
}

TEST_CASE("Hybrid keeps REST classification when SHM has an older position") {
    GameState rest, shm;
    auto d=makeDriver(7,"Alice");
    d.category=Category::LMGT3; d.position=3; d.hasGapLeader=true; d.gapLeader=12;
    rest.drivers.push_back(d);
    d.position=4; d.lapsBehindLeader=2; d.gapLeader=25;
    shm.drivers.push_back(d);
    REQUIRE(HybridReader::mergeTelemetry(rest,shm)==1);
    CHECK(rest.drivers[0].position==3);
    CHECK(rest.drivers[0].positionClass==1);
    CHECK(rest.drivers[0].gapLeader==doctest::Approx(12.0f));
    CHECK_FALSE(rest.drivers[0].lapsBehindLeader.has_value());
}

TEST_CASE("Hybrid rejects a reused slot occupied by a different driver") {
    GameState rest, shm;
    rest.drivers.push_back(makeDriver(7, "Bob"));
    shm.drivers.push_back(makeDriver(7, "Alice"));
    fillShm(shm.drivers.front());
    shm.drivers.front().hasImpact = true;
    CHECK(HybridReader::mergeTelemetry(rest, shm) == 0);
    CHECK_FALSE(rest.drivers.front().hasImpact);
    CHECK(rest.drivers.front().batteryPercent == 0.0f);
}

TEST_CASE("Hybrid resolves unique name fallback and translates slot resets") {
    GameState rest, shm;
    rest.drivers.push_back(makeDriver(7, "Alice"));
    shm.drivers.push_back(makeDriver(7, "Bob"));
    shm.drivers.push_back(makeDriver(8, "Alice"));
    fillShm(shm.drivers[1]);
    shm.slotResets.push_back(8);
    REQUIRE(HybridReader::mergeTelemetry(rest, shm) == 1);
    REQUIRE(rest.slotResets.size() == 1);
    CHECK(rest.slotResets[0] == 7);
    CHECK(rest.drivers[0].batteryPercent == doctest::Approx(78.5f));
}

TEST_CASE("Hybrid rejects ambiguous name fallback and reserves exact matches") {
    GameState rest, shm;
    rest.drivers.push_back(makeDriver(7, "Alice"));
    rest.drivers.push_back(makeDriver(8, "Alice"));
    shm.drivers.push_back(makeDriver(8, "Alice"));
    fillShm(shm.drivers[0]);
    REQUIRE(HybridReader::mergeTelemetry(rest, shm) == 1);
    CHECK(rest.drivers[0].batteryPercent == 0.0f);
    CHECK(rest.drivers[1].batteryPercent == doctest::Approx(78.5f));
}

TEST_CASE("Hybrid never enriches standings with a divergent session clock") {
    GameState rest, shm;
    rest.gameTime = 100.0f;
    shm.gameTime = 90.0f;
    rest.drivers.push_back(makeDriver(7, "Alice"));
    shm.drivers.push_back(makeDriver(7, "Alice"));
    fillShm(shm.drivers[0]);
    shm.drivers[0].hasImpact = true;
    CHECK(HybridReader::mergeTelemetry(rest, shm) == 0);
    CHECK_FALSE(rest.drivers[0].hasImpact);
    shm.gameTime = 99.0f;
    CHECK(HybridReader::mergeTelemetry(rest, shm) == 1);
    CHECK(rest.drivers[0].hasImpact);
}

TEST_CASE("Independent incident sample uses SHM phase/time and excludes unmatched REST drivers") {
    GameState rest, shm;
    rest.gameTime=100.0f; rest.gamePhase=4;
    rest.drivers.push_back(makeDriver(7,"Alice"));
    rest.drivers.push_back(makeDriver(8,"Bob"));
    shm.gameTime=100.05f; shm.gamePhase=5;
    shm.drivers.push_back(makeDriver(3,"Alice"));
    shm.drivers.front().hasImpact=true;
    shm.slotResets.push_back(3);
    auto sample=HybridReader::buildIncidentSample(rest,shm);
    REQUIRE(sample.has_value());
    REQUIRE(sample->drivers.size()==1);
    CHECK(sample->drivers.front().id==7);
    CHECK(sample->drivers.front().hasImpact);
    CHECK(sample->gameTime==doctest::Approx(100.05f));
    CHECK(sample->gamePhase==5);
    REQUIRE(sample->slotResets.size()==1);
    CHECK(sample->slotResets.front()==7);
    CHECK_FALSE(rest.drivers.front().hasImpact);
}
TEST_CASE("Independent incident sample rejects mismatches and invalid clocks") {
    GameState rest, shm;
    rest.gameTime=100.0f;
    shm.gameTime=90.0f;
    rest.drivers.push_back(makeDriver(7,"Alice"));
    shm.drivers.push_back(makeDriver(7,"Alice"));
    CHECK_FALSE(HybridReader::buildIncidentSample(rest,shm).has_value());
    shm.gameTime=100.0f;
    shm.drivers.front().name="Bob";
    CHECK_FALSE(HybridReader::buildIncidentSample(rest,shm).has_value());
}

TEST_CASE("Native primary preserves scoring and works without REST") {
    GameState native;
    native.gameTime = 100.0f;
    native.gamePhase = 5;
    auto d = makeDriver(7,"Alice");
    d.position = 2;
    d.hasNativeTelemetry = true;
    d.hasImpact = true;
    native.drivers.push_back(d);
    native.slotResets.push_back(7);
    std::unordered_map<int,int> ids{{7,99}};
    auto view = HybridReader::buildNativeState(native,nullptr,ids);
    CHECK(ids.empty());
    REQUIRE(view.drivers.size()==1);
    CHECK(view.drivers[0].id==7);
    CHECK(view.drivers[0].position==2);
    CHECK(view.gameTime==doctest::Approx(100.0f));
    auto incident=HybridReader::nativeIncidentSample(native);
    REQUIRE(incident.drivers.size()==1);
    CHECK(incident.drivers[0].hasImpact);
    CHECK(incident.slotResets[0]==7);
}

TEST_CASE("Native primary adds REST metadata and translates IDs without changing scoring") {
    GameState native, rest;
    native.gameTime=100.0f; native.gamePhase=5;
    rest.gameTime=99.8f; rest.gamePhase=4;
    auto d=makeDriver(7,"Alice"); d.position=2; d.gapLeader=1.2f;
    native.drivers.push_back(d);
    d.id=47; d.position=9; d.gapLeader=10.0f; d.carNumber="007"; d.virtualEnergyPercent=42.0f;
    rest.drivers.push_back(d);
    std::unordered_map<int,int> ids;
    auto view=HybridReader::buildNativeState(native,&rest,ids);
    REQUIRE(ids.size()==1);
    CHECK(ids.at(7)==47);
    REQUIRE(view.drivers.size()==1);
    CHECK(view.drivers[0].id==7);
    CHECK(view.drivers[0].position==2);
    CHECK(view.drivers[0].gapLeader==doctest::Approx(1.2f));
    CHECK(view.drivers[0].carNumber=="007");
    CHECK(view.gamePhase==5);
    REQUIRE(view.drivers[0].virtualEnergyPercent.has_value());
    CHECK(*view.drivers[0].virtualEnergyPercent==doctest::Approx(42.0f));
}

TEST_CASE("Native command mapping refuses ambiguous identity and incompatible clocks") {
    GameState native, rest;
    native.gameTime=100.0f; rest.gameTime=100.0f;
    native.drivers.push_back(makeDriver(7,"Alice"));
    rest.drivers.push_back(makeDriver(7,"Bob"));
    rest.drivers.push_back(makeDriver(9,"Alice"));
    rest.drivers.push_back(makeDriver(10,"Alice"));
    std::unordered_map<int,int> ids;
    auto view=HybridReader::buildNativeState(native,&rest,ids);
    CHECK(ids.empty());
    CHECK(view.drivers.size()==1);
    rest.drivers.pop_back();
    rest.gameTime=94.0f;
    HybridReader::buildNativeState(native,&rest,ids);
    CHECK(ids.empty());
    rest.gameTime=100.0f;
    HybridReader::buildNativeState(native,&rest,ids);
    REQUIRE(ids.size()==1);
    CHECK(ids.at(7)==9);
}

TEST_CASE("Native incidents exclude scoring-only rows but preserve phase and slot resets") {
    GameState native;
    native.gamePhase=5; native.gameTime=100.0f;
    native.drivers.push_back(makeDriver(7,"Alice"));
    native.drivers.push_back(makeDriver(9,"Bob"));
    native.drivers[1].hasNativeTelemetry=true;
    native.slotResets.push_back(9);
    auto sample=HybridReader::nativeIncidentSample(native);
    REQUIRE(sample.drivers.size()==1);
    CHECK(sample.drivers[0].id==9);
    CHECK(sample.gamePhase==5);
    CHECK(sample.slotResets[0]==9);
}

TEST_CASE("Native queue retains ordered samples and drains exactly once") {
    NativeSampleQueue queue(3);
    GameState a,b,c;
    a.gameTime=1; b.gameTime=2; c.gameTime=3;
    queue.publish(a); queue.publish(b); queue.publish(c);
    auto batch=queue.drain();
    REQUIRE(batch.samples.size()==3);
    CHECK(batch.samples[0].state.gameTime==1);
    CHECK(batch.samples[1].state.gameTime==2);
    CHECK(batch.samples[2].state.gameTime==3);
    CHECK_FALSE(batch.discontinuity);
    CHECK(queue.drain().samples.empty());
}
TEST_CASE("Native queue bounds memory and explicitly marks overflow or remap") {
    NativeSampleQueue queue(2);
    GameState s;
    s.gameTime=1; queue.publish(s);
    s.gameTime=2; queue.publish(s);
    s.gameTime=3; queue.publish(s);
    auto batch=queue.drain();
    REQUIRE(batch.samples.size()==2);
    CHECK(batch.samples[0].state.gameTime==2);
    CHECK(batch.discontinuity);
    CHECK(queue.status().dropped==1);
    queue.publish(s);
    queue.markDiscontinuity();
    CHECK(queue.drain().discontinuity);
    CHECK(queue.status().dropped==2);
    CHECK(queue.drain().samples.empty());
}

TEST_CASE("Native queue concurrent producer and consumer preserve every sample below capacity") {
    NativeSampleQueue queue(1024);
    std::jthread producer([&] {
        for (int i=1;i<=1000;++i) {
            GameState state;
            state.gameTime=static_cast<float>(i);
            queue.publish(std::move(state));
        }
    });
    int seen=0;
    while (seen<1000) {
        auto batch=queue.drain();
        CHECK_FALSE(batch.discontinuity);
        for (const auto& entry:batch.samples) {
            ++seen;
            CHECK(entry.state.gameTime==static_cast<float>(seen));
        }
        if (batch.samples.empty()) std::this_thread::yield();
    }
    producer.join();
    CHECK(queue.status().dropped==0);
    CHECK(queue.status().captured==1000);
}
