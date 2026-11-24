#include <doctest/doctest.h>
#include "broadcast/IncidentDetector.h"
#include "broadcast/IncidentClassifier.h"
#include "broadcast/ImpactDetector.h"
#include "broadcast/ContactDetector.h"
#include "broadcast/SurfaceDetector.h"
#include "broadcast/SpinDetector.h"
#include "broadcast/DamageDetector.h"
#include "broadcast/StoppedDetector.h"
#include "broadcast/MechanicalDetector.h"
#include "broadcast/SuddenStopDetector.h"
#include "broadcast/IncidentConfig.h"
#include <memory>
#include <vector>

using namespace std;

// Registers the new primary-event pipeline exactly as the application does.
// Each detector is responsible for ONE concept; the IncidentClassifier does the
// classification.
static void registerPrimaryPipeline(IncidentDetector& det) {
    det.addDetector(make_unique<ImpactDetector>());
    det.addDetector(make_unique<ContactDetector>());
    det.addDetector(make_unique<SurfaceDetector>());
    det.addDetector(make_unique<SuddenStopDetector>());
    det.addDetector(make_unique<SpinDetector>());
    det.addDetector(make_unique<DamageDetector>());
    det.addDetector(make_unique<StoppedDetector>());
    det.addDetector(make_unique<MechanicalDetector>());
}

static GameState makeState(float t) {
    GameState st;
    st.gameTime = t;
    // Green-flag master gate: the engine is only active while racing under
    // green (mGamePhase == 5), otherwise every analyze() returns {}.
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

TEST_CASE("Toque leve (light contact) is NOT an accident") {
    IncidentDetector det;
    registerPrimaryPipeline(det);
    auto st = makeState(100.0f);

    DriverInfo d = baseDriver(1);
    d.hasImpact = true;
    d.lastImpactET = 99.8;
    d.lastImpactMagnitude = 0.2;           // light kerb/grass touch, no damage, no stop
    st.drivers.push_back(d);

    det.analyze(st);   // grace frame: seeds detector references, emits nothing
    auto incs = det.analyze(st);
    CHECK(incs.empty());
}

TEST_CASE("Hard braking with no impact is NOT an incident") {
    IncidentDetector det;
    registerPrimaryPipeline(det);
    auto st = makeState(50.0f);

    DriverInfo d = baseDriver(1);
    d.brakeInput = 0.95f;                  // strong braking
    d.gForceLong = -1.1f;
    st.drivers.push_back(d);

    det.analyze(st);   // grace frame
    auto incs = det.analyze(st);
    CHECK(incs.empty());
}

TEST_CASE("Entering the pits is NOT an incident") {
    IncidentDetector det;
    registerPrimaryPipeline(det);
    auto st = makeState(50.0f);

    DriverInfo d = baseDriver(1);
    d.isPitting = true;
    d.pitState = 2;
    st.drivers.push_back(d);

    det.analyze(st);   // grace frame
    auto incs = det.analyze(st);
    CHECK(incs.empty());
}

TEST_CASE("Brief kerb (rumble strip) touch is NOT an off-track") {
    IncidentDetector det;
    registerPrimaryPipeline(det);
    auto st = makeState(300.0f);

    DriverInfo d = baseDriver(1);
    // Several frames with rumble strip on the inside wheels: never off-track.
    // The first analyze() is the grace (reference-only) frame; assert on the
    // remaining frames that the sustained rumble-strip contact yields nothing.
    for (int f = 0; f < 12; ++f) {
        st.gameTime = 300.0f + f * 0.02f;
        d.wheelSurface = {SurfaceType::RUMBLE_STRIP, SurfaceType::RUMBLE_STRIP,
                          SurfaceType::DRY, SurfaceType::DRY};
        auto incs = det.analyze(st);
        CHECK(incs.empty());
    }
}

TEST_CASE("Sustained gravel excursion WITHOUT impact is NOT an incident") {
    IncidentDetector det;
    registerPrimaryPipeline(det);
    auto st = makeState(200.0f);

    DriverInfo d = baseDriver(2);
    d.speed = 300.0f;                      // keeps Stopped/Mechanical quiet
    d.wheelSurface = {SurfaceType::GRAVEL, SurfaceType::GRAVEL,
                      SurfaceType::GRAVEL, SurfaceType::GRAVEL};
    st.drivers.push_back(d);

    // Off-track is internal EVIDENCE only; without an impact it never surfaces.
    for (int f = 0; f < 10; ++f) {
        st.gameTime = 200.0f + f * 0.05f;
        CHECK(det.analyze(st).empty());
    }
}

TEST_CASE("Spin with no contact is NOT an incident (evidence only)") {
    IncidentDetector det;
    registerPrimaryPipeline(det);
    auto st = makeState(400.0f);

    DriverInfo d = baseDriver(4);
    d.speed = 130.0f;
    st.drivers.push_back(d);
    auto& cd = st.drivers[0];

    // Frame 1: initialise the spin detector.
    cd.yaw = 0.0f;
    cd.localRot = {0.0f, 0.0f, 0.0f};
    det.analyze(st);

    // Frame 2: sustained high yaw rate, no impact signal at all. A clean spin
    // carries no crash evidence, so it must produce NOTHING.
    st.gameTime = 401.0f;
    cd.yaw = 0.5f;
    cd.localRot = {0.0f, 4.0f, 0.0f};
    CHECK(det.analyze(st).empty());
}

TEST_CASE("Spin that hit the environment (body damage, no SDK impact) escalates to ACCIDENT") {
    IncidentDetector det;
    registerPrimaryPipeline(det);
    auto st = makeState(410.0f);

    DriverInfo d = baseDriver(7);
    d.speed = 130.0f;
    d.dentSeverity = {2, 2, 2, 2, 2, 2, 2, 2};   // wall contact damaged the body
    st.drivers.push_back(d);
    auto& cd = st.drivers[0];

    // Frame 1: initialise the spin detector.
    cd.yaw = 0.0f;
    cd.localRot = {0.0f, 0.0f, 0.0f};
    det.analyze(st);

    // Frame 2: sustained full spin, but NO mLastImpactMagnitude from the SDK
    // (barrier hits often carry none). Only the body damage corroborates it.
    st.gameTime = 411.0f;
    cd.yaw = 0.5f;
    cd.localRot = {0.0f, 4.0f, 0.0f};
    bool accident = false, spin = false;
    for (const auto& inc : det.analyze(st)) {
        if (inc.type == IncidentType::ACCIDENT) {
            accident = true;
            CHECK(find(inc.modifiers.begin(), inc.modifiers.end(),
                       IncidentType::SPIN) != inc.modifiers.end());
        }
        if (inc.type == IncidentType::SPIN) spin = true;
    }
    CHECK(accident);
    CHECK_FALSE(spin);
}

TEST_CASE("Clean spin with only PAST accumulated damage (no dent now) is NOT an incident") {
    IncidentDetector det;
    registerPrimaryPipeline(det);
    auto st = makeState(430.0f);

    DriverInfo d = baseDriver(14);
    d.speed = 130.0f;
    // Huge session-aggregated impact sum (LMU SDK magnitudes reach hundreds),
    // but NO current body damage: this is the regression that flooded ACCIDENT.
    d.damageAccumulatedImpact = 383.0f;
    d.dentSeverity = {0, 0, 0, 0, 0, 0, 0, 0};
    st.drivers.push_back(d);
    auto& cd = st.drivers[0];

    cd.yaw = 0.0f;
    cd.localRot = {0.0f, 0.0f, 0.0f};
    det.analyze(st);

    st.gameTime = 431.0f;
    cd.yaw = 0.5f;
    cd.localRot = {0.0f, 4.0f, 0.0f};
    // No current crash evidence -> nothing is emitted.
    CHECK(det.analyze(st).empty());
}

TEST_CASE("Detached part with NO impact is internal evidence only (never an incident)") {
    IncidentDetector det;
    registerPrimaryPipeline(det);
    auto st = makeState(500.0f);

    DriverInfo d = baseDriver(5);
    d.speed = 120.0f;
    st.drivers.push_back(d);

    det.analyze(st);                     // grace frame: engine opens, nothing emitted

    st.gameTime = 501.0f;
    st.drivers[0].hasDetachedParts = true;  // mechanical symptom, no impact
    // A detached part is EVIDENCE; without an impact it never surfaces.
    CHECK(det.analyze(st).empty());
}

TEST_CASE("Detached part WITH impact is an ACCIDENT, never a MECHANICAL") {
    IncidentDetector det;
    registerPrimaryPipeline(det);
    auto st = makeState(519.0f);

    DriverInfo d = baseDriver(6);
    d.speed = 20.0f;
    st.drivers.push_back(d);

    det.analyze(st);                     // grace frame: engine opens, nothing emitted

    st.gameTime = 520.0f;
    st.drivers[0].hasImpact = true;
    st.drivers[0].lastImpactET = 519.9;
    st.drivers[0].lastImpactMagnitude = 1.5;           // hard hit
    st.drivers[0].damageAccumulatedImpact = 1.2;
    st.drivers[0].hasDetachedParts = true;

    auto incs = det.analyze(st);
    bool accident = false, mech = false;
    for (const auto& inc : incs) {
        if (inc.type == IncidentType::ACCIDENT) accident = true;
        if (inc.type == IncidentType::MECHANICAL) mech = true;
    }
    CHECK(accident);
    CHECK_FALSE(mech);
}

TEST_CASE("Accident + spin keeps ACCIDENT as primary with SPIN modifier") {
    IncidentDetector det;
    registerPrimaryPipeline(det);
    auto st = makeState(600.0f);

    DriverInfo d = baseDriver(6);
    d.speed = 135.0f;
    st.drivers.push_back(d);
    auto& cd = st.drivers[0];

    cd.yaw = 0.0f;
    cd.localRot = {0.0f, 0.0f, 0.0f};
    det.analyze(st);                         // init spin state

    st.gameTime = 601.0f;
    cd.yaw = 0.5f;
    cd.localRot = {0.0f, 4.0f, 0.0f};
    cd.hasImpact = true;
    cd.lastImpactET = 600.9;
    cd.lastImpactMagnitude = 1.4;
    cd.damageAccumulatedImpact = 1.0;

    auto incs = det.analyze(st);
    bool accidentWithSpin = false;
    for (const auto& inc : incs) {
        if (inc.type == IncidentType::ACCIDENT) {
            // The primary category must remain ACCIDENT; the spin is a modifier.
            CHECK(find(inc.modifiers.begin(), inc.modifiers.end(),
                       IncidentType::SPIN) != inc.modifiers.end());
            accidentWithSpin = true;
        }
    }
    CHECK(accidentWithSpin);
}

TEST_CASE("Multi-car crash groups by time AND distance into one ACCIDENT") {
    IncidentDetector det;
    registerPrimaryPipeline(det);
    auto st = makeState(699.0f);

    DriverInfo a = baseDriver(10);
    DriverInfo b = baseDriver(11);
    a.worldPos = {1000.0f, 0.0f, 1000.0f};
    b.worldPos = {1010.0f, 0.0f, 1005.0f};
    st.drivers.push_back(a);
    st.drivers.push_back(b);

    det.analyze(st);                     // grace frame: engine opens, nothing emitted

    st.gameTime = 700.0f;
    st.drivers[0].hasImpact = true;
    st.drivers[0].lastImpactET = 699.9;
    st.drivers[0].lastImpactMagnitude = 1.3;
    st.drivers[0].damageAccumulatedImpact = 1.2;

    st.drivers[1].hasImpact = true;
    st.drivers[1].lastImpactET = 699.95;
    st.drivers[1].lastImpactMagnitude = 1.3;
    st.drivers[1].damageAccumulatedImpact = 1.2;

    auto incs = det.analyze(st);
    REQUIRE(incs.size() >= 1);
    // A merged multi-car record groups the two crashes together.
    bool grouped = false;
    for (const auto& inc : incs)
        if (inc.type == IncidentType::ACCIDENT && !inc.involvedDrivers.empty()) {
            grouped = true;
            CHECK(inc.involvedDrivers.size() == 1);
            // Multi-car gets top replay priority (100).
            CHECK(inc.replayPriority >= 90.0f);
        }
    CHECK(grouped);
}

TEST_CASE("Light two-car impact (below ImpactLightMax) is still an ACCIDENT") {
    IncidentDetector det;
    registerPrimaryPipeline(det);
    auto st = makeState(719.0f);

    // Both cars report a light impact (0.2G, under ImpactLightMax=0.3) at the
    // same instant and place: that is a REAL car-to-car collision, which the
    // mandatory severity gate would otherwise silently drop.
    DriverInfo a = baseDriver(12);
    a.worldPos = {2000.0f, 0.0f, 2000.0f};
    DriverInfo b = baseDriver(13);
    b.worldPos = {2005.0f, 0.0f, 2002.0f};
    st.drivers.push_back(a);
    st.drivers.push_back(b);

    det.analyze(st);                     // grace frame: engine opens, nothing emitted

    st.gameTime = 720.0f;
    st.drivers[0].hasImpact = true;
    st.drivers[0].lastImpactET = 719.9;
    st.drivers[0].lastImpactMagnitude = 0.2;

    st.drivers[1].hasImpact = true;
    st.drivers[1].lastImpactET = 719.92;
    st.drivers[1].lastImpactMagnitude = 0.2;

    auto incs = det.analyze(st);
    // The cross-car correlation (ContactDetector) must promote it even though
    // neither per-car magnitude meets the standalone severity gate.
    bool accident = false;
    for (const auto& inc : incs)
        if (inc.type == IncidentType::ACCIDENT) accident = true;
    CHECK(accident);
}

// --- Direct IncidentClassifier tests (recent-impact window + priority) ---

static Incident rawEvent(int driverId, IncidentType type, float t, float mag) {
    Incident inc;
    inc.type = type;
    inc.driverId = driverId;
    inc.gameTime = t;
    inc.magnitude = mag;
    inc.active = true;
    return inc;
}

TEST_CASE("Classifier: MECHANICAL evidence alone never surfaces") {
    IncidentClassifier cl;
    GameState st;
    st.gameTime = 100.0f;
    DriverInfo d = baseDriver(9);
    d.speed = 120.0f;
    d.hasDetachedParts = true;               // real mechanical symptom
    st.drivers.push_back(d);

    // t=100: real impact event -> ACCIDENT.
    st.gameTime = 100.0f;
    auto out1 = cl.process({rawEvent(9, IncidentType::IMPACT, 99.9f, 1.5f)}, st);
    REQUIRE(out1.size() == 1);
    CHECK(out1[0].type == IncidentType::ACCIDENT);

    // t=104: mechanical evidence without a NEW impact is ignored (evidence only).
    st.gameTime = 104.0f;
    auto out2 = cl.process({rawEvent(9, IncidentType::MECHANICAL, 104.0f, 0.9f)}, st);
    CHECK(out2.empty());

    // t=116: same — MECHANICAL never becomes a public incident.
    st.gameTime = 116.0f;
    auto out3 = cl.process({rawEvent(9, IncidentType::MECHANICAL, 116.0f, 0.9f)}, st);
    CHECK(out3.empty());
}

TEST_CASE("Classifier: off-track + mechanical without impact produces NOTHING") {
    IncidentClassifier cl;
    GameState st;
    st.gameTime = 200.0f;
    DriverInfo d = baseDriver(3);
    d.speed = 90.0f;
    st.drivers.push_back(d);

    // A car that is off-track AND has a mechanical symptom, but NO impact:
    // both are internal evidence and never surface alone.
    auto out = cl.process({
        rawEvent(3, IncidentType::MECHANICAL, 200.0f, 0.6f),
        rawEvent(3, IncidentType::OFF_TRACK, 199.9f, 0.7f)
    }, st);
    CHECK(out.empty());
}

// --- Fixes for SPIN spam + ACCIDENT suppression ----------------------------

TEST_CASE("Classifier: ACCIDENT right after a SPIN is never suppressed (priority-aware cooldown)") {
    IncidentClassifier cl;
    GameState st;
    st.gameTime = 100.0f;
    DriverInfo d = baseDriver(7);
    d.speed = 120.0f;
    st.drivers.push_back(d);

    // t=100: a clean spin without crash evidence -> NOTHING.
    st.gameTime = 100.0f;
    auto out1 = cl.process({rawEvent(7, IncidentType::SPIN, 99.5f, 0.8f)}, st);
    CHECK(out1.empty());

    // t=102: still inside the 6s episode window the car hits the wall at speed.
    // Despite the recent spin evidence, the ACCIDENT MUST be emitted.
    st.gameTime = 102.0f;
    auto out2 = cl.process({rawEvent(7, IncidentType::IMPACT, 101.8f, 1.5f)}, st);
    bool accident = false;
    for (const auto& inc : out2)
        if (inc.type == IncidentType::ACCIDENT) accident = true;
    CHECK(accident);
}

TEST_CASE("Classifier: moderate spin corroborates a light impact into ACCIDENT") {
    IncidentClassifier cl;
    GameState st;
    st.gameTime = 100.0f;
    DriverInfo d = baseDriver(18);
    d.speed = 130.0f;
    st.drivers.push_back(d);

    auto out = cl.process({
        rawEvent(18, IncidentType::IMPACT, 99.9f, 0.2f),
        rawEvent(18, IncidentType::SPIN, 99.9f, 0.8f)
    }, st);

    REQUIRE(out.size() == 1);
    CHECK(out[0].type == IncidentType::ACCIDENT);
    CHECK(out[0].magnitude == doctest::Approx(0.8f));
    CHECK(find(out[0].modifiers.begin(), out[0].modifiers.end(),
               IncidentType::SPIN) != out[0].modifiers.end());
}

TEST_CASE("Classifier: light spin (oversteer/correction) is NOT a standalone SPIN") {
    IncidentClassifier cl;
    GameState st;
    st.gameTime = 100.0f;
    DriverInfo d = baseDriver(8);
    d.speed = 130.0f;
    st.drivers.push_back(d);

    // An oversteer wobble (magnitude 0.45) must never surface as an incident.
    auto out = cl.process({rawEvent(8, IncidentType::SPIN, 99.5f, 0.45f)}, st);
    CHECK(out.empty());
}

TEST_CASE("SpinDetector: a continuous spin emits ONCE until the car stops rotating") {
    SpinDetector det;
    GameState st;
    DriverInfo d;
    d.id = 1;
    d.speed = 130.0f;
    d.status = DriverStatus::RUNNING;
    CarHistory h;

    // Init frame.
    st.gameTime = 200.0f;
    d.yaw = 0.0f;
    d.localRot = {0.0f, 0.0f, 0.0f};
    det.detect(1, d, h, st);

    // Continuous spin over many frames: only ONE incident despite sustained yaw.
    int emits = 0;
    for (int f = 0; f < 30; ++f) {
        st.gameTime = 201.0f + f * 0.1f;
        d.yaw += 0.1f;
        d.localRot = {0.0f, 4.0f, 0.0f};
        if (det.detect(1, d, h, st).has_value()) ++emits;
    }
    CHECK(emits == 1);

    // The car stabilises, so the detector arms for a NEW spin episode.
    st.gameTime = 250.0f;
    d.localRot = {0.0f, 0.0f, 0.0f};
    det.detect(1, d, h, st); // re-arm (rotation stopped)

    // A second spin is then detected.
    st.gameTime = 251.0f;
    d.localRot = {0.0f, 4.0f, 0.0f};
    st.drivers.push_back(d);
    bool second = det.detect(1, d, h, st).has_value();
    CHECK(second);
}

// --- MechanicalDetector: do NOT confuse grid / safety car with a breakdown ---

TEST_CASE("MechanicalDetector: parked grid (COUNTDOWN) is never mechanical") {
    MechanicalDetector det;
    GameState st;
    st.racePhase = RacePhase::COUNTDOWN;   // pre-race grid
    st.gameTime = 1000.0f;
    DriverInfo d;
    d.id = 1;
    d.speed = 0.0f;
    d.status = DriverStatus::RUNNING;
    CarHistory h;

    // Parked on the grid for well over MechanicalSlowDuration seconds.
    for (int f = 0; f < 30; ++f) {
        st.gameTime = 60.0f + f * 1.0f;
        CHECK_FALSE(det.detect(1, d, h, st).has_value());
    }
}

TEST_CASE("MechanicalDetector: car that never reached racing speed is NOT mechanical") {
    MechanicalDetector det;
    GameState st;
    st.racePhase = RacePhase::MID_RACE;    // race already running (no COUNTDOWN escape)
    st.gameTime = 60.0f;
    DriverInfo d;
    d.id = 2;
    d.speed = 10.0f;                       // crawling, never exceeded racing speed
    d.status = DriverStatus::RUNNING;
    CarHistory h;

    for (int f = 0; f < 30; ++f) {
        st.gameTime = 60.0f + f * 1.0f;
        CHECK_FALSE(det.detect(2, d, h, st).has_value());
    }
}

TEST_CASE("MechanicalDetector: driving under full-course yellow is NOT mechanical") {
    MechanicalDetector det;
    GameState st;
    st.racePhase = RacePhase::MID_RACE;
    st.isFullCourseYellow = true;          // SC / caution: all cars slow on purpose
    st.gameTime = 60.0f;
    DriverInfo d;
    d.id = 3;
    d.status = DriverStatus::RUNNING;
    CarHistory h;

    // Was racing, then runs slow under the caution.
    d.speed = 150.0f;
    det.detect(3, d, h, st);
    d.speed = 20.0f;
    for (int f = 0; f < 30; ++f) {
        st.gameTime = 60.0f + f * 1.0f;
        CHECK_FALSE(det.detect(3, d, h, st).has_value());
    }
}

TEST_CASE("MechanicalDetector: real loss of performance AFTER racing speed is detected") {
    MechanicalDetector det;
    GameState st;
    st.racePhase = RacePhase::MID_RACE;
    st.gameTime = 100.0f;
    DriverInfo d;
    d.id = 4;
    d.status = DriverStatus::RUNNING;
    CarHistory h;

    // Car was racing at speed, then drops to a crawl for >5s: that IS a breakdown.
    d.speed = 150.0f;
    det.detect(4, d, h, st);             // arms hadRacingSpeed

    d.speed = 20.0f;
    bool found = false;
    for (int f = 0; f < 30; ++f) {
        st.gameTime = 101.0f + f * 1.0f;
        auto inc = det.detect(4, d, h, st);
        if (inc && inc->type == IncidentType::MECHANICAL) found = true;
    }
    CHECK(found);
}