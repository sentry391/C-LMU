#include <doctest/doctest.h>
#include "broadcast/IncidentDetector.h"
#include "broadcast/IncidentClassifier.h"
#include "broadcast/IncidentTracker.h"
#include "broadcast/IncidentScoreEngine.h"
#include "broadcast/IncidentConfig.h"
#include "broadcast/ImpactDetector.h"
#include "broadcast/ContactDetector.h"
#include "broadcast/SurfaceDetector.h"
#include "broadcast/SpinDetector.h"
#include "broadcast/DamageDetector.h"
#include "broadcast/StoppedDetector.h"
#include "broadcast/MechanicalDetector.h"
#include "broadcast/SuddenStopDetector.h"
#include <memory>
#include <vector>
#include <algorithm>

using namespace std;

// ---------------------------------------------------------------------------
// ACCIDENT model: the pipeline surfaces exactly ONE public type (ACCIDENT)
// with four severities (LEVE/MEDIO/FUERTE/MUY_FUERTE). Everything else the
// detectors emit is internal evidence; without a real physical accident it
// produces NOTHING. This file locks in that contract (spec tests).
// ---------------------------------------------------------------------------

static void registerPipeline(IncidentDetector& det) {
    det.addDetector(make_unique<ImpactDetector>());
    det.addDetector(make_unique<ContactDetector>());
    det.addDetector(make_unique<SurfaceDetector>());
    det.addDetector(make_unique<SuddenStopDetector>());
    det.addDetector(make_unique<SpinDetector>());
    det.addDetector(make_unique<DamageDetector>());
    det.addDetector(make_unique<StoppedDetector>());
    det.addDetector(make_unique<MechanicalDetector>());
}

static GameState greenState(float t) {
    GameState st;
    st.gameTime = t;
    st.gamePhase = IncidentConfig::GreenFlagPhase;
    return st;
}

static DriverInfo baseDriver(int id) {
    DriverInfo d;
    d.id = id;
    d.speed = 160.0f;
    d.status = DriverStatus::RUNNING;
    d.category = Category::LMP2;
    d.carClass = "LMP2";
    return d;
}

// Direct classifier helper for deterministic severity tests: feed the raw
// detector events plus driver state and read the emitted ACCIDENT severity.
static Severity classifySeverity(std::vector<Incident> raw, const DriverInfo& drv,
                                 float gameTime = 100.0f) {
    IncidentClassifier cl;
    GameState st = greenState(gameTime);
    st.drivers.push_back(drv);
    auto out = cl.process(std::move(raw), st);
    if (out.empty()) return Severity::LIGHT; // caller must check count first
    return out[0].severity;
}

TEST_CASE("ACCIDENT: light impact without additional evidence is NOT an accident") {
    IncidentDetector det;
    registerPipeline(det);
    auto st = greenState(100.0f);
    DriverInfo d = baseDriver(1);
    d.hasImpact = true;
    d.lastImpactET = 99.8;
    d.lastImpactMagnitude = 0.2;      // light, no damage, no stop, solo
    st.drivers.push_back(d);

    det.analyze(st);   // grace frame: seeds detector references, emits nothing
    CHECK(det.analyze(st).empty());
}

TEST_CASE("ACCIDENT: light impact + damage evidence is ACCIDENT_LEVE") {
    IncidentDetector det;
    registerPipeline(det);
    auto st = greenState(100.0f);
    DriverInfo d = baseDriver(1);
    d.dentSeverity = {2, 0, 0, 0, 0, 0, 0, 0};   // corroborating body damage
    st.drivers.push_back(d);

    det.analyze(st);   // grace frame (no impact yet -> no ET seeded)

    st.gameTime = 100.0f;
    d.hasImpact = true;
    d.lastImpactET = 99.8;
    d.lastImpactMagnitude = 0.2;
    st.drivers[0] = d;
    auto incs = det.analyze(st);
    bool found = false;
    for (const auto& inc : incs) {
        if (inc.type == IncidentType::ACCIDENT) {
            found = true;
            CHECK(inc.severity == Severity::LIGHT); // ACCIDENT_LEVE
            CHECK(string(IncidentTracker::severityName(inc.severity)) == "ACCIDENT_LEVE");
        }
    }
    CHECK(found);
}

TEST_CASE("ACCIDENT: medium impact is ACCIDENT_MEDIO") {
    IncidentClassifier cl;
    GameState st = greenState(100.0f);
    DriverInfo d = baseDriver(2);
    d.hasImpact = true;
    d.damageAccumulatedImpact = 1.0f;
    st.drivers.push_back(d);

    Incident e;
    e.type = IncidentType::IMPACT;
    e.driverId = 2;
    e.gameTime = 99.9f;
    e.magnitude = 0.5f;               // >= ImpactLightMax, < ImpactModerateMax
    auto out = cl.process({e}, st);
    REQUIRE(out.size() == 1);
    CHECK(out[0].type == IncidentType::ACCIDENT);
    CHECK(out[0].severity == Severity::MODERATE); // ACCIDENT_MEDIO
}

TEST_CASE("ACCIDENT: strong impact is ACCIDENT_FUERTE") {
    IncidentClassifier cl;
    GameState st = greenState(100.0f);
    DriverInfo d = baseDriver(3);
    d.hasImpact = true;
    d.damageAccumulatedImpact = 1.2f;
    st.drivers.push_back(d);

    Incident e;
    e.type = IncidentType::IMPACT;
    e.driverId = 3;
    e.gameTime = 99.9f;
    e.magnitude = 1.5f;               // >= ImpactModerateMax, < ImpactSevereMax
    auto out = cl.process({e}, st);
    REQUIRE(out.size() == 1);
    CHECK(out[0].type == IncidentType::ACCIDENT);
    CHECK(out[0].severity == Severity::SEVERE);   // ACCIDENT_FUERTE
}

TEST_CASE("ACCIDENT: very strong impact is ACCIDENT_MUY_FUERTE") {
    IncidentClassifier cl;
    GameState st = greenState(100.0f);
    DriverInfo d = baseDriver(4);
    d.hasImpact = true;
    d.damageAccumulatedImpact = 2.0f;
    st.drivers.push_back(d);

    Incident e;
    e.type = IncidentType::IMPACT;
    e.driverId = 4;
    e.gameTime = 99.9f;
    e.magnitude = 2.5f;               // >= ImpactSevereMax
    auto out = cl.process({e}, st);
    REQUIRE(out.size() == 1);
    CHECK(out[0].type == IncidentType::ACCIDENT);
    CHECK(out[0].severity == Severity::CRITICAL); // ACCIDENT_MUY_FUERTE
}

TEST_CASE("ACCIDENT: off-track alone is NOT an incident") {
    IncidentDetector det;
    registerPipeline(det);
    auto st = greenState(200.0f);
    DriverInfo d = baseDriver(5);
    d.speed = 300.0f;
    d.wheelSurface = {SurfaceType::GRAVEL, SurfaceType::GRAVEL,
                      SurfaceType::GRAVEL, SurfaceType::GRAVEL};
    st.drivers.push_back(d);
    bool emitted = false;
    for (int f = 0; f < 12; ++f) {
        st.gameTime = 200.0f + f * 0.05f;
        if (!det.analyze(st).empty()) emitted = true;
    }
    CHECK_FALSE(emitted);
}

TEST_CASE("ACCIDENT: spin alone is NOT an incident") {
    IncidentDetector det;
    registerPipeline(det);
    auto st = greenState(400.0f);
    DriverInfo d = baseDriver(6);
    d.speed = 130.0f;
    st.drivers.push_back(d);
    auto& cd = st.drivers[0];
    cd.yaw = 0.0f;
    cd.localRot = {0.0f, 0.0f, 0.0f};
    det.analyze(st);                    // init spin state

    st.gameTime = 401.0f;
    cd.yaw = 0.5f;
    cd.localRot = {0.0f, 4.0f, 0.0f};   // clean spin, no crash evidence
    CHECK(det.analyze(st).empty());
}

TEST_CASE("ACCIDENT: mechanical symptom alone is NOT an incident") {
    IncidentDetector det;
    registerPipeline(det);
    auto st = greenState(500.0f);
    DriverInfo d = baseDriver(7);
    d.speed = 120.0f;
    st.drivers.push_back(d);
    det.analyze(st);                    // grace frame

    st.gameTime = 501.0f;
    st.drivers[0].hasDetachedParts = true;  // mechanical, no impact
    CHECK(det.analyze(st).empty());
}

TEST_CASE("ACCIDENT: damage without impact is NOT an incident") {
    IncidentDetector det;
    registerPipeline(det);
    auto st = greenState(520.0f);
    DriverInfo d = baseDriver(8);
    d.speed = 150.0f;
    d.dentSeverity = {2, 2, 0, 0, 0, 0, 0, 0};
    st.drivers.push_back(d);
    det.analyze(st);
    st.gameTime = 521.0f;
    CHECK(det.analyze(st).empty());
}

TEST_CASE("ACCIDENT: combined evidence yields ONE ACCIDENT, never duplicates") {
    IncidentClassifier cl;
    GameState st = greenState(100.0f);
    DriverInfo d = baseDriver(9);
    d.speed = 20.0f;
    d.hasImpact = true;
    d.hasDetachedParts = true;
    st.drivers.push_back(d);

    Incident impact, off, mech, spin, stop;
    impact.type = IncidentType::IMPACT;
    impact.driverId = 9;
    impact.gameTime = 99.9f;
    impact.magnitude = 1.5f;

    off.type = IncidentType::OFF_TRACK;
    off.driverId = 9;
    off.gameTime = 99.95f;

    mech.type = IncidentType::MECHANICAL;
    mech.driverId = 9;
    mech.gameTime = 99.95f;

    spin.type = IncidentType::SPIN;
    spin.driverId = 9;
    spin.gameTime = 99.96f;
    spin.magnitude = 0.8f;

    stop.type = IncidentType::STOPPED;
    stop.driverId = 9;
    stop.gameTime = 99.97f;

    auto out = cl.process({impact, off, mech, spin, stop}, st);
    // Exactly one ACCIDENT for this car, with all evidence as modifiers.
    REQUIRE(out.size() == 1);
    CHECK(out[0].type == IncidentType::ACCIDENT);
    CHECK(out[0].magnitude == doctest::Approx(1.5f));
    CHECK(find(out[0].modifiers.begin(), out[0].modifiers.end(),
               IncidentType::SPIN) != out[0].modifiers.end());
    CHECK(find(out[0].modifiers.begin(), out[0].modifiers.end(),
               IncidentType::DAMAGE) != out[0].modifiers.end());
    CHECK(out[0].modifiers.size() >= 3); // IMPACT + OFF_TRACK + MECHANICAL + SPIN + ...
}

TEST_CASE("ACCIDENT: green-flag gate - closed phase produces NOTHING") {
    IncidentDetector det;
    registerPipeline(det);
    GameState st;
    st.gameTime = 100.0f;
    st.gamePhase = IncidentConfig::SafetyCarPhase;  // FCY/SC: engine closed
    DriverInfo d = baseDriver(10);
    d.hasImpact = true;
    d.lastImpactET = 99.9;
    d.lastImpactMagnitude = 2.5f;      // would be MUY_FUERTE under green
    st.drivers.push_back(d);
    CHECK(det.analyze(st).empty());

    // Same driver under green DOES emit.
    st.gamePhase = IncidentConfig::GreenFlagPhase;
    st.gameTime = 102.0f;
    det.analyze(st);                   // grace frame
    st.gameTime = 103.0f;
    st.drivers[0].lastImpactET = 102.9;
    bool found = false;
    for (const auto& inc : det.analyze(st))
        if (inc.type == IncidentType::ACCIDENT) found = true;
    CHECK(found);
}

TEST_CASE("ACCIDENT: severity broadcast checkbox filter (accidentShown)") {
    ReplayConfig cfg;
    CHECK(accidentShown(cfg, Severity::LIGHT));
    CHECK(accidentShown(cfg, Severity::CRITICAL));

    cfg.showAccidentLight = false;
    cfg.showAccidentVeryStrong = false;
    CHECK_FALSE(accidentShown(cfg, Severity::LIGHT));
    CHECK_FALSE(accidentShown(cfg, Severity::CRITICAL));
    CHECK(accidentShown(cfg, Severity::MODERATE));
    CHECK(accidentShown(cfg, Severity::SEVERE));
}

TEST_CASE("ACCIDENT: multi-vehicle crash groups into ONE accident") {
    IncidentDetector det;
    registerPipeline(det);
    auto st = greenState(700.0f);
    DriverInfo a = baseDriver(11);
    DriverInfo b = baseDriver(12);
    a.worldPos = {1000.0f, 0.0f, 1000.0f};
    b.worldPos = {1010.0f, 0.0f, 1005.0f};
    st.drivers.push_back(a);
    st.drivers.push_back(b);
    det.analyze(st);                   // grace frame

    st.gameTime = 701.0f;
    st.drivers[0].hasImpact = true;
    st.drivers[0].lastImpactET = 700.9f;
    st.drivers[0].lastImpactMagnitude = 1.3f;
    st.drivers[0].damageAccumulatedImpact = 1.2f;
    st.drivers[1].hasImpact = true;
    st.drivers[1].lastImpactET = 700.95f;
    st.drivers[1].lastImpactMagnitude = 1.3f;
    st.drivers[1].damageAccumulatedImpact = 1.2f;

    auto incs = det.analyze(st);
    bool grouped = false;
    for (const auto& inc : incs) {
        if (inc.type == IncidentType::ACCIDENT && !inc.involvedDrivers.empty()) {
            grouped = true;
            CHECK(inc.involvedDrivers.size() == 1);
            CHECK(inc.replayPriority >= 90.0f);  // multi-car gets top priority
        }
    }
    CHECK(grouped);
}

TEST_CASE("ACCIDENT: episode cooldown suppresses immediate re-emission") {
    IncidentClassifier cl;
    GameState st = greenState(100.0f);
    DriverInfo d = baseDriver(13);
    d.speed = 20.0f;
    d.hasImpact = true;
    st.drivers.push_back(d);

    auto makeImpact = [&](float t, float mag) {
        Incident e;
        e.type = IncidentType::IMPACT;
        e.driverId = 13;
        e.gameTime = t;
        e.magnitude = mag;
        return e;
    };

    auto first = cl.process({makeImpact(99.9f, 1.5f)}, st);
    REQUIRE(first.size() == 1);

    st.gameTime = 102.0f;   // inside EpisodeMinInterval (6 s)
    CHECK(cl.process({makeImpact(101.8f, 1.6f)}, st).empty());

    st.gameTime = 108.0f;   // past the interval -> a NEW accident is allowed
    REQUIRE(cl.process({makeImpact(107.9f, 1.5f)}, st).size() == 1);
}

TEST_CASE("ACCIDENT: severity names and score labels") {
    CHECK(string(IncidentTracker::severityName(Severity::LIGHT)) == "ACCIDENT_LEVE");
    CHECK(string(IncidentTracker::severityName(Severity::MODERATE)) == "ACCIDENT_MEDIO");
    CHECK(string(IncidentTracker::severityName(Severity::SEVERE)) == "ACCIDENT_FUERTE");
    CHECK(string(IncidentTracker::severityName(Severity::CRITICAL)) == "ACCIDENT_MUY_FUERTE");
}

TEST_CASE("ACCIDENT: spin + real body damage (wall hit) escalates to ACCIDENT") {
    IncidentDetector det;
    registerPipeline(det);
    auto st = greenState(800.0f);
    DriverInfo d = baseDriver(14);
    d.speed = 130.0f;
    d.dentSeverity = {2, 2, 2, 2, 2, 2, 2, 2};
    st.drivers.push_back(d);
    auto& cd = st.drivers[0];
    cd.yaw = 0.0f;
    cd.localRot = {0.0f, 0.0f, 0.0f};
    det.analyze(st);                    // init spin state

    st.gameTime = 801.0f;
    cd.yaw = 0.5f;
    cd.localRot = {0.0f, 4.0f, 0.0f};   // spin + body damage, no SDK impact
    auto incs = det.analyze(st);
    bool found = false;
    for (const auto& inc : incs) {
        if (inc.type == IncidentType::ACCIDENT) {
            found = true;
            CHECK(find(inc.modifiers.begin(), inc.modifiers.end(),
                       IncidentType::SPIN) != inc.modifiers.end());
        }
    }
    CHECK(found);
}

TEST_CASE("ACCIDENT: light two-car contact is an ACCIDENT (car contact evidence)") {
    IncidentDetector det;
    registerPipeline(det);
    auto st = greenState(900.0f);
    DriverInfo a = baseDriver(15);
    DriverInfo b = baseDriver(16);
    a.worldPos = {2000.0f, 0.0f, 2000.0f};
    b.worldPos = {2005.0f, 0.0f, 2002.0f};
    st.drivers.push_back(a);
    st.drivers.push_back(b);
    det.analyze(st);                    // grace frame

    st.gameTime = 901.0f;
    st.drivers[0].hasImpact = true;
    st.drivers[0].lastImpactET = 900.9f;
    st.drivers[0].lastImpactMagnitude = 0.2f;
    st.drivers[1].hasImpact = true;
    st.drivers[1].lastImpactET = 900.92f;
    st.drivers[1].lastImpactMagnitude = 0.2f;

    auto incs = det.analyze(st);
    bool found = false;
    for (const auto& inc : incs)
        if (inc.type == IncidentType::ACCIDENT) found = true;
    CHECK(found);
}

TEST_CASE("ACCIDENT: no accident survives without game-phase green") {
    // Regression guard: even a MUY_FUERTE impact under a closed phase yields
    // an empty output (the gate is evaluated before the classifier runs).
    IncidentDetector det;
    registerPipeline(det);
    GameState st;
    st.gameTime = 100.0f;
    st.gamePhase = 0;                   // pre-session
    DriverInfo d = baseDriver(17);
    d.hasImpact = true;
    d.lastImpactET = 99.9;
    d.lastImpactMagnitude = 3.0f;
    st.drivers.push_back(d);
    CHECK(det.analyze(st).empty());
}
