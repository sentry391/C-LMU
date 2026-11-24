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
    disconnect();
#ifdef HAVE_LMU_SDK
    if (shm_) {
        nativeWorker_ = std::jthread([this](std::stop_token stop) { runNativeWorker(stop); });
    }
#endif
    bool restOk = false;
    if (rest_) {
        if (usesIndependentIncidentSamples()) {
#ifdef HAVE_LMU_SDK
            auto url = rest_->baseUrl();
            metadataWorker_ = std::jthread([this, url = std::move(url)](std::stop_token stop) {
                runMetadataWorker(stop, url);
            });
#endif
            // Independent WinHTTP handles; no blocking HTTP probe on the UI.
            rest_->connectTransport();
        } else {
            restOk = rest_->connect();
        }
    }
    nextRestAttempt_ = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    return nativeQueue_.status().mapped || restOk;
}

void HybridReader::disconnect() {
#ifdef HAVE_LMU_SDK
    // Join before resetting the queue or destroying the SHM reader.
    if (nativeWorker_.joinable()) nativeWorker_.request_stop();
    if (metadataWorker_.joinable()) metadataWorker_.request_stop();
    if (nativeWorker_.joinable()) nativeWorker_.join();
    if (metadataWorker_.joinable()) metadataWorker_.join();
#endif
    if (rest_) rest_->disconnect();
    resetSampling();
    lastMatchedDrivers_ = -1;
}

bool HybridReader::isConnected() const {
    return usesIndependentIncidentSamples() ? (nativeQueue_.status().mapped || restFresh())
        : (rest_ && rest_->isConnected());
}

std::string HybridReader::getSourceName() const {
    if (!usesIndependentIncidentSamples())
        return rest_ ? rest_->getSourceName() : "HybridReader";
    return "SharedMemory (primary) + REST (control/metadata)";
}

bool HybridReader::restFresh() const {
    return rest_ && rest_->isConnected() && lastRest_ &&
        std::chrono::steady_clock::now() - restSampleAt_ <= std::chrono::milliseconds(1500);
}

std::string HybridReader::getSharedMemoryStatus() const {
#ifdef HAVE_LMU_SDK
    if (shm_) {
        const auto native = nativeQueue_.status();
        auto status = native.description;
        if (native.lastCapture != NativeSampleQueue::Clock::time_point{}) {
            const auto age = std::chrono::duration_cast<std::chrono::milliseconds>(
                NativeSampleQueue::Clock::now() - native.lastCapture).count();
            status += ", worker_age_ms=" + std::to_string(age);
        }
        status += ", REST=" + std::string(restFresh() ? "ready" :
            (lastRest_ ? "stale" : "offline/awaiting"));
        status += ", last_matched=" + std::to_string(lastMatchedDrivers_) +
                  ", command_ids=" + std::to_string(restFresh() ? commandIds_.size() : 0) +
                  ", incident_samples=" + std::to_string(incidentSamples_) +
                  ", rejected_samples=" + std::to_string(rejectedSamples_) +
                  ", worker_frames=" + std::to_string(native.captured) +
                  ", queued=" + std::to_string(native.pending) +
                  ", dropped=" + std::to_string(native.dropped);
        return status;
    }
#endif
    return IGameDataReader::getSharedMemoryStatus();
}

void HybridReader::resetSampling() {
    nativeQueue_.reset();
#ifdef HAVE_LMU_SDK
    {
        std::lock_guard guard(metadataMutex_);
        metadataLatest_.reset();
        metadataCapturedAt_ = {};
        metadataGeneration_ = consumedMetadataGeneration_ = 0;
    }
#endif
    lastRest_.reset();
    lastShm_.reset();
    incidentSamplesPending_.clear();
    nativeDiscontinuity_ = false;
    commandIds_.clear();
    nextUiPublish_ = {};
    nextRestAttempt_ = {};
    restSampleAt_ = {};
    shmSampleAt_ = {};
    incidentSamples_ = 0;
    rejectedSamples_ = 0;
}

#ifdef HAVE_LMU_SDK
void HybridReader::runNativeWorker(std::stop_token stop) {
    using Clock = NativeSampleQueue::Clock;
    auto nextAttach = Clock::now();
    auto lastCapture = nextAttach;
    // This thread exclusively owns every SHMReader call. The UI never
    // touches its Windows handles, private buffers or diagnostic counters.
    try {
        while (!stop.stop_requested()) {
            const auto now = Clock::now();
            if (!shm_->isConnected() && now >= nextAttach) {
                nativeQueue_.markDiscontinuity();
                shm_->connect();
                nextAttach = Clock::now() + std::chrono::seconds(3);
                lastCapture = Clock::now();
            }
            if (shm_->isConnected()) {
                if (auto state = shm_->poll()) {
                    lastCapture = Clock::now();
                    nativeQueue_.publish(std::move(*state), lastCapture);
                }
                // A terminated simulator can leave the old mapping alive
                // through our handle. Periodically release a long-stale map
                // so a restarted game can be attached. Paused sessions may
                // also be reattached; the first frame is reference-only.
                if (Clock::now() - lastCapture > std::chrono::seconds(10)) {
                    shm_->disconnect();
                    nativeQueue_.markDiscontinuity();
                    nextAttach = Clock::now() + std::chrono::seconds(3);
                }
            }
            nativeQueue_.setStatus(shm_->getSharedMemoryStatus(), shm_->isConnected());
            // No busy wait; do not perform catch-up bursts after delays.
            std::this_thread::sleep_until(now + std::chrono::milliseconds(20));
        }
    } catch (const std::exception& ex) {
        nativeQueue_.markDiscontinuity();
        nativeQueue_.setStatus(std::string("Worker stopped: ") + ex.what(), false);
        shm_->disconnect();
        return;
    }
    shm_->disconnect();
    nativeQueue_.setStatus("Native worker stopped", false);
}

void HybridReader::runMetadataWorker(std::stop_token stop, std::string baseUrl) {
    using Clock = NativeSampleQueue::Clock;
    // Every HTTP GET and its WinHTTP handles belong exclusively to this worker.
    RESTReader metadata(baseUrl);
    metadata.setPollIntervalMs(500);
    auto nextAttempt = Clock::now();
    auto lastSuccess = nextAttempt;
    auto invalidate = [&] {
        std::lock_guard guard(metadataMutex_);
        metadataLatest_.reset();
        metadataCapturedAt_ = {};
        ++metadataGeneration_;
    };
    try {
        while (!stop.stop_requested()) {
            auto now = Clock::now();
            if (!metadata.isConnected() && now >= nextAttempt) {
                metadata.connect();
                nextAttempt = Clock::now() + std::chrono::seconds(3);
                lastSuccess = Clock::now();
            }
            if (metadata.isConnected()) {
                if (auto data = metadata.poll()) {
                    lastSuccess = Clock::now();
                    std::lock_guard guard(metadataMutex_);
                    metadataLatest_ = std::move(*data);
                    metadataCapturedAt_ = lastSuccess;
                    ++metadataGeneration_;
                } else if (Clock::now() - lastSuccess > std::chrono::seconds(2)) {
                    metadata.disconnect();
                    invalidate();
                    nextAttempt = Clock::now() + std::chrono::seconds(3);
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
    } catch (const std::exception& ex) {
        std::cerr << "[HybridReader] Metadata worker stopped: " << ex.what() << "\n";
    }
    metadata.disconnect();
    invalidate();
}
#endif

bool HybridReader::usesIndependentIncidentSamples() const {
#ifdef HAVE_LMU_SDK
    return static_cast<bool>(shm_);
#else
    return false;
#endif
}

std::vector<GameState> HybridReader::takeIncidentSamples() {
    std::vector<GameState> result;
    result.swap(incidentSamplesPending_);
    return result;
}

std::optional<GameState> HybridReader::poll() {
    if (!usesIndependentIncidentSamples())
        return rest_ && rest_->isConnected() ? rest_->poll() : std::nullopt;
#ifdef HAVE_LMU_SDK
    using Clock = NativeSampleQueue::Clock;
    auto now = Clock::now();
    bool restChanged = false;
    if (rest_ && !rest_->isConnected() && now >= nextRestAttempt_) {
        rest_->connectTransport();
        nextRestAttempt_ = Clock::now() + std::chrono::seconds(3);
    }
    {
        std::lock_guard guard(metadataMutex_);
        if (consumedMetadataGeneration_ != metadataGeneration_) {
            lastRest_ = metadataLatest_;
            restSampleAt_ = metadataCapturedAt_;
            consumedMetadataGeneration_ = metadataGeneration_;
            restChanged = true;
        }
    }
    // Drain the native queue in chronological order. Commands may still
    // block the consumer; neither acquisition worker is held by them.
    auto batch = nativeQueue_.drain();
    if (batch.discontinuity) {
        nativeDiscontinuity_ = true;
        lastShm_.reset();
        commandIds_.clear();
    }
    const bool nativeChanged = !batch.samples.empty();
    for (auto& entry : batch.samples) {
        if (!std::isfinite(entry.state.gameTime) || entry.state.gameTime < 0.0f) {
            ++rejectedSamples_;
            nativeDiscontinuity_ = true;
            continue;
        }
        auto incident = nativeIncidentSample(entry.state);
        incident.incidentDiscontinuity = std::exchange(nativeDiscontinuity_, false);
        incidentSamplesPending_.push_back(std::move(incident));
        ++incidentSamples_;
        shmSampleAt_ = entry.capturedAt;
        lastShm_ = std::move(entry.state);
    }
    const bool metadataReady = restFresh();
    if (!metadataReady) commandIds_.clear();

    // Never switch public driver IDs from native slots to REST slots on a
    // transient outage. Hold the last UI view; direct REST-only is explicit.
    if (!lastShm_) return std::nullopt;
    now = Clock::now();
    if (now - shmSampleAt_ > std::chrono::seconds(2)) {
        commandIds_.clear();
        return std::nullopt;
    }
    if (!nativeChanged && !restChanged) return std::nullopt;

    GameState view = buildNativeState(*lastShm_, metadataReady ? &*lastRest_ : nullptr, commandIds_);
    lastMatchedDrivers_ = static_cast<int>(commandIds_.size());
    // Keep the GUI and camera/autopilot cadence near the old 10 Hz.
    if (now < nextUiPublish_) return std::nullopt;
    nextUiPublish_ = now + std::chrono::milliseconds(100);
    view.newIncidents.clear();
    view.slotResets.clear();
    for (auto& d : view.drivers) d.hasImpact = false;
    return view;
#else
    return std::nullopt;
#endif
}

GameState HybridReader::nativeIncidentSample(const GameState& native) {
    GameState sample = native;
    sample.drivers.erase(std::remove_if(sample.drivers.begin(), sample.drivers.end(),
        [](const DriverInfo& d) { return !d.hasNativeTelemetry; }), sample.drivers.end());
    return sample;
}

GameState HybridReader::buildNativeState(const GameState& native, const GameState* rest,
                                         std::unordered_map<int,int>& commandIds) {
    GameState result = native;
    commandIds.clear();
    if (!rest || !std::isfinite(native.gameTime) || !std::isfinite(rest->gameTime) ||
        native.gameTime < 0 || rest->gameTime < 0 ||
        std::abs(native.gameTime - rest->gameTime) >= 5.0f) return result;

    // Same slot and same nonempty name first, then a unique name fallback.
    // Duplicate IDs are never command targets. Exact matches are reserved
    // before fallback so one REST row cannot be assigned to two native cars.
    std::unordered_map<int, size_t> nativeCounts, restCounts;
    std::unordered_map<std::string, size_t> nativeNames, restNames;
    for (const auto& d : native.drivers) {
        ++nativeCounts[d.id];
        if (!d.name.empty()) ++nativeNames[d.name];
    }
    for (const auto& d : rest->drivers) {
        ++restCounts[d.id];
        if (!d.name.empty()) ++restNames[d.name];
    }
    std::unordered_set<int> used;
    std::unordered_map<int,const DriverInfo*> matched;
    for (const auto& d : native.drivers) {
        if (d.id <= 0 || nativeCounts[d.id] != 1 || d.name.empty()) continue;
        for (const auto& r : rest->drivers) {
            if (r.id == d.id && restCounts[r.id] == 1 && r.name == d.name) {
                matched.emplace(d.id, &r);
                used.insert(r.id);
                break;
            }
        }
    }
    for (auto& d : result.drivers) {
        if (d.id <= 0 || nativeCounts[d.id] != 1 || d.name.empty()) continue;
        const DriverInfo* r = nullptr;
        if (auto it = matched.find(d.id); it != matched.end()) r = it->second;
        else if (nativeNames[d.name] == 1 && restNames[d.name] == 1) {
            for (const auto& candidate : rest->drivers) {
                if (candidate.id > 0 && restCounts[candidate.id] == 1 &&
                    candidate.name == d.name && !used.count(candidate.id)) {
                    r = &candidate;
                    used.insert(candidate.id);
                    break;
                }
            }
        }
        if (!r) continue;
        commandIds.emplace(d.id, r->id);
        d.carNumber = r->carNumber;
        if (!r->team.empty()) d.team = r->team;
        if (d.carName.empty()) d.carName = r->carName;
        d.virtualEnergyPercent = r->virtualEnergyPercent;
        if (!d.hasFuelPercent && r->hasFuelPercent) {
            d.fuelPercent = r->fuelPercent;
            d.hasFuelPercent = true;
        }
    }
    return result;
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

// ---- REST-only commands: translate the public native driver ID at the boundary ----
std::optional<int> HybridReader::resolveCommandId(int driverId, const std::string& expectedName) const {
    if (!usesIndependentIncidentSamples())
        return rest_ && rest_->isConnected() ? std::optional<int>(driverId) : std::nullopt;
    if (!restFresh() || !lastShm_ ||
        std::chrono::steady_clock::now() - shmSampleAt_ > std::chrono::seconds(2)) return std::nullopt;
    const auto it = commandIds_.find(driverId);
    if (it == commandIds_.end()) return std::nullopt;
    if (!expectedName.empty()) {
        auto d = std::find_if(lastShm_->drivers.begin(), lastShm_->drivers.end(),
            [&](const DriverInfo& row) { return row.id == driverId; });
        if (d == lastShm_->drivers.end() || d->name != expectedName) return std::nullopt;
    }
    return it->second;
}

bool HybridReader::canFocusDriver(int driverId, const std::string& expectedName) const {
    return resolveCommandId(driverId, expectedName).has_value();
}
std::string HybridReader::getDriverIdentity(int driverId) const {
    if (!lastShm_) return {};
    const auto d = std::find_if(lastShm_->drivers.begin(), lastShm_->drivers.end(),
        [&](const DriverInfo& row) { return row.id == driverId; });
    return d != lastShm_->drivers.end() ? d->name : std::string{};
}
bool HybridReader::supportsReplay() const {
    return usesIndependentIncidentSamples() ? restFresh() : (rest_ && rest_->isConnected());
}
bool HybridReader::sendCameraCommand(int cameraId, int driverId) {
    const auto target = resolveCommandId(driverId);
    return target && rest_->sendCameraCommand(cameraId, *target);
}
bool HybridReader::focusDriver(int slotId) {
    const auto target = resolveCommandId(slotId);
    return target && rest_->focusDriver(*target);
}
bool HybridReader::focusCamera(int cameraType, int trackSideGroup, int shouldAdvance) {
    return rest_ && rest_->focusCamera(cameraType, trackSideGroup, shouldAdvance);
}
bool HybridReader::toggleReplayMode() {
    // Do not freshness-gate recovery: return-to-live must remain possible.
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
