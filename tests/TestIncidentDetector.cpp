#include <doctest/doctest.h>
#include "broadcast/IncidentDetector.h"
#include "broadcast/ImpactDetector.h"
#include "broadcast/SuddenStopDetector.h"
#include "broadcast/StoppedCarDetector.h"
#include "broadcast/IncidentConfig.h"

static void registerAllDetectors(IncidentDetector& det) {
    det.addDetector(std::make_unique<ImpactDetector>());
    det.addDetector(std::make_unique<SuddenStopDetector>());
    det.addDetector(std::make_unique<StoppedCarDetector>());
}

// Race-state helper: the incident engine is gated on a green flag
// (gamePhase == GreenFlagPhase). The FIRST analyze() after enabling is a
// reference-only grace frame that seeds state and emits nothing.
static void makeGreen(GameState& st) { st.gamePhase = IncidentConfig::GreenFlagPhase; }

TEST_CASE("IncidentDetector - no incident for normal racing") {
    IncidentDetector detector;
    registerAllDetectors(detector);
    GameState state;
    state.gameTime = 10.0f;
    makeGreen(state);

    DriverInfo d;
    d.id = 1;
    d.speed = 180.0f;
    d.lapsCompleted = 5;
    d.status = DriverStatus::RUNNING;
    state.drivers.push_back(d);

    detector.analyze(state); // grace frame: seeds references, emits nothing
    auto incidents = detector.analyze(state); // normal racing frame
    CHECK(incidents.empty());
}

TEST_CASE("IncidentDetector - sudden stop triggers accident") {
    IncidentDetector detector;
    detector.addDetector(std::make_unique<SuddenStopDetector>());
    GameState state;
    state.gameTime = 10.0f;
    makeGreen(state);

    DriverInfo d;
    d.id = 1;
    d.speed = 170.0f;
    d.lapsCompleted = 5;
    d.lapDistance = 2000.0f;
    d.status = DriverStatus::RUNNING;
    state.drivers.push_back(d);

    detector.analyze(state); // baseline (grace frame seeds references)

    // Crash: big impact + damage, car comes to a stop over several frames.
    state.drivers[0].hasImpact = true;
    state.drivers[0].lastImpactMagnitude = 0.9;
    state.drivers[0].damageAccumulatedImpact = 0.5;

    state.gameTime = 10.4f;
    state.drivers[0].speed = 5.0f;
    state.drivers[0].lapDistance = 2050.0f;
    detector.analyze(state); // frame 1 of sustained low speed

    state.gameTime = 10.8f;
    detector.analyze(state); // frame 2

    state.gameTime = 11.2f;
    auto incidents = detector.analyze(state); // frame 3 -> confirmed
    bool foundAccident = false;
    for (const auto& inc : incidents) {
        if (inc.type == IncidentType::ACCIDENT) foundAccident = true;
    }
    CHECK(foundAccident);
}

TEST_CASE("IncidentDetector - min interval prevents duplicate") {
    IncidentDetector detector;
    detector.addDetector(std::make_unique<SuddenStopDetector>());
    GameState state;
    state.gameTime = 10.0f;
    makeGreen(state);

    DriverInfo d;
    d.id = 1;
    d.speed = 170.0f;
    d.lapsCompleted = 5;
    d.lapDistance = 2000.0f;
    d.status = DriverStatus::RUNNING;
    state.drivers.push_back(d);

    detector.analyze(state); // baseline (grace frame seeds references)

    state.drivers[0].hasImpact = true;
    state.drivers[0].lastImpactMagnitude = 0.9;
    state.drivers[0].damageAccumulatedImpact = 0.5;

    state.gameTime = 10.4f;
    state.drivers[0].speed = 5.0f;
    state.drivers[0].lapDistance = 2050.0f;
    detector.analyze(state); // frame 1

    state.gameTime = 10.8f;
    detector.analyze(state); // frame 2

    state.gameTime = 11.2f;
    auto incidents1 = detector.analyze(state); // frame 3 -> confirmed
    bool found1 = false;
    for (const auto& inc : incidents1) {
        if (inc.type == IncidentType::ACCIDENT) found1 = true;
    }
    CHECK(found1);

    state.gameTime = 11.6f;
    auto incidents2 = detector.analyze(state);
    bool found2 = false;
    for (const auto& inc : incidents2) {
        if (inc.type == IncidentType::ACCIDENT) found2 = true;
    }
    CHECK_FALSE(found2);
}

TEST_CASE("IncidentDetector - stopped car detection") {
    IncidentDetector detector;
    registerAllDetectors(detector);
    GameState state;
    state.gameTime = 10.0f;
    makeGreen(state);

    DriverInfo d;
    d.id = 1;
    d.speed = 180.0f;
    d.lapsCompleted = 5;
    d.lapDistance = 2000.0f;
    d.isPitting = false;
    d.status = DriverStatus::RUNNING;
    state.drivers.push_back(d);

    detector.analyze(state); // baseline snapshot (grace frame seeds state)
    state.gameTime = 11.0f;
    state.drivers[0].speed = 180.0f;
    state.drivers[0].lapDistance = 2100.0f;
    detector.analyze(state); // more baseline

    // Stopped with accumulated crash damage (crash evidence).
    state.drivers[0].damageAccumulatedImpact = 0.4;
    state.gameTime = 11.4f;
    state.drivers[0].speed = 0.0f;
    state.drivers[0].lapDistance = 2100.0f;
    detector.analyze(state); // frame 1

    state.gameTime = 11.8f;
    detector.analyze(state); // frame 2

    state.gameTime = 12.2f;
    auto incidents = detector.analyze(state); // frame 3 -> confirmed
    bool foundAccident = false;
    for (const auto& inc : incidents) {
        if (inc.type == IncidentType::ACCIDENT) foundAccident = true;
    }
    CHECK(foundAccident);
}

TEST_CASE("Sudden stop confirmation uses simulation time at high sampling rates") {
    SuddenStopDetector detector;
    CarHistory history;
    GameState state;
    state.gameTime = 100.0f;
    DriverInfo d;
    d.id = 1; d.speed = 180.0f; d.status = DriverStatus::RUNNING;
    CHECK_FALSE(detector.detect(d.id,d,history,state).has_value());
    d.speed=5.0f;
    d.damageAccumulatedImpact=0.6;
    state.gameTime=100.1f;
    CHECK_FALSE(detector.detect(d.id,d,history,state).has_value());
    for (int i=0;i<10;++i)
        CHECK_FALSE(detector.detect(d.id,d,history,state).has_value());
    for (int i=1;i<=9;++i) {
        state.gameTime=100.1f+0.02f*i;
        CHECK_FALSE(detector.detect(d.id,d,history,state).has_value());
    }
    state.gameTime=100.32f;
    CHECK(detector.detect(d.id,d,history,state).has_value());
}

TEST_CASE("Sudden stop cannot infer eight seconds stopped from a new driver default") {
    SuddenStopDetector detector;
    CarHistory history;
    GameState state;
    state.gameTime=1000.0f;
    DriverInfo d; d.id=1; d.status=DriverStatus::RUNNING; d.speed=180.0f;
    CHECK_FALSE(detector.detect(d.id,d,history,state).has_value());
    d.speed=0;
    for (int i=1;i<=5;++i) {
        state.gameTime=1000.0f+0.1f*i;
        CHECK_FALSE(detector.detect(d.id,d,history,state).has_value());
    }
}
