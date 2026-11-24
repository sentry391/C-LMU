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
    resetSampling();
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
    resetSampling();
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
        status += ", incident_samples=" + std::to_string(incidentSamples_) +
                  ", rejected_samples=" + std::to_string(rejectedSamples_);
        return status;
    }
#endif
    return IGameDataReader::getSharedMemoryStatus();
}

void HybridReader::resetSampling() {
    lastRest_.reset();
    lastShm_.reset();
    incidentSample_.reset();
    nextShmPoll_ = {};
    restSampleAt_ = {};
    shmSampleAt_ = {};
    incidentSamples_ = 0;
    rejectedSamples_ = 0;
}

bool HybridReader::usesIndependentIncidentSamples() const {
#ifdef HAVE_LMU_SDK
    return static_cast<bool>(shm_);
#else
    return false;
#endif
}

std::optional<GameState> HybridReader::takeIncidentSample() {
    auto result = std::move(incidentSample_);
    incidentSample_.reset();
    return result;
}

std::optional<GameState> HybridReader::poll() {
    if (!rest_ || !rest_->isConnected()) return std::nullopt;
    incidentSample_.reset();

    // REST remains rate-limited by RESTReader. A null result also means
    // "not due yet", so it must never prevent a shared-memory poll.
    auto state = rest_->poll();
#ifdef HAVE_LMU_SDK
    using Clock = std::chrono::steady_clock;
    const auto now = Clock::now();
    if (state) {
        lastRest_ = *state;
        restSampleAt_ = now;
    }
    if (!telemetryConnected_ && shm_ && now >= nextShmAttempt_) {
        telemetryConnected_ = shm_->connect();
        nextShmAttempt_ = Clock::now() + std::chrono::seconds(3);
    }
    if (telemetryConnected_ && shm_ && now >= nextShmPoll_) {
        // Bounded 50 Hz target on the existing UI thread. Network requests
        // can still delay this sampling; no concurrent calls into REST/SHM.
        nextShmPoll_ = now + std::chrono::milliseconds(20);
        if (auto tel = shm_->poll()) {
            lastShm_ = std::move(*tel);
            shmSampleAt_ = Clock::now();
            if (lastRest_ && shmSampleAt_ - restSampleAt_ <= std::chrono::seconds(1)) {
                incidentSample_ = buildIncidentSample(*lastRest_, *lastShm_);
                if (incidentSample_) {
                    ++incidentSamples_;
                    lastMatchedDrivers_ = static_cast<int>(incidentSample_->drivers.size());
                    warnedNoMatch_ = false;
                } else {
                    ++rejectedSamples_;
                    lastMatchedDrivers_ = 0;
                    if (!warnedNoMatch_) {
                        warnedNoMatch_ = true;
                        std::cerr << "[HybridReader] Incident sample rejected: incompatible clock or driver identities\n";
                    }
                }
            } else {
                ++rejectedSamples_;
                lastMatchedDrivers_ = 0;
            }
        }
    }
    // Enrich the regular UI frame only with a recent sample. Never replay its
    // one-shot impact/reset flags on a subsequent standings refresh.
    if (state && lastShm_ && Clock::now() - shmSampleAt_ <= std::chrono::milliseconds(250)) {
        mergeTelemetry(*state, *lastShm_);
        state->slotResets.clear();
        for (auto& d : state->drivers) d.hasImpact = false;
    }
    // If there is no native feed, the independent detector deliberately
    // pauses rather than interpreting missing physics fields as zero.
#endif
    return state;
}

std::optional<GameState> HybridReader::buildIncidentSample(const GameState& standings,
                                                           const GameState& telemetry) {
    if (!std::isfinite(telemetry.gameTime) || telemetry.gameTime < 0) return std::nullopt;
    GameState sample = standings;
    sample.newIncidents.clear();
    sample.slotResets.clear();
    std::vector<int> matched;
    if (mergeTelemetry(sample, telemetry, &matched) == 0) return std::nullopt;
    // Do not run physics-based detectors on unmatched REST rows containing
    // default zeros. The scoring source supplies the authoritative phase/time.
    sample.drivers.erase(std::remove_if(sample.drivers.begin(), sample.drivers.end(),
        [&](const DriverInfo& d) {
            return std::find(matched.begin(), matched.end(), d.id) == matched.end();
        }), sample.drivers.end());
    sample.gameTime = telemetry.gameTime;
    sample.gamePhase = telemetry.gamePhase;
    sample.isYellowFlag = telemetry.isYellowFlag;
    sample.isFullCourseYellow = telemetry.isFullCourseYellow;
    sample.isSafetyCar = telemetry.isSafetyCar;
    sample.racePhase = telemetry.racePhase;
    return sample;
}

int HybridReader::mergeTelemetry(GameState& primary, const GameState& telemetry,
                                 std::vector<int>* matchedIds) {
    if (matchedIds) matchedIds->clear();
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

        if (matchedIds) matchedIds->push_back(d.id);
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