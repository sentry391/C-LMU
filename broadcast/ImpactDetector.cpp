#include "ImpactDetector.h"
#include "IncidentConfig.h"
#include <cmath>
#include <cstdio>

std::optional<Incident> ImpactDetector::detect(int driverId, const DriverInfo& current,
                                               CarHistory& history, const GameState& state)
{
    // Rely exclusively on the SDK impact signal; if there's no impact at all,
    // there is nothing to detect.
    if (!current.hasImpact) return std::nullopt;
    double magnitude = current.lastImpactMagnitude;
    if (magnitude < IncidentConfig::ImpactMinMagnitude) return std::nullopt;

    // Hysteresis: ignore repeated reports of the same impact ET. The SDK keeps
    // the latest impact's ET; a strictly NEWER ET is a different, later impact
    // and must never be swallowed just because it falls inside the window
    // (e.g. a crash right after the green flag, back-to-back T1 hits).
    auto it = lastSeenET_.find(driverId);
    if (it != lastSeenET_.end() &&
        current.lastImpactET <= it->second &&
        std::abs(current.lastImpactET - it->second) < IncidentConfig::ImpactHysteresisSeconds) {
        return std::nullopt;
    }
    lastSeenET_[driverId] = current.lastImpactET;

    // Classify severity by magnitude (G).
    Severity sev = Severity::LIGHT;
    const char* sevLabel = "Light";
    if (magnitude >= IncidentConfig::ImpactSevereMax) {
        sev = Severity::CRITICAL; sevLabel = "Critical";
    } else if (magnitude >= IncidentConfig::ImpactModerateMax) {
        sev = Severity::SEVERE; sevLabel = "Severe";
    } else if (magnitude >= IncidentConfig::ImpactLightMax) {
        sev = Severity::MODERATE; sevLabel = "Moderate";
    }

    Incident inc;
    inc.type = IncidentType::IMPACT;
    inc.severity = sev;
    inc.driverId = driverId;
    // Use the sim ET of the impact (same session clock as state.gameTime);
    // guard against a wild back-date/future report (pause / replay / stale ET)
    // so the event never lands outside the current session window (L12).
    float ts = (current.lastImpactET > 0.0)
        ? static_cast<float>(current.lastImpactET)
        : state.gameTime;
    if (current.lastImpactET > 0.0 &&
        (ts < state.gameTime - 10.0f || ts > state.gameTime + 10.0f))
        ts = state.gameTime;
    inc.gameTime = ts;
    inc.magnitude = static_cast<float>(magnitude);
    inc.worldPos = current.lastImpactPos;
    inc.active = true;

    char buf[96];
    snprintf(buf, sizeof(buf), "[%s] Impact: %.1fG", sevLabel, magnitude);
    inc.description = buf;

    history.lastCrashTime = inc.gameTime;
    return inc;
}
