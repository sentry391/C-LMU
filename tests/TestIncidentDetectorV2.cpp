#include <doctest/doctest.h>
#include "broadcast/IncidentDetector.h"
#include "broadcast/ImpactDetector.h"
#include "broadcast/SuddenStopDetector.h"
#include "broadcast/StoppedCarDetector.h"
#include "broadcast/OffTrackDetector.h"
#include "broadcast/SpinDetector.h"
#include "broadcast/WheelLockDetector.h"
#include "broadcast/ContactDetector.h"
#include "broadcast/MultiCarDetector.h"

using namespace std;

static void addStandardDetectors(IncidentDetector& det) {
    det.addDetector(make_unique<ImpactDetector>());
    det.addDetector(make_unique<SuddenStopDetector>());
    det.addDetector(make_unique<StoppedCarDetector>());
}

TEST_CASE("ImpactDetector - light impact classified and hysteresis dedups") {
    ImpactDetector det;
    GameState state;
    state.gameTime = 100.0f;
    DriverInfo d;
    d.id = 1;
    d.hasImpact = true;
    d.lastImpactET = 99.5;
    d.lastImpactMagnitude = 0.2;   // light, but above ImpactMinMagnitude (0.15)
    CarHistory hist;

    auto inc = det.detect(1, d, hist, state);
    REQUIRE(inc.has_value());
    CHECK(inc->type == IncidentType::IMPACT);
    CHECK(inc->severity == Severity::LIGHT);

    // Same impact ET again -> no duplicate (hysteresis).
    auto again = det.detect(1, d, hist, state);
    CHECK_FALSE(again.has_value());

    // A distinct, stronger impact -> detected.
    d.lastImpactET = 100.2;
    d.lastImpactMagnitude = 1.2;
    auto strong = det.detect(1, d, hist, state);
    REQUIRE(strong.has_value());
    CHECK(strong->severity == Severity::SEVERE);
}

TEST_CASE("OffTrackDetector - 4 wheels on grass after debounce") {
    OffTrackDetector det;
    GameState state;
    state.gameTime = 200.0f;
    DriverInfo d;
    d.id = 2;
    d.status = DriverStatus::RUNNING;
    CarHistory hist;

    // Sustained off-track: fill wheelSurface with grass for debounce time
    // (SurfaceDebounceMs = 400 ms; frames at 0.02 s = 20 ms each).
    std::optional<Incident> last;
    for (int f = 0; f < 24; ++f) {
        state.gameTime = 200.0f + f * 0.02f;
        d.wheelSurface = {SurfaceType::GRASS, SurfaceType::GRASS,
                          SurfaceType::GRASS, SurfaceType::GRASS};
        auto inc = det.detect(2, d, hist, state);
        // Up to 380 ms nothing may fire: strictly below the 400 ms debounce.
        // (The remaining 20 ms window at f=19 is float-sensitive, so only the
        // earlier frames assert the hold-back — L46.)
        if (f < 19) CHECK_FALSE(inc.has_value());
        if (inc) last = std::move(inc);
    }
    REQUIRE(last.has_value());
    CHECK(last->type == IncidentType::OFF_TRACK);
    CHECK(last->description.find("4 wheels") != string::npos);
}

TEST_CASE("OffTrackDetector - rumble strip brief touch is ignored") {
    OffTrackDetector det;
    GameState state;
    state.gameTime = 300.0f;
    DriverInfo d;
    d.id = 3;
    CarHistory hist;

    // 2 frames on rumble strip is below debounce -> no incident.
    d.wheelSurface = {SurfaceType::RUMBLE_STRIP, SurfaceType::RUMBLE_STRIP,
                      SurfaceType::DRY, SurfaceType::DRY};
    CHECK_FALSE(det.detect(3, d, hist, state).has_value());
    CHECK_FALSE(det.detect(3, d, hist, state).has_value());
}

TEST_CASE("SpinDetector - full spin yaw rate") {
    SpinDetector det;
    GameState state;
    state.gameTime = 400.0f;
    DriverInfo d;
    d.id = 4;
    d.speed = 120.0f;
    CarHistory hist;

    // First frame initializes.
    d.localRot = {0, 0, 0};
    d.yaw = 0.0f;
    det.detect(4, d, hist, state);

    // Sustained high yaw rate -> full spin.
    d.localRot = {0, 4.0f, 0};
    d.yaw = 0.1f;
    auto inc = det.detect(4, d, hist, state);
    REQUIRE(inc.has_value());
    CHECK(inc->type == IncidentType::SPIN);
    CHECK(inc->magnitude > 0.7f);
}

TEST_CASE("WheelLockDetector - single wheel lock") {
    WheelLockDetector det;
    GameState state;
    state.gameTime = 500.0f;
    DriverInfo d;
    d.id = 5;
    d.speed = 120.0f;   // km/h -> ~33 m/s
    d.brakeInput = 0.8f;
    d.wheelRotation = {0.1f, 100.0f, 100.0f, 100.0f}; // FL locked (~0 m/s), others ~32 m/s
    CarHistory hist;

    auto inc = det.detect(5, d, hist, state);
    REQUIRE(inc.has_value());
    CHECK(inc->type == IncidentType::WHEEL_LOCK);
}

TEST_CASE("ContactDetector - correlated impact becomes car contact") {
    ContactDetector det;
    GameState state;
    state.gameTime = 600.0f;
    CarHistory h1, h2;

    DriverInfo a, b;
    a.id = 10;
    a.hasImpact = true;
    a.lastImpactET = 599.5;
    a.lastImpactMagnitude = 0.8;
    a.lastImpactPos = {100, 0, 100};

    b.id = 11;
    b.hasImpact = true;
    b.lastImpactET = 599.4;
    b.lastImpactMagnitude = 0.8;
    b.lastImpactPos = {105, 0, 100};

    // Detect both cars (order matters: first registers, second finds correlation).
    auto incB = det.detect(11, b, h2, state);   // registers B
    auto incA = det.detect(10, a, h1, state);   // A finds B
    REQUIRE(incA.has_value());
    CHECK(incA->type == IncidentType::IMPACT);
    CHECK(!incA->involvedDrivers.empty());
}

TEST_CASE("MultiCarDetector - groups only time+space near incidents") {
    MultiCarDetector mc;
    Incident inc1, inc2, incFar;
    inc1.driverId = 1;
    inc1.gameTime = 100.0f;
    inc1.worldPos = {1000, 0, 1000};
    inc2.driverId = 2;
    inc2.gameTime = 100.2f;
    inc2.worldPos = {1010, 0, 1005};
    incFar.driverId = 3;
    incFar.gameTime = 100.3f;
    incFar.worldPos = {5000, 0, 5000}; // far away -> not grouped

    auto out = mc.group({inc1, inc2, incFar});
    REQUIRE(out.size() == 2);
    // One multi-car (1+2 collapsed into a single record, identified by the
    // involved other driver), one single (far, no involved drivers).
    int multiCount = 0, singleCount = 0;
    for (const auto& i : out) {
        if (i.involvedDrivers.size() >= 1) multiCount++;
        else singleCount++;
    }
    CHECK(multiCount == 1);
    CHECK(singleCount == 1);
    CHECK(out[0].involvedDrivers.size() == 1);
}

TEST_CASE("MultiCarDetector - keeps ACCIDENT over first-impact IMPACT") {
    MultiCarDetector mc;
    Incident imp, acc;
    imp.driverId = 1;
    imp.type = IncidentType::IMPACT;
    imp.gameTime = 100.0f;
    imp.worldPos = {1000, 0, 1000};
    imp.magnitude = 0.4f;
    acc.driverId = 2;
    acc.type = IncidentType::ACCIDENT;
    acc.gameTime = 100.2f;
    acc.worldPos = {1008, 0, 1002};
    acc.magnitude = 0.9f;

    auto out = mc.group({imp, acc});
    REQUIRE(out.size() == 1);
    CHECK(out[0].type == IncidentType::ACCIDENT);
    CHECK(out[0].involvedDrivers.size() == 1);
    CHECK(out[0].magnitude == doctest::Approx(0.9f));
}

TEST_CASE("IncidentDetector - promotes meaningful impacts to ACCIDENT") {
    IncidentDetector det;
    det.addDetector(std::make_unique<ImpactDetector>());
    GameState state;
    state.gameTime = 700.0f;
    state.gamePhase = 5; // green flag: gate open (first analyze = grace frame)
    DriverInfo d;
    d.id = 20;
    d.speed = 150.0f;
    d.status = DriverStatus::RUNNING;
    state.drivers.push_back(d);

    det.analyze(state); // grace frame: seeds references, emits nothing

    state.drivers[0].hasImpact = true;
    state.drivers[0].lastImpactET = 699.9;
    state.drivers[0].lastImpactMagnitude = 1.4;      // heavy hit
    state.drivers[0].damageAccumulatedImpact = 1.4;  // populated crash damage

    auto incidents = det.analyze(state);
    bool foundAccident = false;
    for (const auto& i : incidents)
        if (i.type == IncidentType::ACCIDENT) foundAccident = true;
    CHECK(foundAccident);
}

TEST_CASE("IncidentScoreEngine - score labels") {
    CHECK(string(IncidentScoreEngine::scoreLabel(5)) == "Minor event");
    CHECK(string(IncidentScoreEngine::scoreLabel(30)) == "Incident");
    CHECK(string(IncidentScoreEngine::scoreLabel(55)) == "Accident");
    CHECK(string(IncidentScoreEngine::scoreLabel(90)) == "Critical accident");
}
