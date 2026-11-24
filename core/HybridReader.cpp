#include "HybridReader.h"
#include "core/Standings.h"
#include "RESTReader.h"
#ifdef HAVE_LMU_SDK
#include "SHMReader.h"
#endif
#include <iostream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>
#include <cmath>

HybridReader::HybridReader(std::unique_ptr<RESTReader> primary,
#ifdef HAVE_LMU_SDK
                           std::unique_ptr<SHMReader> telemetry)
#else
                           std::nullptr_t)
#endif
    : rest_(std::move(primary))
#ifdef HAVE_LMU_SDK
    , shm_(std::move(telemetry))
#endif
{}

HybridReader::~HybridReader() {
    disconnect();
}

bool HybridReader::connect() {
    bool restOk = rest_ && rest_->connect();
    warnedNoMatch_ = false;
    lastMatchedDrivers_ = -1;

#ifdef HAVE_LMU_SDK
    // SHM enrichment is optional: if the shared memory plugin is not running
    // we fall back to REST-only detection rather than failing the connection.
    if (shm_) {
        telemetryConnected_ = shm_->connect();
        nextShmAttempt_ = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        if (!telemetryConnected_) {
            std::cerr << "[HybridReader] Shared memory not available (plugin not "
                         "running?), continuing in REST-only mode\n";
        }
    }
#else
    telemetryConnected_ = false;
#endif

    return restOk;
}

void HybridReader::disconnect() {
#ifdef HAVE_LMU_SDK
    if (shm_) shm_->disconnect();
#endif
    if (rest_) rest_->disconnect();
    telemetryConnected_ = false;
    lastMatchedDrivers_ = -1;
}

bool HybridReader::isConnected() const {
    return rest_ && rest_->isConnected();
}

std::string HybridReader::getSourceName() const {
    if (rest_) {
        std::string base = rest_->getSourceName();
#ifdef HAVE_LMU_SDK
        if (telemetryConnected_) {
            base += " + SHM";
        }
#endif
        return base;
    }
    return "HybridReader";
}

std::string HybridReader::getSharedMemoryStatus() const {
#ifdef HAVE_LMU_SDK
    if (shm_) {
        auto status = shm_->getSharedMemoryStatus();
        if (lastMatchedDrivers_ >= 0)
            status += ", last_matched=" + std::to_string(lastMatchedDrivers_);
        return status;
    }
#endif
    return IGameDataReader::getSharedMemoryStatus();
}

std::optional<GameState> HybridReader::poll() {
    if (!rest_ || !rest_->isConnected()) return std::nullopt;

    auto state = rest_->poll();
    if (!state) return std::nullopt;

#ifdef HAVE_LMU_SDK
    // Enrich standings-driven state with live telemetry when available.
    // Retry initial SHM failures (e.g. LMU was still loading its session).
    if (!telemetryConnected_ && shm_ && std::chrono::steady_clock::now() >= nextShmAttempt_) {
        telemetryConnected_ = shm_->connect();
        nextShmAttempt_ = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    }
    if (telemetryConnected_ && shm_) {
        auto tel = shm_->poll();
        if (tel) {
            int matched = mergeTelemetry(*state, *tel);
            lastMatchedDrivers_ = matched;
            // One-shot diagnostic: if the SHM feed lines up with nothing at
            // all, surface it (id/name mismatch, wrong session, plugin read
            // before first publish) instead of silently producing an
            // "unrefreshed" overlay.
            if (matched == 0 && !warnedNoMatch_) {
                warnedNoMatch_ = true;
                std::string ids;
                for (const auto& d : tel->drivers) {
                    ids += (ids.empty() ? "" : ", ") + std::to_string(d.id);
                }
                std::string names;
                for (const auto& d : tel->drivers) {
                    names += (names.empty() ? "" : ", ") + d.name;
                }
                std::cerr << "[HybridReader] no SHM driver matched REST drivers "
                          << "(SHM ids=[" << ids << "] names=[" << names << "]); "
                          << "telemetry-only data (battery/tyres) will be empty\n";
            }
            // SHM exposes the authoritative event-time counter; feed it so the
            // detectors (and replay seeking) always track a coherent clock even
            // if the REST session payload is momentarily stale. Both clocks are
            // session-relative seconds, so adopt the SHM value only when the
            // REST snapshot is absent or they agree within a tick tolerance;
            // a wild divergence means the feeds belong to different sessions
            // and must not be mixed (L8).
            if (matched > 0 && tel->gameTime > 0.0f &&
                (state->gameTime <= 0.0f ||
                 (tel->gameTime > state->gameTime - 5.0f &&
                  tel->gameTime < state->gameTime + 5.0f))) {
                state->gameTime = tel->gameTime;
            }
        }
    }
#endif

    return state;
}

int HybridReader::mergeTelemetry(GameState& primary, const GameState& telemetry) {
    // If both clocks are known, refuse to mix snapshots from different
    // session/replay times. Keep REST standings available on rejection.
    if (!std::isfinite(primary.gameTime) || !std::isfinite(telemetry.gameTime)) return 0;
    if (primary.gameTime > 0 && telemetry.gameTime > 0 &&
        std::abs(primary.gameTime - telemetry.gameTime) >= 5.0f) return 0;

    // Only unique IDs/names are eligible; duplicate keys are ambiguous.
    std::unordered_map<int, const DriverInfo*> byId;
    std::unordered_map<std::string, const DriverInfo*> byName;
    std::unordered_map<std::string, size_t> primaryNames;
    std::unordered_map<int, size_t> primaryIds;
    for (const auto& d : primary.drivers) {
        ++primaryIds[d.id];
        if (!d.name.empty()) ++primaryNames[d.name];
    }
    for (const auto& d : telemetry.drivers) {
        if (d.id > 0) {
            auto [it, inserted] = byId.emplace(d.id, &d);
            if (!inserted) it->second = nullptr;
        }
        if (!d.name.empty()) {
            auto [it, inserted] = byName.emplace(d.name, &d);
            if (!inserted) it->second = nullptr;
        }
    }
    // Reserve exact, identity-compatible matches first. Never attribute an
    // SHM record to two REST drivers, even when names/slots are duplicated.
    std::unordered_map<int, const DriverInfo*> exact;
    std::unordered_set<const DriverInfo*> used;
    for (const auto& d : primary.drivers) {
        if (d.id <= 0 || primaryIds[d.id] != 1) continue;
        auto it = byId.find(d.id);
        if (it == byId.end() || !it->second) continue;
        const auto* candidate = it->second;
        if (!d.name.empty() && !candidate->name.empty() && d.name != candidate->name)
            continue;
        exact.emplace(d.id, candidate);
        used.insert(candidate);
    }

    int merged = 0;
    for (auto& d : primary.drivers) {
        if (primaryIds[d.id] != 1) continue;
        const DriverInfo* s = nullptr;
        if (auto it = exact.find(d.id); it != exact.end()) {
            s = it->second;
        } else if (!d.name.empty() && primaryNames[d.name] == 1) {
            auto itn = byName.find(d.name);
            if (itn != byName.end() && itn->second && !used.count(itn->second)) {
                s = itn->second;
                used.insert(s);
            }
        }
        if (!s) continue;

        // Translate SHM slot-reset notifications into REST IDs (the IDs
        // used by IncidentDetector and all broadcast commands).
        if (std::find(telemetry.slotResets.begin(), telemetry.slotResets.end(), s->id)
                != telemetry.slotResets.end() &&
            std::find(primary.slotResets.begin(), primary.slotResets.end(), d.id)
                == primary.slotResets.end()) {
            primary.slotResets.push_back(d.id);
        }

        // Speed: SHM derives it from telemetry vector (m/s->km/h), prefer it.
        if (s->hasSpeed) {
            d.speed = s->speed;
            d.hasSpeed = true;
        }
        if (d.carName.empty()) d.carName = s->carName;

        // Impact / damage.
        d.lastImpactMagnitude = s->lastImpactMagnitude;
        d.lastImpactMagnitudeOfficial = s->lastImpactMagnitudeOfficial;
        d.lastImpactET = s->lastImpactET;
        d.hasImpact = s->hasImpact;
        d.damageMaxImpact = s->damageMaxImpact;
        d.damageAccumulatedImpact = s->damageAccumulatedImpact;
        d.lastImpactPos = s->lastImpactPos;
        d.worldPos = s->worldPos;

        // Wheel state (incl. live tyre pressure / temperature / wear).
        d.wheelSurface = s->wheelSurface;
        d.wheelFlat = s->wheelFlat;
        d.wheelDetached = s->wheelDetached;
        d.wheelRotation = s->wheelRotation;
        d.wheelBrakePressure = s->wheelBrakePressure;
        d.wheelLongPatchVel = s->wheelLongPatchVel;
        d.wheelLatPatchVel = s->wheelLatPatchVel;
        d.wheels = s->wheels;

        // Body damage.
        d.dentSeverity = s->dentSeverity;
        d.hasDetachedParts = s->hasDetachedParts;

        // Local dynamics / orientation.
        d.localVel = s->localVel;
        d.localAccel = s->localAccel;
        d.localRot = s->localRot;
        d.localRotAccel = s->localRotAccel;
        d.yaw = s->yaw;
        d.pitch = s->pitch;
        d.roll = s->roll;

        // Control inputs for collision / spin inference.
        d.brakeInput = s->brakeInput;
        d.throttleInput = s->throttleInput;
        d.steerInput = s->steerInput;
        d.yawRate = s->yawRate;
        d.gForceLong = s->gForceLong;
        d.gForceLat = s->gForceLat;
        d.wheelSpeedFL = s->wheelSpeedFL;
        d.wheelSpeedFR = s->wheelSpeedFR;
        d.wheelSpeedRL = s->wheelSpeedRL;
        d.wheelSpeedRR = s->wheelSpeedRR;
        d.isControlUnderway = s->isControlUnderway;

        // Flags.
        d.underYellow = s->underYellow;
        d.speedLimiterActive = s->speedLimiterActive;
        d.inGarageStall = s->inGarageStall;
        d.pitState = s->pitState;
        d.controlType = s->controlType;
        d.isPaceCar = s->isPaceCar;

        // Pit / lifecycle state: the SDK scoring is authoritative here and the
        // REST "pitting" flag can be unreliable. Without this a car stationary
        // at a pit stop would look like a "stopped on track" mechanical fault.
        d.isPitting = s->isPitting;
        d.status = s->status;
        if (s->hasPitStops) {
            d.pitStops = s->pitStops;
            d.hasPitStops = true;
        }
        // REST is the primary classification. Do not replace it with a
        // possibly older SHM position while leaving REST gaps unchanged.
        if (d.position <= 0) d.position = s->position;
        if (d.category == Category::UNKNOWN && s->category != Category::UNKNOWN) {
            d.category = s->category;
            d.carClass = s->carClass;
        }
        // Only supplement a missing gap when both feeds agree on position.
        if (d.position > 0 && d.position == s->position) {
            if (!d.hasGapLeader && s->hasGapLeader) {
                d.gapLeader = s->gapLeader;
                d.hasGapLeader = true;
            }
            if (!d.hasGapNext && s->hasGapNext) {
                d.gapNext = s->gapNext;
                d.hasGapNext = true;
            }
            if (!d.lapsBehindLeader) d.lapsBehindLeader = s->lapsBehindLeader;
            if (!d.lapsBehindNext) d.lapsBehindNext = s->lapsBehindNext;
        }

        // Fuel appears in both; prefer the live value when SHM has real data,
        // but never erase a valid REST value with a 0/empty SHM field (the
        // overlay must not show a fake "0%" / empty just because the native
        // feed did not publish fuel yet).
        // Prefer explicit REST fractions (including a valid zero); scoring byte is a fallback.
        if (!d.hasFuelPercent && s->hasFuelPercent) {
            d.fuelPercent = s->fuelPercent;
            d.hasFuelPercent = true;
        }
        if (s->fuelLiters > 0.0f) d.fuelLiters = s->fuelLiters;
        if (s->fuelCapacity > 0.0f) d.fuelCapacity = s->fuelCapacity;
        d.rpm = s->rpm;
        d.gear = s->gear;

        // Battery / hybrid state (REST does not provide it).
        d.batteryPercent = s->batteryPercent;
        d.batterySoC = s->batterySoC;

        // Tyre compound names (REST does not provide them).
        d.frontTireCompound = s->frontTireCompound;
        d.rearTireCompound = s->rearTireCompound;

        ++merged;
    }
    standings::assignClassPositions(primary.drivers);
    return merged;
}

// ---- REST-only commands (SHM cannot control replay/camera) ----
bool HybridReader::sendCameraCommand(int cameraId, int driverId) {
    return rest_ && rest_->sendCameraCommand(cameraId, driverId);
}
bool HybridReader::focusDriver(int slotId) {
    return rest_ && rest_->focusDriver(slotId);
}
bool HybridReader::focusCamera(int cameraType, int trackSideGroup, int shouldAdvance) {
    return rest_ && rest_->focusCamera(cameraType, trackSideGroup, shouldAdvance);
}
bool HybridReader::toggleReplayMode() {
    return rest_ && rest_->toggleReplayMode();
}
bool HybridReader::isReplayActive() {
    return rest_ && rest_->isReplayActive();
}
std::optional<bool> HybridReader::queryReplayActive() {
    return rest_ ? rest_->queryReplayActive() : std::nullopt;
}
bool HybridReader::setReplayTime(float seconds) {
    return rest_ && rest_->setReplayTime(seconds);
}