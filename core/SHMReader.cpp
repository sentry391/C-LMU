#include "SHMReader.h"
#include "core/Standings.h"
#include "core/Utils.h"
#include "broadcast/IncidentConfig.h"
#include "core/lmu/SharedMemoryBackend.h"
#include <windows.h>
#include <iostream>
#include <cstring>
#include <cstdio>
#include <algorithm>
#include <cmath>

static constexpr int MAX_VEHICLES = 104;

static bool hasScoringOrTelemetryUpdate(const SharedMemoryObjectOut& snapshot) {
#if defined(LMU_SHARED_MEMORY_HOLD_EVENT) && defined(LMU_SHARED_MEMORY_DATA_EVENT)
    // Current SDK: events is a queue of enum values, not an indexed flag array.
    for (const auto event : snapshot.generic.events) {
        if (event == SME_UPDATE_SCORING || event == SME_UPDATE_TELEMETRY) return true;
    }
    return false;
#else
    const auto& events = snapshot.generic.events;
    return events[SME_UPDATE_SCORING] != 0 || events[SME_UPDATE_TELEMETRY] != 0;
#endif
}

// Atomic-ish loads for the degraded (lock-free) path: mCurrentET is an
// 8-byte double and mNumVehicles a 4-byte long written by the sim. Reading
// them through Interlocked* means a torn value flags as "changed" so the
// caller can detect a mid-copy publish instead of trusting a torn snapshot.
static double loadETGuard(const SharedMemoryObjectOut& src) {
    LONG64 bits = InterlockedCompareExchange64(
        reinterpret_cast<volatile LONG64*>(
            const_cast<double*>(&src.scoring.scoringInfo.mCurrentET)),
        0, 0);
    double d;
    std::memcpy(&d, &bits, sizeof(d));
    return d;
}

static long loadCountGuard(const SharedMemoryObjectOut& src) {
    return static_cast<long>(InterlockedCompareExchange(
        reinterpret_cast<volatile LONG*>(
            const_cast<long*>(&src.scoring.scoringInfo.mNumVehicles)),
        0, 0));
}

static const char* sessionName(int session) {
    if (session >= 10 && session <= 13) return "Race";
    if (session >= 5 && session <= 8) return "Qualifying";
    if (session >= 1 && session <= 4) return "Practice";
    if (session == 9) return "Warmup";
    if (session == 0) return "Test Day";
    return "Unknown";
}

SHMReader::SHMReader(const std::string& mapName) : mapName_(mapName) {
    copied_ = std::make_unique<SharedMemoryObjectOut>();
}

SHMReader::~SHMReader() { disconnect(); }

void SHMReader::copySnapshotUnconditional(SharedMemoryObjectOut& dst,
                                          const SharedMemoryObjectOut& src) {
    // Full copy of the sections we consume, taken while the native
    // SharedMemoryLock is held. Unlike CopySharedMemoryObj (which only copies a
    // section when its SME_UPDATE_* flag is set) this is unconditional: the
    // flags are used purely as the "is this publish new?" marker, never as a
    // filter for the data, so every section always reflects the latest coherent
    // publish even if a flag was already consumed/cleared in between.
    dst.generic = src.generic;

    dst.scoring.scoringInfo = src.scoring.scoringInfo;
    const long numVeh = src.scoring.scoringInfo.mNumVehicles;
    // Copy up to MAX_VEHICLES entries (never the whole unbounded array) but
    // still copy SOMETHING when the publisher reports more than the cap, so a
    // valid large field can never leave the destination array stale (M3).
    if (numVeh > 0) {
        const size_t copyCount = (std::min)(static_cast<size_t>(numVeh),
                                            static_cast<size_t>(MAX_VEHICLES));
        memcpy(dst.scoring.vehScoringInfo, src.scoring.vehScoringInfo,
               copyCount * sizeof(VehicleScoringInfoV01));
    }
    size_t streamSize = src.scoring.scoringStreamSize;
    if (streamSize > sizeof(dst.scoring.scoringStream) - 1)
        streamSize = sizeof(dst.scoring.scoringStream) - 1;
    if (streamSize > 0)
        memcpy(dst.scoring.scoringStream, src.scoring.scoringStream, streamSize);
    dst.scoring.scoringStreamSize = streamSize;
    dst.scoring.scoringStream[streamSize] = '\0';
    // Re-point the pointer members into OUR copy (they would otherwise point
    // into the mapped source).
    dst.scoring.scoringInfo.mVehicle = &dst.scoring.vehScoringInfo[0];
    dst.scoring.scoringInfo.mResultsStream = &dst.scoring.scoringStream[0];

    dst.telemetry = src.telemetry;
}

bool SHMReader::connect() {
    // Re-connect can be requested on an already-open reader: release any
    // handles/views/lock from a previous connect first, otherwise the new
    // mapping silently replaces and leaks the old ones (M1).
    disconnect();
    connectionError_.clear();
    // Open LMU_Data with write access first: consuming the SME_UPDATE_* event
    // flags (clearing them) requires a writable mapping. If write access is not
    // available we fall back to read-only degraded mode.
#if defined(LMU_SHARED_MEMORY_HOLD_EVENT) && defined(LMU_SHARED_MEMORY_DATA_EVENT)
    // Current SDK publishes an event queue; consumers must not clear its entries.
    HANDLE hRaw = OpenFileMappingA(FILE_MAP_READ, FALSE, mapName_.c_str());
    const bool writable = false;
    if (!hRaw) {
        std::string prefixed = "Local\\" + mapName_;
        hRaw = OpenFileMappingA(FILE_MAP_READ, FALSE, prefixed.c_str());
    }
#else
    HANDLE hRaw = OpenFileMappingA(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, mapName_.c_str());
    if (!hRaw) {
        std::string prefixed = "Local\\" + mapName_;
        hRaw = OpenFileMappingA(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, prefixed.c_str());
    }
    bool writable = (hRaw != nullptr);
    if (!hRaw) {
        hRaw = OpenFileMappingA(FILE_MAP_READ, FALSE, mapName_.c_str());
        if (!hRaw) {
            std::string prefixed = "Local\\" + mapName_;
            hRaw = OpenFileMappingA(FILE_MAP_READ, FALSE, prefixed.c_str());
        }
    }
#endif
    if (!hRaw) {
        connectionError_ = "OpenFileMapping failed: " + std::to_string(GetLastError());
        std::cerr << "[SHMReader] " << connectionError_ << "\n";
        return false;
    }
    hMapFile_ = hRaw;

    void* view = MapViewOfFile(hRaw, FILE_MAP_READ | (writable ? FILE_MAP_WRITE : 0), 0, 0,
                               sizeof(SharedMemoryLayout));
    if (!view) {
        connectionError_ = "MapViewOfFile failed: " + std::to_string(GetLastError());
        std::cerr << "[SHMReader] " << connectionError_ << "\n";
        CloseHandle(hRaw);
        hMapFile_ = nullptr;
        return false;
    }
    layout_ = static_cast<SharedMemoryLayout*>(view);
    mapWritable_ = writable;

    // Native synchronization objects (LMU_Data_Event + LMU_SharedMemoryLockData)
    // are only used when they actually exist AND the mapping is writable so we
    // can consume the event flags; otherwise we degrade to direct reads.
#if defined(LMU_SHARED_MEMORY_HOLD_EVENT) && defined(LMU_SHARED_MEMORY_DATA_EVENT)
    // The SDK's event sequence is intended for a continuously waiting reader.
    // A sporadic UI-thread poll can miss it. Read under the same native lock
    // instead, and detect new bytes relative to the last accepted snapshot.
    auto lock = SharedMemoryLock::MakeSharedMemoryLock();
    if (!lock.has_value()) {
        connectionError_ = "Native lock unavailable";
        std::cerr << "[SHMReader] " << connectionError_ << "\n";
        disconnect();
        return false;
    }
    lock_ = std::make_unique<SharedMemoryLock>(std::move(*lock));
    syncEnabled_ = true;
    std::cerr << "[SHMReader] Current SDK native lock polling enabled\n";
#else
    if (mapWritable_) {
        hEvent_ = OpenEventA(SYNCHRONIZE, FALSE, LMU_SHARED_MEMORY_EVENT);
        auto lock = SharedMemoryLock::MakeSharedMemoryLock();
        if (hEvent_ && lock.has_value()) {
            lock_ = std::make_unique<SharedMemoryLock>(std::move(*lock));
            syncEnabled_ = true;
            std::cerr << "[SHMReader] Native sync enabled (LMU_Data_Event + SharedMemoryLock)\n";
        } else {
            if (hEvent_) { CloseHandle(hEvent_); hEvent_ = nullptr; }
            syncEnabled_ = false;
            std::cerr << "[SHMReader] Native sync unavailable; degraded direct-read mode\n";
        }
    } else {
        std::cerr << "[SHMReader] Mapping not writable; degraded direct-read mode\n";
    }

#endif

    // Seed the local snapshot with whatever is currently published so the
    // validation below sees real data even before the first poll(). Take the
    // native lock when available so the seed is a coherent cross-section read
    // and never a torn copy while the sim is mid-publish (M5).
    if (lock_) {
        if (!lock_->Lock(100)) {
            connectionError_ = "Initial snapshot lock timeout";
            std::cerr << "[SHMReader] " << connectionError_ << "\n";
            disconnect();
            return false;
        }
        copySnapshotUnconditional(*copied_, layout_->data);
        lock_->Unlock();
    } else {
        copySnapshotUnconditional(*copied_, layout_->data);
    }

    auto& si = copied_->scoring.scoringInfo;
    if (si.mNumVehicles <= 0 || si.mNumVehicles > MAX_VEHICLES) {
        connectionError_ = "Initial vehicle count: " + std::to_string(si.mNumVehicles);
        std::cerr << "[SHMReader] " << connectionError_ << "\n";
        disconnect();
        return false;
    }

    lastGameVersion_ = copied_->generic.gameVersion;
    lastTelemetryVehicles_ = copied_->telemetry.activeVehicles;
    connected_ = true;
    return true;
}

void SHMReader::disconnect() {
    if (layout_)  { UnmapViewOfFile(layout_);  layout_ = nullptr; }
    if (hMapFile_) { CloseHandle(hMapFile_); hMapFile_ = nullptr; }
    if (hEvent_)  { CloseHandle(hEvent_);     hEvent_ = nullptr; }
    lock_.reset(); // SharedMemoryLock dtor closes its handles
    connected_ = false;
    syncEnabled_ = false;
    mapWritable_ = false;
    receivedFrames_ = 0;
    pollAttempts_ = 0;
    lockBusyCount_ = 0;
    lastFrameAt_ = {};
    lastTelemetryVehicles_ = 0;
    lastGameVersion_ = 0;
    lastImpactETByDriver_.clear();
    accumulatedDamageByDriver_.clear();
    maxImpactByDriver_.clear();
    slotIdentity_.clear();
    prevET_ = 0.0;
    greenFlagET_ = 0.0;
    lastGamePhase_ = -1;
}

bool SHMReader::isConnected() const { return connected_; }
std::string SHMReader::getSourceName() const { return "SharedMemory(" + mapName_ + ")"; }

std::string SHMReader::getSharedMemoryStatus() const {
    if (!connected_) return connectionError_.empty() ? "Disconnected" : "Disconnected: " + connectionError_;
#if defined(LMU_SHARED_MEMORY_HOLD_EVENT) && defined(LMU_SHARED_MEMORY_DATA_EVENT)
    const std::string mode = syncEnabled_ ? "native lock polling" : "degraded";
#else
    const std::string mode = syncEnabled_ ? "native sync" : "degraded";
#endif
    const std::string details = ", polls=" + std::to_string(pollAttempts_) +
        ", lock_busy=" + std::to_string(lockBusyCount_) +
        ", telemetry_slots=" + std::to_string(lastTelemetryVehicles_) +
        ", game_version=" + std::to_string(lastGameVersion_);
    if (receivedFrames_ == 0) return "Mapped; awaiting changed snapshot (" + mode + ")" + details;
    const auto age = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - lastFrameAt_).count();
    return std::string(age > 2000 ? "Stale" : "Receiving") + " (" + mode + "), frames=" +
        std::to_string(receivedFrames_) + ", age_ms=" + std::to_string(age) + details;
}

std::optional<GameState> SHMReader::processReceivedSnapshot(bool forceProcess) {
    auto state = processSnapshot(*copied_, forceProcess);
    if (state) {
        ++receivedFrames_;
        lastFrameAt_ = std::chrono::steady_clock::now();
        lastTelemetryVehicles_ = copied_->telemetry.activeVehicles;
        lastGameVersion_ = copied_->generic.gameVersion;
    }
    return state;
}

bool SHMReader::hasChangedSnapshot(const SharedMemoryObjectOut& previous,
                                   const SharedMemoryObjectOut& current) {
    const auto& a = previous.scoring.scoringInfo;
    const auto& b = current.scoring.scoringInfo;
    const auto& ta = previous.telemetry;
    const auto& tb = current.telemetry;
    // Reject implausible counts before using them as array lengths.
    if (b.mNumVehicles < 0 || b.mNumVehicles > MAX_VEHICLES ||
        tb.activeVehicles > MAX_VEHICLES || !std::isfinite(b.mCurrentET)) return false;
    if (a.mCurrentET != b.mCurrentET || a.mNumVehicles != b.mNumVehicles ||
        a.mSession != b.mSession || a.mGamePhase != b.mGamePhase ||
        a.mSessionTimeRemaining != b.mSessionTimeRemaining ||
        a.mYellowFlagState != b.mYellowFlagState ||
        ta.activeVehicles != tb.activeVehicles) return true;
    // Scoring and telemetry may publish independently at the same session ET.
    // Compare occupied records, including latched impact fields, without
    // relying on the transient event queue or process-local pointers.
    if (b.mNumVehicles > 0 &&
        std::memcmp(previous.scoring.vehScoringInfo, current.scoring.vehScoringInfo,
            static_cast<size_t>(b.mNumVehicles) * sizeof(VehicleScoringInfoV01)) != 0) return true;
    return tb.activeVehicles > 0 &&
        std::memcmp(ta.telemInfo, tb.telemInfo,
            static_cast<size_t>(tb.activeVehicles) * sizeof(TelemInfoV01)) != 0;
}

bool SHMReader::captureSnapshot() {
    if (!syncEnabled_ || !layout_ || !lock_) return false;
#if defined(LMU_SHARED_MEMORY_HOLD_EVENT) && defined(LMU_SHARED_MEMORY_DATA_EVENT)
    // Keep reads synchronized, even when the event pulses fall between polls.
    // Never write the game's data or event queue.
    if (!lock_->TryLockSpin()) {
        ++lockBusyCount_;
        return false;
    }
    const bool updated = hasChangedSnapshot(*copied_, layout_->data);
    if (updated) copySnapshotUnconditional(*copied_, layout_->data);
    lock_->Unlock();
    return updated;
#else

    // The event is only a wake-up for blocking consumers; the durable "new
    // publish" marker is generic.events[] (persisted until consumed). We do a
    // non-blocking check as a pacing hint but never gate on it, so a publish
    // can never be skipped just because we missed the signal.
    if (hEvent_) WaitForSingleObject(hEvent_, 0);

    if (!lock_->Lock(50)) {
        std::cerr << "[SHMReader] SharedMemoryLock timeout\n";
        return false;
    }

    const auto& ev = layout_->data.generic.events;
    const bool scoringNew = ev[SME_UPDATE_SCORING] != 0;
    const bool telemetryNew = ev[SME_UPDATE_TELEMETRY] != 0;

    copySnapshotUnconditional(*copied_, layout_->data);
    clearConsumedEvents();

    lock_->Unlock();
    return scoringNew || telemetryNew;
#endif
}

void SHMReader::clearConsumedEvents() {
    if (!layout_ || !mapWritable_) return;
    // Consume the "new publish" markers we just copied so the same publish is
    // never processed twice (the SDK flags persist until the reader clears
    // them). Only the two sections we actually consume are touched.
    layout_->data.generic.events[SME_UPDATE_SCORING] = static_cast<SharedMemoryEvent>(0);
    layout_->data.generic.events[SME_UPDATE_TELEMETRY] = static_cast<SharedMemoryEvent>(0);
}

std::optional<GameState> SHMReader::poll() {
    if (!connected_ || !layout_) return std::nullopt;
    ++pollAttempts_;

    if (syncEnabled_) {
        // Native path: atomic capture under the lock + event-flag newness gate.
        if (!captureSnapshot()) return std::nullopt; // no new publish
#if defined(LMU_SHARED_MEMORY_HOLD_EVENT) && defined(LMU_SHARED_MEMORY_DATA_EVENT)
        return processReceivedSnapshot(true); // actual changes replace event gating
#else
        return processReceivedSnapshot();
#endif
    }

    // Degraded path (native lock/event unavailable) — H1: no lock exists to
    // serialize against the sim's writer, so a copy can tear mid-publish.
    // Harden it with a bounded "stable snapshot" loop: re-read the guard
    // fields (mCurrentET / mNumVehicles) atomically after each copy and only
    // accept a snapshot whose guards did not move while the ~250 KB copy was
    // in flight. If all attempts overlap a publish, discard the snapshot and
    // retry on the next poll rather than processing known-inconsistent data.
    // Documented limitation kept: a SCORING and a TELEMETRY publish carrying
    // the same mCurrentET are still collapsed into one snapshot here, since
    // the SME_UPDATE_* flags cannot be consumed without write access.
    constexpr int kMaxCopyAttempts = 4;
    const auto& live = layout_->data;
    double etGuard = loadETGuard(live);
    long countGuard = loadCountGuard(live);
    bool snapshotStable = false;
    for (int attempt = 0; attempt < kMaxCopyAttempts; ++attempt) {
        copySnapshotUnconditional(*copied_, live);
        if (loadETGuard(live) == etGuard && loadCountGuard(live) == countGuard) {
            snapshotStable = true;
            break; // guards stable across the copy -> snapshot is coherent
        }
        etGuard = loadETGuard(live);
        countGuard = loadCountGuard(live);
    }
    if (!snapshotStable) return std::nullopt;
    if (copied_->scoring.scoringInfo.mCurrentET == prevET_) return std::nullopt;
    return processReceivedSnapshot(true);
}

std::optional<GameState> SHMReader::processSnapshot(const SharedMemoryObjectOut& snap,
                                                    bool forceProcess) {
    if (!forceProcess) {
        if (!hasScoringOrTelemetryUpdate(snap))
            return std::nullopt; // same snapshot re-read with no new update
    }

    GameState state;
    const auto& data = snap;
    auto& si = data.scoring.scoringInfo;
    auto& tel = data.telemetry;

    // Rollback of mCurrentET means a new session: wipe accumulated crash state
    // and slot identities so nothing leaks across sessions.
    if (si.mCurrentET < prevET_) {
        lastImpactETByDriver_.clear();
        accumulatedDamageByDriver_.clear();
        maxImpactByDriver_.clear();
        slotIdentity_.clear();
        greenFlagET_ = 0.0;
        lastGamePhase_ = -1;
    }
    prevET_ = si.mCurrentET;

    // Green-flag ET gate: capture the session ET of the FIRST observed green
    // frame (transition into mGamePhase == 5). Every SDK impact whose
    // mLastImpactET precedes this instant is pre-green (formation lap, or
    // latched from before we started reading) and must never surface as an
    // incident; impacts at/after it are eligible.
    if (si.mGamePhase == IncidentConfig::GreenFlagPhase &&
        lastGamePhase_ != IncidentConfig::GreenFlagPhase) {
        greenFlagET_ = si.mCurrentET;
    }
    lastGamePhase_ = si.mGamePhase;

    state.gameTime = static_cast<float>(si.mCurrentET);
    state.sessionTimeRemaining = si.mSessionTimeRemaining;
    state.sessionLaps = si.mMaxLaps;
    state.gamePhase = si.mGamePhase;
    state.trackName = si.mTrackName;
    state.session = sessionName(si.mSession);
    state.isRaining = si.mRaining > 0.5;
    state.ambientTemp = static_cast<float>(si.mAmbientTemp);
    state.trackTemp = static_cast<float>(si.mTrackTemp);
    state.isYellowFlag = si.mYellowFlagState >= 1;
    state.isFullCourseYellow = si.mGamePhase == 6;
    state.isSafetyCar = si.mGamePhase == 6;

    // mNumVehicles could be negative / stale garbage on a torn or degraded
    // publish: clamp before reserve so a cast to size_t can never explode into
    // a huge allocation (M2).
    int numVehicles = (std::max)(0, (std::min)(static_cast<int>(si.mNumVehicles), MAX_VEHICLES));
    state.drivers.reserve(numVehicles);

    int leaderLaps = 0;
    for (int i = 0; i < numVehicles; ++i) {
        auto& vsi = data.scoring.vehScoringInfo[i];
        if (vsi.mID <= 0) continue;

        // Slot re-occupation check: mID is documented as reusable after a
        // driver leaves, so if the occupant identity of this slot changed, drop
        // every piece of reader-side state accumulated for the PREVIOUS
        // occupant so it can never be silently attributed to the new one.
        {
            auto it = slotIdentity_.find(vsi.mID);
            bool changed = false;
            if (it != slotIdentity_.end()) {
                if (vsi.mSteamID != 0) {
                    changed = (it->second.steamId != vsi.mSteamID);
                } else {
                    // AI / offline: no stable ID; best-effort name+vehicle.
                    changed = (it->second.driverName != vsi.mDriverName) ||
                              (it->second.vehicleName != vsi.mVehicleName);
                }
            }
            if (changed) {
                // Damage attribution resets for the new occupant, but the
                // per-slot impact-ET sentinel (lastImpactETByDriver_) is KEPT:
                // the SDK telemetry slot can carry the previous occupant's
                // latched mLastImpactET into the new driver's first frames, and
                // keeping the sentinel prevents that stale latch from re-firing
                // as a "new" impact for the new occupant. A genuinely new
                // impact always has a different ET (> hysteresis) and fires.
                accumulatedDamageByDriver_.erase(vsi.mID);
                maxImpactByDriver_.erase(vsi.mID);
                // Signal downstream consumers (incident detectors, classifiers,
                // autopilots...) so they also reset their per-driver state for
                // this slot; otherwise the new vehicle would inherit the
                // previous occupant's hysteresis / episodes / cooldowns.
                state.slotResets.push_back(vsi.mID);
                if (FILE* f = diagLogFileAppend()) {
                    std::fprintf(f, "[SHMReader] Slot %d re-occupied; per-slot state reset\n",
                                 vsi.mID);
                    std::fclose(f);
                }
            }
            SlotFingerprint fp;
            fp.steamId = vsi.mSteamID;
            fp.driverName = vsi.mDriverName;
            fp.vehicleName = vsi.mVehicleName;
            slotIdentity_[vsi.mID] = std::move(fp); // insert-or-update
        }

        DriverInfo d;
        d.id = vsi.mID;
        d.name = vsi.mDriverName;
        d.team = vsi.mVehicleName;
        d.carName = vsi.mVehicleName;
        d.carClass = vsi.mVehicleClass;
        d.category = classifyCategory(d.carClass);
        d.position = vsi.mPlace;
        d.lapsCompleted = vsi.mTotalLaps;

        d.bestLapTime = static_cast<float>(vsi.mBestLapTime);
        d.lastLapTime = static_cast<float>(vsi.mLastLapTime);
        if (d.lastLapTime > 0.0f && d.bestLapTime > 0.0f)
            d.lapDelta = d.lastLapTime - d.bestLapTime;

        d.gapLeader = static_cast<float>(vsi.mTimeBehindLeader);
        d.gapNext = static_cast<float>(vsi.mTimeBehindNext);
        d.hasGapLeader = std::isfinite(d.gapLeader) && d.gapLeader >= 0;
        d.hasGapNext = std::isfinite(d.gapNext) && d.gapNext >= 0;
        if (vsi.mLapsBehindLeader >= 0) d.lapsBehindLeader = static_cast<int>(vsi.mLapsBehindLeader);
        if (vsi.mLapsBehindNext >= 0) d.lapsBehindNext = static_cast<int>(vsi.mLapsBehindNext);
        d.lapDistance = static_cast<float>(vsi.mLapDist);
        d.sector = vsi.mSector;

        d.isPitting = vsi.mInPits != 0;
        d.pitStops = vsi.mNumPitstops;
        d.hasPitStops = d.pitStops >= 0;

        // Scoring-level official fields used by incident detectors
        d.underYellow = vsi.mUnderYellow != 0;
        d.inGarageStall = vsi.mInGarageStall != 0;
        d.pitState = vsi.mPitState;
        d.controlType = vsi.mControl;
        // Pace car detection: Hypercar/LMP class named pace car or control type remote
        d.isPaceCar = false;

        double vel = std::sqrt(vsi.mLocalVel.x * vsi.mLocalVel.x +
                               vsi.mLocalVel.y * vsi.mLocalVel.y +
                               vsi.mLocalVel.z * vsi.mLocalVel.z);
        d.speed = static_cast<float>(vel * 3.6);
        d.hasSpeed = std::isfinite(vel) && vel >= 0.0 && vel <= 150.0;

        d.fuelPercent = (vsi.mFuelFraction / 255.0f) * 100.0f;
        // A zero scoring byte may mean unavailable for a remote vehicle.
        d.hasFuelPercent = vsi.mFuelFraction > 0;

        d.status = DriverStatus::RUNNING;
        if (d.isPitting) d.status = DriverStatus::PIT;
        if (vsi.mFinishStatus == 2) d.status = DriverStatus::DNF;
        if (vsi.mFinishStatus == 3) d.status = DriverStatus::DSQ;

        if (vsi.mTotalLaps > leaderLaps) leaderLaps = vsi.mTotalLaps;
        state.drivers.push_back(d);
    }

    state.racePhase = ::detectRacePhase(si.mGamePhase, si.mSessionTimeRemaining,
        static_cast<float>(si.mEndET), leaderLaps);

    // Enrich with telemetry data (fuel, RPM, gears, impacts, collision inputs)
    // Match telemetry slots to drivers by slot ID (mID), not by array index.
    int activeTel = (std::min)(static_cast<int>(tel.activeVehicles), MAX_VEHICLES);
    for (int i = 0; i < activeTel; ++i) {
        auto& info = tel.telemInfo[i];
        if (info.mID <= 0) continue;

        // Find the matching driver entry.
        DriverInfo* target = nullptr;
        for (auto& d : state.drivers) {
            if (d.id == info.mID) { target = &d; break; }
        }
        if (!target) continue;
        DriverInfo& d = *target;
        d.hasNativeTelemetry = true;

        // TEMP one-shot diagnostic: dump raw SDK telemetry for the first
        // matched vehicle to see what LMU actually publishes for fuel,
        // battery and wheel temperatures (0 = not broadcast for AI/remote).
        static bool diagLogged_ = false;
        if (!diagLogged_) {
            if (FILE* f = diagLogFileAppend()) {
                std::fprintf(f,
                    "[SHMReader] telemetry drv=%ld name=%s fuelL=%.2f batt=%.3f "
                    "comp='%s' temps=[%.1f,%.1f,%.1f,%.1f] pressures=[%.1f,%.1f,%.1f,%.1f]\n",
                    info.mID, d.name.c_str(), info.mFuel, info.mBatteryChargeFraction,
                    info.mFrontTireCompoundName,
                    info.mWheel[0].mTemperature[1], info.mWheel[1].mTemperature[1],
                    info.mWheel[2].mTemperature[1], info.mWheel[3].mTemperature[1],
                    info.mWheel[0].mPressure, info.mWheel[1].mPressure,
                    info.mWheel[2].mPressure, info.mWheel[3].mPressure);
                std::fclose(f);
            }
            diagLogged_ = true;
        }

        d.fuelLiters = static_cast<float>(info.mFuel);
        d.fuelCapacity = static_cast<float>(info.mFuelCapacity);
        d.frontTireCompound = info.mFrontTireCompoundName;
        d.rearTireCompound = info.mRearTireCompoundName;
        d.batteryPercent = static_cast<float>(info.mBatteryChargeFraction * 100.0);
        d.batterySoC = info.mSoC;
        d.rpm = info.mEngineRPM;
        d.gear = info.mGear;

        // Collision detection telemetry
        d.brakeInput = static_cast<float>(info.mUnfilteredBrake);
        d.throttleInput = static_cast<float>(info.mUnfilteredThrottle);
        d.steerInput = static_cast<float>(info.mFilteredSteering);
        d.yawRate = static_cast<float>(info.mLocalRot.y);
        d.gForceLong = static_cast<float>(info.mLocalAccel.z / -9.81);
        d.gForceLat = static_cast<float>(info.mLocalAccel.x / 9.81);
        d.wheelSpeedFL = static_cast<float>(info.mWheel[0].mRotation);
        d.wheelSpeedFR = static_cast<float>(info.mWheel[1].mRotation);
        d.wheelSpeedRL = static_cast<float>(info.mWheel[2].mRotation);
        d.wheelSpeedRR = static_cast<float>(info.mWheel[3].mRotation);
        d.isControlUnderway = (info.mUnfilteredThrottle > 0.05 || std::abs(info.mUnfilteredBrake) > 0.05);

        // Official SDK fields used by the incident detectors (v2)
        for (int w = 0; w < 4; ++w) {
            const auto& wheel = info.mWheel[w];
            d.wheelSurface[w] = (wheel.mSurfaceType <= 6)
                ? static_cast<SurfaceType>(wheel.mSurfaceType)
                : SurfaceType::UNKNOWN;
            d.wheelFlat[w] = wheel.mFlat;
            d.wheelDetached[w] = wheel.mDetached;
            d.wheelRotation[w] = static_cast<float>(wheel.mRotation);
            d.wheelBrakePressure[w] = static_cast<float>(wheel.mBrakePressure);
            d.wheelLongPatchVel[w] = static_cast<float>(wheel.mLongitudinalPatchVel);
            d.wheelLatPatchVel[w] = static_cast<float>(wheel.mLateralPatchVel);
            // Live tyre state (fuel/tyre display): pressure, temperature (K),
            // wear (0-1). 0.0 = not available yet.
            d.wheels[w].pressure = static_cast<float>(wheel.mPressure);
            d.wheels[w].temperature[0] = static_cast<float>(wheel.mTemperature[0]);
            d.wheels[w].temperature[1] = static_cast<float>(wheel.mTemperature[1]);
            d.wheels[w].temperature[2] = static_cast<float>(wheel.mTemperature[2]);
            d.wheels[w].wear = static_cast<float>(wheel.mWear);
        }
        for (int k = 0; k < 8; ++k) {
            d.dentSeverity[k] = info.mDentSeverity[k];
        }
        d.hasDetachedParts = info.mDetached;
        d.lastImpactMagnitudeOfficial = info.mLastImpactMagnitude;
        d.lastImpactPos = { static_cast<float>(info.mLastImpactPos.x),
                            static_cast<float>(info.mLastImpactPos.y),
                            static_cast<float>(info.mLastImpactPos.z) };
        d.worldPos = { static_cast<float>(info.mPos.x),
                       static_cast<float>(info.mPos.y),
                       static_cast<float>(info.mPos.z) };

        // Local dynamics (m/s, m/s^2, rad/s)
        d.localVel = { static_cast<float>(info.mLocalVel.x),
                       static_cast<float>(info.mLocalVel.y),
                       static_cast<float>(info.mLocalVel.z) };
        d.localAccel = { static_cast<float>(info.mLocalAccel.x),
                         static_cast<float>(info.mLocalAccel.y),
                         static_cast<float>(info.mLocalAccel.z) };
        d.localRot = { static_cast<float>(info.mLocalRot.x),
                       static_cast<float>(info.mLocalRot.y),
                       static_cast<float>(info.mLocalRot.z) };
        d.localRotAccel = { static_cast<float>(info.mLocalRotAccel.x),
                            static_cast<float>(info.mLocalRotAccel.y),
                            static_cast<float>(info.mLocalRotAccel.z) };

        // Orientation: world yaw from the orientation matrix. In rFactor/LMU
        // world coords, the vehicle forward vector is the third row of mOri.
        // yaw = atan2(forwardX, forwardZ) approximates heading in radians.
        {
            float fx = static_cast<float>(info.mOri[2].x);
            float fz = static_cast<float>(info.mOri[2].z);
            d.yaw = std::atan2(fx, fz);
        }

        // Flags
        d.speedLimiterActive = info.mSpeedLimiterActive;

        if (info.mLastImpactMagnitude > 0.03) {
            // Pre-green latch: before the green flag is observed (greenFlagET_
            // still 0) every impact is pre-green (countdown / formation lap);
            // once green is seen, any impact whose SDK ET predates it is a
            // stale latch. Either way it is consumed by the hysteresis so it
            // can never re-fire, but it never accumulates damage and never
            // surfaces as a live impact.
            const bool preGreen = (greenFlagET_ <= 0.0) ||
                                  (info.mLastImpactET < greenFlagET_);

            // Accumulate crash damage across frames (the SDK only exposes the
            // LAST impact magnitude; damage is the sum of recent impacts).
            double& lastET = lastImpactETByDriver_[d.id];
            bool newImpact = std::abs(info.mLastImpactET - lastET) >
                             IncidentConfig::ImpactHysteresisSeconds;
            if (newImpact) {
                lastET = info.mLastImpactET;
                if (!preGreen) {
                    accumulatedDamageByDriver_[d.id] += info.mLastImpactMagnitude;
                    maxImpactByDriver_[d.id] =
                        (std::max)(maxImpactByDriver_[d.id], info.mLastImpactMagnitude);
                }
                if (FILE* f = diagLogFileAppend()) {
                    std::fprintf(f, "t=%.1f %s drv=%d mag=%.3f ET=%.3f hasImpact=%d\n",
                                 state.gameTime, preGreen ? "PREGREEN" : "SDKNEW",
                                 d.id, info.mLastImpactMagnitude, info.mLastImpactET,
                                 preGreen ? 0 : 1);
                    std::fclose(f);
                }
            }
            // Only flag a *new* post-green impact as hasImpact; otherwise the
            // SDK keeps the last magnitude latched and every frame looks like
            // a crash.
            d.lastImpactMagnitude = info.mLastImpactMagnitude;
            d.lastImpactET = info.mLastImpactET;
            d.hasImpact = newImpact && !preGreen;
            d.damageAccumulatedImpact = accumulatedDamageByDriver_[d.id];
            d.damageMaxImpact = maxImpactByDriver_[d.id];
        } else {
            d.hasImpact = false;
        }
    }

    standings::assignClassPositions(state.drivers);
    return state;
}

bool SHMReader::sendCameraCommand(int cameraId, int driverId) {
    return false;
}

Category SHMReader::classifyCategory(const std::string& carClass) const {
    if ((carClass.size() == 2 && ciFind(carClass, "IC")) || ciFind(carClass, "Innovative Car") || ciFind(carClass, "Garage 56") || ciFind(carClass, "Garage56"))
        return Category::IC;
    if (ciFind(carClass, "HYPERCAR") || ciFind(carClass, "HYPER") || ciFind(carClass, "LMH") || ciFind(carClass, "LMDH"))
        return Category::HYPERCAR;
    if (ciFind(carClass, "LMP2"))
        return Category::LMP2;
    if (ciFind(carClass, "LMP3"))
        return Category::LMP3;
    // GTE must be matched BEFORE the generic GT catch, otherwise "LMGTE" would
    // fall through into LMGT3 (M4).
    if (ciFind(carClass, "GTE"))
        return Category::LMGTE;
    if (ciFind(carClass, "GT"))
        return Category::LMGT3;
    return Category::UNKNOWN;
}
