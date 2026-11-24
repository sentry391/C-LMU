#include <doctest/doctest.h>
#include "core/SHMReader.h"
#include "core/lmu/SharedMemoryBackend.h"
#include "broadcast/IncidentDetector.h"
#include "broadcast/ImpactDetector.h"
#include "broadcast/SuddenStopDetector.h"
#include "broadcast/IncidentConfig.h"
#include <cstring>
#include <memory>
#include <string>

// SHMReader hardening tests (native shared-memory contract):
//   A. Same mCurrentET, different sources (SCORING then TELEMETRY) -> BOTH must
//      be processed (the old "mCurrentET == prevET_" global dedupe is gone).
//   B. Combined SCORING+TELEMETRY publish -> one coherent snapshot.
//   C. Same snapshot with no new update -> not reprocessed (event-flag gate).
//   D. Rollback of mCurrentET -> accumulated crash state wiped.
//   E. Slot re-occupied by a different driver -> per-slot state reset.
//   F. Green-flag phase gate still holds end-to-end through the reader.
//
// Note: SharedMemoryObjectOut is ~250 KB (104 * TelemInfoV01 + 104 *
// VehicleScoringInfoV01 + 64 KB results stream), so snapshots live on the heap
// to avoid exhausting the test thread's stack.

namespace {

// Heap-owned snapshot, pre-filled with the base state (one vehicle, phase 5,
// ET 100, no event flags = "no new publish").
struct SnapBox {
    std::unique_ptr<SharedMemoryObjectOut> p;
    SnapBox() : p(std::make_unique<SharedMemoryObjectOut>()) {
        auto& s = *p;
        s.scoring.scoringInfo.mNumVehicles = 1;
        s.scoring.scoringInfo.mCurrentET = 100.0;
        s.scoring.scoringInfo.mSessionTimeRemaining = 1200.0f;
        s.scoring.scoringInfo.mEndET = 3600.0;
        s.scoring.scoringInfo.mMaxLaps = 10;
        s.scoring.scoringInfo.mGamePhase = 5;
        s.scoring.scoringInfo.mSession = 10; // race
        s.scoring.scoringInfo.mYellowFlagState = 0;
        s.scoring.scoringInfo.mRaining = 0.0;
        s.scoring.scoringInfo.mAmbientTemp = 20.0;
        s.scoring.scoringInfo.mTrackTemp = 25.0;
        s.scoring.scoringInfo.mTrackName[0] = 'T';
    }
    SharedMemoryObjectOut* operator->() { return p.get(); }
    SharedMemoryObjectOut& operator*() { return *p; }
};

// Populates scoring + telemetry for driver `i` of the snapshot.
void putDriver(SharedMemoryObjectOut& s, int i, long id, const char* name, const char* veh,
               unsigned long long steam, double impactET, double impactMag,
               double elapsed = 100.0) {
    auto& vsi = s.scoring.vehScoringInfo[i];
    std::memset(&vsi, 0, sizeof(vsi));
    vsi.mID = id;
    std::strncpy(vsi.mDriverName, name, sizeof(vsi.mDriverName) - 1);
    std::strncpy(vsi.mVehicleName, veh, sizeof(vsi.mVehicleName) - 1);
    std::strncpy(vsi.mVehicleClass, "LMGT3", sizeof(vsi.mVehicleClass) - 1);
    vsi.mSteamID = steam;
    vsi.mPlace = 1;
    vsi.mTotalLaps = 2;
    vsi.mFinishStatus = 0;
    vsi.mControl = 1;
    vsi.mInPits = 0;
    vsi.mNumPitstops = 0;
    vsi.mUnderYellow = 0;
    vsi.mInGarageStall = 0;
    vsi.mPitState = 0;
    vsi.mLapDist = 1000.0;
    vsi.mSector = 1;
    vsi.mTimeBehindLeader = 0.0;
    vsi.mTimeBehindNext = 0.0;
    vsi.mLocalVel.x = 30.0; // ~108 km/h racing speed
    vsi.mFuelFraction = 0xFF;

    auto& tel = s.telemetry.telemInfo[i];
    std::memset(&tel, 0, sizeof(tel));
    tel.mID = id;
    tel.mElapsedTime = elapsed;
    tel.mFuel = 50.0;
    tel.mFuelCapacity = 90.0;
    tel.mEngineRPM = 3000.0;
    tel.mGear = 3;
    tel.mUnfilteredThrottle = 0.8;
    tel.mUnfilteredBrake = 0.0;
    tel.mFilteredSteering = 0.0;
    tel.mLocalRot.x = 0.0; tel.mLocalRot.y = 0.0; tel.mLocalRot.z = 0.0;
    tel.mLocalAccel.x = 0.0; tel.mLocalAccel.y = 0.0; tel.mLocalAccel.z = 0.0;
    tel.mLocalVel.x = 30.0;
    tel.mLocalRotAccel.x = 0.0; tel.mLocalRotAccel.y = 0.0; tel.mLocalRotAccel.z = 0.0;
    tel.mOri[0].x = 1.0; tel.mOri[0].z = 0.0;
    tel.mOri[2].x = 0.0; tel.mOri[2].z = 1.0;
    tel.mPos.x = 1000.0; tel.mPos.y = 0.0; tel.mPos.z = 1000.0;
    tel.mLastImpactET = impactET;
    tel.mLastImpactMagnitude = impactMag;
    tel.mLastImpactPos.x = 0.0; tel.mLastImpactPos.y = 0.0; tel.mLastImpactPos.z = 0.0;
    tel.mDetached = 0;
    tel.mSpeedLimiterActive = 0;
    for (int k = 0; k < 8; ++k) tel.mDentSeverity[k] = 0;
    for (int w = 0; w < 4; ++w) {
        tel.mWheel[w].mSurfaceType = 0; // DRY
        tel.mWheel[w].mFlat = 0;
        tel.mWheel[w].mDetached = 0;
        tel.mWheel[w].mRotation = 0.0;
        tel.mWheel[w].mBrakePressure = 0.0;
    }
}

} // namespace

// ---------------------------------------------------------------- A - same ET
TEST_CASE("SHMReader - same mCurrentET, SCORING then TELEMETRY: both processed") {
    SHMReader r;

    // Publish 1: scoring-only, ET = 100.
    SnapBox s1;
    s1->generic.events[SME_UPDATE_SCORING] = SME_UPDATE_SCORING;
    putDriver(*s1, 0, 1, "Alice", "Car A", 111, 0.0, 0.0);
    s1->telemetry.activeVehicles = 1;
    auto g1 = r.processSnapshot(*s1);
    REQUIRE(g1.has_value());
    CHECK(g1->gamePhase == 5);
    REQUIRE(g1->drivers.size() == 1);
    CHECK(g1->drivers[0].id == 1);
    CHECK_FALSE(g1->drivers[0].hasImpact);

    // Publish 2: telemetry-only, SAME mCurrentET = 100. The old ET-based global
    // dedupe would have dropped this; the event-flag gate must keep it.
    SnapBox s2;
    s2->generic.events[SME_UPDATE_TELEMETRY] = SME_UPDATE_TELEMETRY;
    putDriver(*s2, 0, 1, "Alice", "Car A", 111, 100.0, 0.6);
    s2->telemetry.activeVehicles = 1;
    auto g2 = r.processSnapshot(*s2);
    REQUIRE(g2.has_value()); // <-- the fix
    REQUIRE(g2->drivers.size() == 1);
    CHECK(g2->drivers[0].hasImpact); // fresh telemetry surfaced
    CHECK(g2->drivers[0].lastImpactET == doctest::Approx(100.0));
    CHECK(g2->gamePhase == 5); // scoring section coherent as well
}

TEST_CASE("SHMReader - same mCurrentET, TELEMETRY then SCORING: both processed") {
    SHMReader r;

    SnapBox t;
    t->generic.events[SME_UPDATE_TELEMETRY] = SME_UPDATE_TELEMETRY;
    putDriver(*t, 0, 1, "Alice", "Car A", 111, 100.0, 0.6);
    t->telemetry.activeVehicles = 1;
    auto g1 = r.processSnapshot(*t);
    REQUIRE(g1.has_value());
    CHECK(g1->drivers[0].hasImpact);

    SnapBox s;
    s->generic.events[SME_UPDATE_SCORING] = SME_UPDATE_SCORING;
    putDriver(*s, 0, 1, "Alice", "Car A", 111, 0.0, 0.0);
    s->telemetry.activeVehicles = 1;
    s->scoring.scoringInfo.mSessionTimeRemaining = 777.0f;
    auto g2 = r.processSnapshot(*s);
    REQUIRE(g2.has_value()); // <-- same ET, new scoring source, must be processed
    CHECK(g2->sessionTimeRemaining == doctest::Approx(777.0f));
}

// ------------------------------------------------------------ B - combined
TEST_CASE("SHMReader - combined SCORING+TELEMETRY publish is one coherent snapshot") {
    SHMReader r;
    SnapBox snap;
    snap->generic.events[SME_UPDATE_SCORING] = SME_UPDATE_SCORING;
    snap->generic.events[SME_UPDATE_TELEMETRY] = SME_UPDATE_TELEMETRY;
    putDriver(*snap, 0, 1, "Alice", "Car A", 111, 100.0, 0.9);
    snap->telemetry.activeVehicles = 1;
    auto g = r.processSnapshot(*snap);
    REQUIRE(g.has_value());
    REQUIRE(g->drivers.size() == 1);
    CHECK(g->gamePhase == 5);              // scoring half fresh
    CHECK(g->drivers[0].hasImpact);        // telemetry half fresh
    CHECK(g->drivers[0].damageAccumulatedImpact == doctest::Approx(0.9));
}

// ------------------------------------------------------------ C - repeated
TEST_CASE("SHMReader - identical snapshot with no new update is not reprocessed") {
    SHMReader r;

    SnapBox s1;
    s1->generic.events[SME_UPDATE_SCORING] = SME_UPDATE_SCORING;
    putDriver(*s1, 0, 1, "Alice", "Car A", 111, 0.0, 0.0);
    s1->telemetry.activeVehicles = 1;
    REQUIRE(r.processSnapshot(*s1).has_value());

    // Same snapshot, no event flags (nothing new published) -> skipped.
    SnapBox s2;
    putDriver(*s2, 0, 1, "Alice", "Car A", 111, 0.0, 0.0);
    s2->telemetry.activeVehicles = 1;
    CHECK_FALSE(r.processSnapshot(*s2).has_value());

    // A genuinely new SCORING publish (even with the same mCurrentET) is
    // processed again and its content is reflected.
    SnapBox s3;
    s3->generic.events[SME_UPDATE_SCORING] = SME_UPDATE_SCORING;
    putDriver(*s3, 0, 1, "Alice", "Car A", 111, 0.0, 0.0);
    s3->telemetry.activeVehicles = 1;
    s3->scoring.scoringInfo.mSessionTimeRemaining = 900.0f;
    auto g3 = r.processSnapshot(*s3);
    REQUIRE(g3.has_value());
    CHECK(g3->sessionTimeRemaining == doctest::Approx(900.0f));
}

// ------------------------------------------------------------ D - rollback
TEST_CASE("SHMReader - rollback of mCurrentET resets accumulated crash state") {
    SHMReader r;

    SnapBox s1; // ET 100
    s1->generic.events[SME_UPDATE_TELEMETRY] = SME_UPDATE_TELEMETRY;
    putDriver(*s1, 0, 1, "Alice", "Car A", 111, 100.0, 0.5);
    s1->telemetry.activeVehicles = 1;
    auto g1 = r.processSnapshot(*s1);
    REQUIRE(g1.has_value());
    CHECK(g1->drivers[0].damageAccumulatedImpact == doctest::Approx(0.5));

    SnapBox s2; // ET 101
    s2->scoring.scoringInfo.mCurrentET = 101.0;
    s2->generic.events[SME_UPDATE_TELEMETRY] = SME_UPDATE_TELEMETRY;
    putDriver(*s2, 0, 1, "Alice", "Car A", 111, 100.6, 0.4);
    s2->telemetry.activeVehicles = 1;
    auto g2 = r.processSnapshot(*s2);
    REQUIRE(g2.has_value());
    CHECK(g2->drivers[0].damageAccumulatedImpact == doctest::Approx(0.9)); // 0.5 + 0.4

    // New session: clock rolls back below the previous ET.
    SnapBox s3; // ET 50 < prevET_
    s3->scoring.scoringInfo.mCurrentET = 50.0;
    s3->generic.events[SME_UPDATE_TELEMETRY] = SME_UPDATE_TELEMETRY;
    putDriver(*s3, 0, 1, "Alice", "Car A", 111, 50.0, 0.6);
    s3->telemetry.activeVehicles = 1;
    auto g3 = r.processSnapshot(*s3);
    REQUIRE(g3.has_value());
    CHECK(g3->drivers[0].damageAccumulatedImpact == doctest::Approx(0.6)); // fresh, not 1.5
}

// ----------------------------------------------------- E - slot re-occupation
TEST_CASE("SHMReader - slot re-occupied by another driver resets per-slot state") {
    SHMReader r;

    SnapBox s1; // ET 100
    s1->generic.events[SME_UPDATE_TELEMETRY] = SME_UPDATE_TELEMETRY;
    putDriver(*s1, 0, 7, "Alice", "Car A", 111, 100.0, 0.5);
    s1->telemetry.activeVehicles = 1;
    auto g1 = r.processSnapshot(*s1);
    REQUIRE(g1.has_value());
    CHECK(g1->drivers[0].damageAccumulatedImpact == doctest::Approx(0.5));

    // Slot 7 now holds a different driver (different SteamID). The old
    // accumulated damage must NOT be inherited by the new occupant.
    SnapBox s2; // ET 105
    s2->scoring.scoringInfo.mCurrentET = 105.0;
    s2->generic.events[SME_UPDATE_TELEMETRY] = SME_UPDATE_TELEMETRY;
    putDriver(*s2, 0, 7, "Bob", "Car A", 222, 104.5, 0.7);
    s2->telemetry.activeVehicles = 1;
    auto g2 = r.processSnapshot(*s2);
    REQUIRE(g2.has_value());
    REQUIRE(g2->drivers.size() == 1);
    CHECK(g2->drivers[0].id == 7);
    CHECK(g2->drivers[0].damageAccumulatedImpact == doctest::Approx(0.7)); // not 1.2
}

TEST_CASE("SHMReader - offline slot (SteamID 0) resets via driver-name fingerprint") {
    SHMReader r;

    SnapBox s1;
    s1->generic.events[SME_UPDATE_TELEMETRY] = SME_UPDATE_TELEMETRY;
    putDriver(*s1, 0, 3, "Alice", "Car A", 0, 100.0, 0.5);
    s1->telemetry.activeVehicles = 1;
    auto g1 = r.processSnapshot(*s1);
    REQUIRE(g1.has_value());
    CHECK(g1->drivers[0].damageAccumulatedImpact == doctest::Approx(0.5));

    // Same slot, still SteamID 0, but the driver name changed (AI swap).
    SnapBox s2;
    s2->scoring.scoringInfo.mCurrentET = 105.0;
    s2->generic.events[SME_UPDATE_TELEMETRY] = SME_UPDATE_TELEMETRY;
    putDriver(*s2, 0, 3, "Bob", "Car A", 0, 104.5, 0.7);
    s2->telemetry.activeVehicles = 1;
    auto g2 = r.processSnapshot(*s2);
    REQUIRE(g2.has_value());
    CHECK(g2->drivers[0].damageAccumulatedImpact == doctest::Approx(0.7)); // not 1.2
}

// ------------------------------------------------- E2 - detector-state reset
TEST_CASE("SHMReader - slot re-occupation also clears detector/classifier state") {
    SHMReader r;
    IncidentDetector det;
    det.addDetector(std::make_unique<ImpactDetector>());

    auto feed = [&](double et, double impactEt, unsigned long long steam) {
        SnapBox snap;
        snap->scoring.scoringInfo.mCurrentET = et;
        snap->generic.events[SME_UPDATE_TELEMETRY] = SME_UPDATE_TELEMETRY;
        putDriver(*snap, 0, 7, "X", "Car A", steam, impactEt, 1.5, et);
        snap->telemetry.activeVehicles = 1;
        auto st = r.processSnapshot(*snap);
        REQUIRE(st.has_value());
        return det.analyze(*st);
    };

    // Frame 1: first green frame (grace, references only) for driver Alice (slot 7).
    CHECK(feed(20.0, 19.5, 111).empty());

    // Frame 2: Alice's impact -> ACCIDENT emitted, episode cooldown armed for slot 7.
    auto incs = feed(30.0, 29.5, 111);
    bool aliceAccident = false;
    for (const auto& inc : incs)
        if (inc.type == IncidentType::ACCIDENT && inc.driverId == 7) aliceAccident = true;
    REQUIRE(aliceAccident);

    // Frame 3 (1 s later): slot 7 now holds Bob (SteamID 222) with a fresh
    // impact. WITHOUT the reset this would be swallowed by Alice's episode
    // cooldown (1 s < 6 s) and her recent-impact window; the reader's
    // slotResets signal must clear that state so Bob is reported.
    auto incs2 = feed(31.0, 30.5, 222);
    bool bobAccident = false;
    for (const auto& inc : incs2)
        if (inc.type == IncidentType::ACCIDENT && inc.driverId == 7) bobAccident = true;
    CHECK(bobAccident);
}

// ----------------------------------------------------- F - green-flag phase
TEST_CASE("SHMReader - phase gate end-to-end (4/5/6/7)") {
    SHMReader r;
    IncidentDetector det;
    det.addDetector(std::make_unique<ImpactDetector>());
    det.addDetector(std::make_unique<SuddenStopDetector>());

    auto feed = [&](int phase, double et, double impactEt) -> std::vector<Incident> {
        SnapBox snap;
        snap->scoring.scoringInfo.mGamePhase = phase;
        snap->scoring.scoringInfo.mCurrentET = et;
        snap->generic.events[SME_UPDATE_TELEMETRY] = SME_UPDATE_TELEMETRY;
        putDriver(*snap, 0, 1, "Alice", "Car A", 111, impactEt, 1.5, et);
        snap->telemetry.activeVehicles = 1;
        auto st = r.processSnapshot(*snap);
        REQUIRE(st.has_value());
        return det.analyze(*st);
    };

    // Phase 4 (pre-session/countdown): detection OFF.
    CHECK(feed(4, 10.0, 9.5).empty());

    // First green frame is the grace frame (references only).
    CHECK(feed(5, 20.0, 19.5).empty());

    // Second green frame with a fresh impact: ACCIDENT is detected.
    auto incs = feed(5, 30.0, 29.5);
    bool accident = false;
    for (const auto& inc : incs)
        if (inc.type == IncidentType::ACCIDENT) accident = true;
    CHECK(accident);

    // Phase 6 (FCY/SC): detection OFF.
    CHECK(feed(6, 40.0, 39.5).empty());

    // Phase 7 (stopped): detection OFF.
    CHECK(feed(7, 50.0, 49.5).empty());
}

#if defined(LMU_SHARED_MEMORY_HOLD_EVENT) && defined(LMU_SHARED_MEMORY_DATA_EVENT)
TEST_CASE("SHMReader - current SDK event queue accepts updates in arbitrary positions") {
    SHMReader reader;
    SnapBox snap;
    snap->generic.events[0] = SME_UPDATE_SCORING;
    putDriver(*snap, 0, 1, "Alice", "Car A", 111, 0.0, 0.0);
    snap->telemetry.activeVehicles = 1;
    CHECK(reader.processSnapshot(*snap).has_value());
}
#endif

TEST_CASE("SHMReader locked polling rejects unchanged records but detects telemetry at the same ET") {
    SnapBox before;
    putDriver(*before, 0, 1, "Alice", "Car A", 111, 0.0, 0.0);
    before->telemetry.activeVehicles = 1;
    SnapBox after;
    *after = *before;
    CHECK_FALSE(SHMReader::hasChangedSnapshot(*before, *after));
    after->telemetry.telemInfo[0].mElapsedTime += 0.01;
    CHECK(SHMReader::hasChangedSnapshot(*before, *after));
    *after = *before;
    after->telemetry.telemInfo[0].mLastImpactET = 100.0;
    after->telemetry.telemInfo[0].mLastImpactMagnitude = 0.6;
    CHECK(SHMReader::hasChangedSnapshot(*before, *after));
    *after = *before;
    after->scoring.scoringInfo.mCurrentET += 0.1;
    CHECK(SHMReader::hasChangedSnapshot(*before, *after));
    after->telemetry.activeVehicles = 105;
    CHECK_FALSE(SHMReader::hasChangedSnapshot(*before, *after));
    *after = *before;
    after->scoring.scoringInfo.mNumVehicles = -1;
    CHECK_FALSE(SHMReader::hasChangedSnapshot(*before, *after));
}
