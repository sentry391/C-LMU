#include "IncidentScoreEngine.h"
#include "IncidentConfig.h"
#include <algorithm>
#include <cmath>

namespace {
    inline float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
}

IncidentScoreResult IncidentScoreEngine::evaluate(const Incident& inc,
                                                  const DriverInfo* driver,
                                                  const GameState& state) const
{
    IncidentScoreResult result;

    // Damage / detached / dent contributions come from official SDK fields.
    float damageFactor = 0.0f;
    float detachedFactor = 0.0f;
    if (driver) {
        // Current body damage (dent severity now), NOT the session-aggregated
        // impact sum: damageAccumulatedImpact is monotonic (SDK magnitudes reach
        // hundreds) and would saturate the score for every later contact after a
        // single previous crash.
        float dentMax = 0.0f;
        for (uint8_t v : driver->dentSeverity)
            if (static_cast<float>(v) > dentMax) dentMax = static_cast<float>(v);
        damageFactor = clamp01(dentMax / static_cast<float>(IncidentConfig::DamageDentSevere));
        detachedFactor = driver->hasDetachedParts ? 1.0f : 0.0f;
        if (!detachedFactor) {
            for (bool d : driver->wheelDetached) {
                if (d) { detachedFactor = 1.0f; break; }
            }
        }
    }

    // Track blocking: stationary car (or very slow) outside pits on the racing line.
    float blockedFactor = 0.0f;
    if (driver && driver->speed < IncidentConfig::MechStoppedSpeed &&
        !driver->isPitting && driver->status == DriverStatus::RUNNING) {
        blockedFactor = 1.0f;
    }

    float stoppedFactor = 0.0f;
    // (L23) stopped/spin/off-track/wheel-lock factors are unreachable in the
    // production pipeline: the classifier only ever emits the single ACCIDENT
    // category, so the type-specific factors below can never be non-zero. The
    // weights they used to feed (ScoreWeightStopped/Spin/OffTrack/WheelLock)
    // remain in IncidentConfig for the historical scoring design.

    // Impact magnitude -> [0,1] using a log-ish mapping (SDK magnitudes are G).
    float impactFactor = magnitudeToScore(inc.magnitude);

    // Weighted sum (each contribution scaled to ~[0,1], sum of weights = 1).
    float totalWeight = IncidentConfig::ScoreWeightImpact +
                        IncidentConfig::ScoreWeightDamage +
                        IncidentConfig::ScoreWeightDetached +
                        IncidentConfig::ScoreWeightOffTrack +
                        IncidentConfig::ScoreWeightStopped +
                        IncidentConfig::ScoreWeightSpin +
                        IncidentConfig::ScoreWeightWheelLock +
                        IncidentConfig::ScoreWeightTrackBlocking;

    float weighted = 0.0f;
    weighted += impactFactor          * IncidentConfig::ScoreWeightImpact;
    weighted += damageFactor          * IncidentConfig::ScoreWeightDamage;
    weighted += detachedFactor        * IncidentConfig::ScoreWeightDetached;
    weighted += blockedFactor         * IncidentConfig::ScoreWeightTrackBlocking;
    if (totalWeight > 0.0f) weighted /= totalWeight;

    // Base from magnitude is already covered; convert to 0-100 with a floor so
    // a light contact still reads as a minor event.
    float score = weighted * 100.0f;

    // Multi-car involvement raises the score (per-car aggregation happens later,
    // but a flagged multi-car incident is always notable). (L23: the old
    // MECHANICAL score floor was unreachable — nothing emits mechanical as a
    // public type.)
    if (!inc.involvedDrivers.empty()) {
        score = std::max(score, 50.0f);
    }

    result.score = std::clamp(score, 0.0f, 100.0f);

    // Severity mapping. For the single public type (ACCIDENT) the severity is
    // magnitude-driven using the existing impact thresholds, so the four
    // broadcast severities read as ACCIDENT_LEVE/_MEDIO/_FUERTE/_MUY_FUERTE.
    // All other types (evidence/internal) keep the score-based mapping.
    if (inc.type == IncidentType::ACCIDENT) {
        if (inc.magnitude >= static_cast<float>(IncidentConfig::ImpactSevereMax))
            result.severity = Severity::CRITICAL;   // ACCIDENT_MUY_FUERTE
        else if (inc.magnitude >= static_cast<float>(IncidentConfig::ImpactModerateMax))
            result.severity = Severity::SEVERE;     // ACCIDENT_FUERTE
        else if (inc.magnitude >= static_cast<float>(IncidentConfig::ImpactLightMax))
            result.severity = Severity::MODERATE;   // ACCIDENT_MEDIO
        else
            result.severity = Severity::LIGHT;      // ACCIDENT_LEVE
    } else if (result.score >= IncidentConfig::ScoreSevereMax) {
        result.severity = Severity::CRITICAL;
    } else if (result.score >= IncidentConfig::ScoreAccidentMax) {
        result.severity = Severity::SEVERE;
    } else if (result.score >= IncidentConfig::ScoreIncidentMax) {
        result.severity = Severity::MODERATE;
    } else {
        result.severity = Severity::LIGHT;
    }

    // Replay priority.
    result.replayPriority = severityToPriority(inc.type, result.severity,
                                               !inc.involvedDrivers.empty());
    return result;
}

const char* IncidentScoreEngine::scoreLabel(float score) {
    if (score >= IncidentConfig::ScoreSevereMax) return "Critical accident";
    if (score >= IncidentConfig::ScoreAccidentMax) return "Severe accident";
    if (score >= IncidentConfig::ScoreIncidentMax) return "Accident";
    if (score >= IncidentConfig::ScoreMinorMax) return "Incident";
    return "Minor event";
}

float IncidentScoreEngine::magnitudeToScore(float magnitude) {
    if (magnitude <= 0.0f) return 0.0f;
    // 0 -> 0, ~2G -> 1.0
    return clamp01(magnitude / static_cast<float>(IncidentConfig::ImpactSevereMax));
}

float IncidentScoreEngine::severityToPriority(IncidentType type, Severity sev, bool multiCar) {
    // Replay priority tiers (spec 31): an accident's priority is set by its
    // severity (Critical 95 >= Major/SEVERE 90 >= Moderate/Accident 80 >=
    // Light/Minor 20), spin is fixed at 70, an excursion/off-track is 60 while a
    // simple off-track is 40, mechanical is 30, wheel-lock 20, pit-stop 25.
    if (multiCar) return IncidentConfig::ReplayPriorityMultiCar;

    switch (type) {
        case IncidentType::SPIN:
            return IncidentConfig::ReplayPrioritySpin;
        case IncidentType::OFF_TRACK:
            if (sev == Severity::SEVERE || sev == Severity::CRITICAL)
                return IncidentConfig::ReplayPriorityMajorOffTrack;
            return IncidentConfig::ReplayPriorityOffTrack;
        case IncidentType::MECHANICAL:
        case IncidentType::SLOW_CAR:
            return IncidentConfig::ReplayPriorityMechanical;
        case IncidentType::WHEEL_LOCK:
            return IncidentConfig::ReplayPriorityWheelLock;
        case IncidentType::PIT_STOP:
            return IncidentConfig::ReplayPriorityPit;
        default:
            break;
    }

    // Accidents and impacts: severity-driven class.
    switch (sev) {
        case Severity::CRITICAL: return IncidentConfig::ReplayPriorityCritical;
        case Severity::SEVERE:   return IncidentConfig::ReplayPriorityMajor;
        case Severity::MODERATE: return IncidentConfig::ReplayPriorityAccident;
        default:                 return IncidentConfig::ReplayPriorityMinor;
    }
}
