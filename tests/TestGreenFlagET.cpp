#include <doctest/doctest.h>
#include "core/SHMReader.h"
#include "core/lmu/SharedMemoryBackend.h"
#include "broadcast/IncidentDetector.h"
#include "broadcast/ImpactDetector.h"
#include "broadcast/IncidentConfig.h"
#include <cstring>
#include <memory>
#include <string>
#include <vector>

// Green-flag ET gate tests (spec "FASE SIGUIENTE" 1-7):
//   greenFlagET = session ET of the FIRST observed mGamePhase == 5 snapshot.
//   Every SDK impact with mLastImpactET BEFORE greenFlagET is pre-green
//   (formation lap / latched from before we started reading) and must never
//   surface as an incident; impacts at/after it are eligible.
//
//   TEST 1: pre-green impact -> 0 accidents.
//   TEST 2: impact right after green (impactET >= greenFlagET) -> detected.
//   TEST 3: latched pre-green discovered only after green -> 0 accidents.
//   TEST 4: several latched pre-green impacts -> 0 accidents.
//   TEST 5: pre-green latch + real post-green impact -> only the real one.
//   TEST 6: slot disappears/reappears with an old latched ET -> no accident.
//   TEST 7: slot reappears and then receives a NEW ET -> detected.
//
// Note: SharedMemoryObjectOut is ~250 KB, so snapshots live on the heap.

namespace {

struct SlotSpec {
    long id = 0;
    const char* name = "Alice";
    const char* veh = "Car A";
    unsigned long long steam = 111;
    double impactET = 0.0;
    double impactMag = 0.0;
    bool present = true;
};

struct FrameSpec {
    int phase = 5;
    double et = 0.0;
    std::vector<SlotSpec> slots;
};

// Heap-owned snapshot, pre-filled with the base race state.
struct SnapBox {
    std::unique_ptr<SharedMemoryObjectOut> p;
    SnapBox() : p(std::make_unique<SharedMemoryObjectOut>()) {
        auto& s = *p;
        s.scoring.scoringInfo.mNumVehicles = 1;
        s.scoring.scoringInfo.mCurrentET = 0.0;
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

void putSlot(SharedMemoryObjectOut& s, int i, const SlotSpec& sp) {
    auto& vsi = s.scoring.vehScoringInfo[i];
    std::memset(&vsi, 0, sizeof(vsi));
    vsi.mID = sp.id;
    std::strncpy(vsi.mDriverName, sp.name, sizeof(vsi.mDriverName) - 1);
    std::strncpy(vsi.mVehicleName, sp.veh, sizeof(vsi.mVehicleName) - 1);
    std::strncpy(vsi.mVehicleClass, "LMGT3", sizeof(vsi.mVehicleClass) - 1);
    vsi.mSteamID = sp.steam;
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
    vsi.mLocalVel.x = 30.0;
    vsi.mFuelFraction = 0xFF;

    auto& tel = s.telemetry.telemInfo[i];
    std::memset(&tel, 0, sizeof(tel));
    tel.mID = sp.id;
    tel.mElapsedTime = s.scoring.scoringInfo.mCurrentET;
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
    tel.mOri[0].x = 1.0; tel.mOri[0].z = 0.0;
    tel.mOri[2].x = 0.0; tel.mOri[2].z = 1.0;
    tel.mPos.x = 1000.0; tel.mPos.y = 0.0; tel.mPos.z = 1000.0;
    tel.mLastImpactET = sp.impactET;
    tel.mLastImpactMagnitude = sp.impactMag;
    tel.mLastImpactPos.x = 0.0; tel.mLastImpactPos.y = 0.0; tel.mLastImpactPos.z = 0.0;
    tel.mDetached = 0;
    tel.mSpeedLimiterActive = 0;
    for (int k = 0; k < 8; ++k) tel.mDentSeverity[k] = 0;
    for (int w = 0; w < 4; ++w) {
        tel.mWheel[w].mSurfaceType = 0;
        tel.mWheel[w].mFlat = 0;
        tel.mWheel[w].mDetached = 0;
        tel.mWheel[w].mRotation = 0.0;
        tel.mWheel[w].mBrakePressure = 0.0;
    }
}

// Builds the frame, feeds it through the reader, runs the detector pipeline.
std::vector<Incident> feed(SHMReader& r, IncidentDetector& det, const FrameSpec& f) {
    SnapBox snap;
    snap->generic.events[SME_UPDATE_TELEMETRY] = SME_UPDATE_TELEMETRY;
    snap->scoring.scoringInfo.mGamePhase = f.phase;
    snap->scoring.scoringInfo.mCurrentET = f.et;
    int n = (int)f.slots.size();
    snap->scoring.scoringInfo.mNumVehicles = n;
    snap->telemetry.activeVehicles = n;
    for (int i = 0; i < n; ++i) putSlot(*snap, i, f.slots[i]);
    auto st = r.processSnapshot(*snap);
    REQUIRE(st.has_value());
    return det.analyze(*st);
}

bool hasAccident(const std::vector<Incident>& incs, long driverId) {
    for (const auto& inc : incs)
        if (inc.type == IncidentType::ACCIDENT && inc.driverId == driverId) return true;
    return false;
}

} // namespace

// TEST 1: a pre-green impact (impactET < greenFlagET) never produces an accident.
TEST_CASE("GreenFlagET - pre-green impact produces zero accidents") {
    SHMReader r;
    IncidentDetector det;
    det.addDetector(std::make_unique<ImpactDetector>());

    // First observed frame is green at ET 1000 (greenFlagET = 1000.0). The SDK
    // reports a latched impact from the formation lap (ET 999.5 < 1000).
    CHECK(feed(r, det, {5, 1000.0, {{1, "Alice", "Car A", 111, 999.5, 2.0}}}).empty());
    // Still latched on subsequent frames: must stay silent.
    CHECK(feed(r, det, {5, 1000.5, {{1, "Alice", "Car A", 111, 999.5, 2.0}}}).empty());
    CHECK(feed(r, det, {5, 1001.0, {{1, "Alice", "Car A", 111, 999.5, 2.0}}}).empty());
    // A FRESH pre-green ET (never repeated) must also be gated away: this
    // isolates the green-flag gate from the hysteresis (which only blocks
    // repeats of the SAME ET) — see L45.
    CHECK(feed(r, det, {5, 1001.4, {{1, "Alice", "Car A", 111, 999.7, 2.0}}}).empty());
}

// TEST 2: an impact immediately after green (impactET >= greenFlagET) is detected.
TEST_CASE("GreenFlagET - impact right after green is detected") {
    SHMReader r;
    IncidentDetector det;
    det.addDetector(std::make_unique<ImpactDetector>());

    // Green flag observed at ET 1000 -> greenFlagET = 1000.0.
    CHECK(feed(r, det, {5, 1000.0, {{1, "Alice", "Car A", 111, 0.0, 0.0}}}).empty());

    // Impact at 1000.001 (>= 1000): valid, must produce an ACCIDENT.
    auto incs = feed(r, det, {5, 1000.5, {{1, "Alice", "Car A", 111, 1000.001, 2.0}}});
    REQUIRE(hasAccident(incs, 1));
}

// TEST 3: a latched pre-green impact discovered only after green -> 0 accidents.
TEST_CASE("GreenFlagET - latched pre-green discovered post-green is ignored") {
    SHMReader r;
    IncidentDetector det;
    det.addDetector(std::make_unique<ImpactDetector>());

    // Mid-session connect: first green frame at ET 1000, the slot already
    // carries a latched formation-lap impact (ET 950).
    CHECK(feed(r, det, {5, 1000.0, {{1, "Alice", "Car A", 111, 950.0, 3.0}}}).empty());
    CHECK(feed(r, det, {5, 1000.4, {{1, "Alice", "Car A", 111, 950.0, 3.0}}}).empty());
    CHECK(feed(r, det, {5, 1000.8, {{1, "Alice", "Car A", 111, 950.0, 3.0}}}).empty());
}

// TEST 4: several latched pre-green impacts -> 0 accidents.
TEST_CASE("GreenFlagET - several latched pre-green impacts produce nothing") {
    SHMReader r;
    IncidentDetector det;
    det.addDetector(std::make_unique<ImpactDetector>());

    CHECK(feed(r, det, {5, 1000.0, {
        {1, "Alice", "Car A", 111, 940.0, 2.5},
        {2, "Bob",   "Car B", 222, 950.0, 2.5},
        {3, "Carla", "Car C", 333, 960.0, 2.5},
    }}).empty());
    CHECK(feed(r, det, {5, 1000.4, {
        {1, "Alice", "Car A", 111, 940.0, 2.5},
        {2, "Bob",   "Car B", 222, 950.0, 2.5},
        {3, "Carla", "Car C", 333, 960.0, 2.5},
    }}).empty());
}

// TEST 5: a pre-green latch plus a real post-green impact -> only the real one.
TEST_CASE("GreenFlagET - pre-green latch plus real impact reports only the real one") {
    SHMReader r;
    IncidentDetector det;
    det.addDetector(std::make_unique<ImpactDetector>());

    // Green at ET 1000; Alice carries a latched pre-green impact (ET 980).
    CHECK(feed(r, det, {5, 1000.0, {{1, "Alice", "Car A", 111, 980.0, 3.0}}}).empty());

    // Later: Alice still latched pre-green; Bob has a real post-green impact.
    auto incs = feed(r, det, {5, 1001.0, {
        {1, "Alice", "Car A", 111, 980.0, 3.0},
        {2, "Bob",   "Car B", 222, 1000.5, 2.0},
    }});
    CHECK_FALSE(hasAccident(incs, 1)); // Alice: pre-green latch, ignored
    REQUIRE(hasAccident(incs, 2));     // Bob: valid post-green impact
}

// TEST 6: a slot that disappears and reappears with the same old latched ET
// produces NO accident (same identity, and after an identity change).
TEST_CASE("GreenFlagET - slot reappearing with old latched ET produces no accident") {
    SHMReader r;
    IncidentDetector det;
    det.addDetector(std::make_unique<ImpactDetector>());

    // Green at ET 1000; slot 7 (Alice) has a valid post-green impact (ET 1000.2).
    CHECK(feed(r, det, {5, 1000.0, {{7, "Alice", "Car A", 111, 1000.2, 2.0}}}).empty());

    // Slot 7 disappears from the field.
    CHECK(feed(r, det, {5, 1000.4, {}}).empty());

    // Reappears with the SAME identity, still reporting the old latched ET.
    CHECK(feed(r, det, {5, 1000.6, {{7, "Alice", "Car A", 111, 1000.2, 2.0}}}).empty());

    // Reappears with a DIFFERENT identity (Bob), still the old latched ET.
    CHECK(feed(r, det, {5, 1000.8, {{7, "Bob", "Car A", 222, 1000.2, 2.0}}}).empty());
}

// TEST 7: the reappearing slot must be detected once it receives a NEW ET.
TEST_CASE("GreenFlagET - slot reappears and new impact ET is detected") {
    SHMReader r;
    IncidentDetector det;
    det.addDetector(std::make_unique<ImpactDetector>());

    // Green at ET 1000; slot 7 (Alice) valid impact ET 1000.2, then slot leaves.
    CHECK(feed(r, det, {5, 1000.0, {{7, "Alice", "Car A", 111, 1000.2, 2.0}}}).empty());
    CHECK(feed(r, det, {5, 1000.4, {}}).empty());

    // Slot reappears (Bob, identity change) still carrying the OLD latched ET:
    // no accident for the stale latch.
    CHECK(feed(r, det, {5, 1000.6, {{7, "Bob", "Car A", 222, 1000.2, 2.0}}}).empty());

    // Bob's own NEW impact arrives -> detected.
    auto incs = feed(r, det, {5, 1001.0, {{7, "Bob", "Car A", 222, 1000.8, 2.0}}});
    REQUIRE(hasAccident(incs, 7));
}