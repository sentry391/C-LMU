#include "SuddenStopDetector.h"
#include "IncidentConfig.h"
#include <cmath>
#include <cstdio>

std::optional<Incident> SuddenStopDetector::detect(int driverId, const DriverInfo& current, CarHistory& hist, const GameState& state) {
    auto resetCandidate = [&] {
        hist.suddenStopCount = 0;
        hist.suddenStopSince = -1.0f;
        hist.suddenStopLastSample = -1.0f;
    };
    if (state.gameTime - hist.lastCrashTime < minInterval_ ||
        current.isPitting || current.status == DriverStatus::PIT ||
        current.inGarageStall || current.pitState > 0 ||
        (hist.lastLaps > 0 && current.lapsCompleted > hist.lastLaps) ||
        (hist.lastTrackPos > 100.0f && current.lapDistance + 100.0f < hist.lastTrackPos) ||
        state.isFullCourseYellow || state.isSafetyCar ||
        hist.lastIsFullCourseYellow || hist.lastIsSafetyCar) {
        resetCandidate();
        stoppedSince_.erase(driverId);
        return std::nullopt;
    }

    const float dropThreshold = IncidentConfig::SuddenStopDropThreshold;
    const float peakResetSpeed = IncidentConfig::SuddenStopPeakResetSpeed;
    const float stoppedMax = IncidentConfig::SuddenStopStoppedMax;

    // Track how long the car has been effectively stopped (speed based,
    // maintained here because StoppedCarDetector is no longer registered). The
    // per-driver map value starts at -999 (sentinel), keeping a stop that begins
    // at gameTime == 0.0 distinguishable from "never stopped" (L11).
    float& stopped = stoppedSince_.try_emplace(driverId, -999.0f).first->second;
    if (current.speed < IncidentConfig::StoppedSpeed) {
        if (stopped < 0.0f) stopped = state.gameTime;
    } else {
        stopped = -999.0f;
    }

    // Restart the peak if stale or the car picks up speed again.
    if (state.gameTime - hist.peakSpeedTime > IncidentConfig::SuddenStopPeakTimeout)
        hist.peakSpeed = 0.0f;
    if (current.speed > hist.peakSpeed && current.speed > peakResetSpeed) {
        hist.peakSpeed = current.speed;
        hist.peakSpeedTime = state.gameTime;
    }
    // Extra peak tracking from the original detector: a car that regains speed
    // while already fast refreshes the peak used for the drop comparison.
    if (current.speed > peakResetSpeed && current.speed > hist.lastSpeed) {
        hist.peakSpeed = current.speed;
        hist.peakSpeedTime = state.gameTime;
    }

    // A genuine accident is an abrupt slowdown from a recent racing peak down to
    // a near-stop. Requiring current.speed <= STOPPED_MAX (not just "a bit below
    // the peak") is what rejects kerb/grass touches and normal braking zones.
    float drop = hist.peakSpeed - current.speed;
    if (drop < dropThreshold || current.speed > stoppedMax) {
        resetCandidate();
        return std::nullopt;
    }

    // Preserve the old 10 Hz confirmation duration at higher sample rates.
    // Repeated telemetry publishes at the same scoring ET cannot count as
    // independent elapsed time.
    if (hist.suddenStopSince < 0.0f || state.gameTime < hist.suddenStopLastSample)
        resetCandidate();
    if (hist.suddenStopSince < 0.0f) hist.suddenStopSince = state.gameTime;
    if (state.gameTime > hist.suddenStopLastSample) {
        ++hist.suddenStopCount;
        hist.suddenStopLastSample = state.gameTime;
    }
    if (hist.suddenStopCount < IncidentConfig::SuddenStopConfirmFrames ||
        state.gameTime - hist.suddenStopSince < IncidentConfig::SuddenStopConfirmSeconds)
        return std::nullopt;

    // Corroborate it was a real crash (original 2 Aug approach): an impact
    // signature or accumulated crash damage, or the car being effectively
    // parked. KERB/GRASS/light touches rarely reach here and carry no damage,
    // so they are rejected.
    bool hasCrashEvidence = current.hasImpact ||
        current.damageAccumulatedImpact > IncidentConfig::ImpactMinMagnitude ||
        current.hasDetachedParts;
    bool effectivelyStopped = current.speed < IncidentConfig::StoppedSpeed &&
        (state.gameTime - stopped) >= IncidentConfig::MechStoppedSeconds;
    if (!hasCrashEvidence && !effectivelyStopped)
        return std::nullopt;

    Incident inc;
    inc.type = IncidentType::ACCIDENT;
    inc.driverId = driverId;
    float earliest = scanHistoryForEarliest(hist.snapshots, dropThreshold, 2);
    inc.gameTime = (earliest > 0.0f) ? earliest : (state.gameTime - 1.0f);
    hist.lastCrashTime = inc.gameTime;
    char buf[64];
    snprintf(buf, sizeof(buf), "Accident: speed drop %.0f -> %.0f km/h", hist.peakSpeed, current.speed);
    inc.description = buf;
    // Magnitude maps the speed-dropping STOP onto the same G-severity scale the
    // classifier uses (ImpactSevereMax=2.0 -> CRITICAL, ImpactModerateMax=1.0 ->
    // SEVERE, ...). A 300 km/h stop from racing speed is as severe as a 2.5G
    // impact and must read CRITICAL, not be capped at SEVERE as peakSpeed/200.
    inc.magnitude = (hist.peakSpeed >= 240.0f) ? 2.5f
                  : (hist.peakSpeed >= 120.0f) ? 1.5f
                  : (hist.peakSpeed >= 80.0f)  ? 0.7f
                  : 0.4f;
    inc.active = true;
    inc.worldPos = current.worldPos;

    // Reset peak + counter so the same stop isn't re-triggered next frame.
    hist.peakSpeed = 0.0f;
    resetCandidate();
    stopped = -999.0f;
    return inc;
}