#include "ContactDetector.h"
#include "IncidentConfig.h"
#include <cmath>
#include <cstdio>

std::optional<Incident> ContactDetector::detect(int driverId, const DriverInfo& current,
                                                CarHistory& history, const GameState& state)
{
    if (!current.hasImpact) return std::nullopt;
    double mag = current.lastImpactMagnitude;
    if (mag < IncidentConfig::ImpactMinMagnitude) return std::nullopt;

    // Register this car's impact for correlation.
    ImpactFrame frame;
    frame.driverId = driverId;
    frame.et = current.lastImpactET;
    frame.magnitude = mag;
    frame.pos = current.lastImpactPos;

    auto& mine = lastImpact_[driverId];
    bool isNew = (mine.et < 0.0) ||
                 std::abs(mine.et - current.lastImpactET) > IncidentConfig::ImpactHysteresisSeconds;
    mine = frame;

    if (!isNew) return std::nullopt;

    // Look for another car that impacted at ~the same time and location.
    for (const auto& kv : lastImpact_) {
        const auto& other = kv.second;
        if (other.driverId == driverId) continue;
        if (other.et < 0.0) continue;
        if (std::abs(other.et - frame.et) > IncidentConfig::ImpactCorrelationWindow) continue;
        // Two cars reporting an impact within the correlation window is the
        // car-contact evidence itself; the spatial check only tightens it when
        // the SDK provided impact coordinates (animations that never fill
        // mLastImpactPos still correlate on time).
        if (lengthSq(frame.pos) > 1.0f && lengthSq(other.pos) > 1.0f &&
            length(frame.pos - other.pos) > IncidentConfig::GroupingDistanceMeters) continue;

        // Severity must match ImpactDetector's magnitude-driven scale (0.2 G is
        // LIGHT, not MODERATE) (L26).
        Severity sev = Severity::LIGHT;
        if (mag >= IncidentConfig::ImpactSevereMax) sev = Severity::CRITICAL;
        else if (mag >= IncidentConfig::ImpactModerateMax) sev = Severity::SEVERE;
        else if (mag >= IncidentConfig::ImpactLightMax) sev = Severity::MODERATE;

        Incident inc;
        inc.type = IncidentType::IMPACT;
        inc.severity = sev;
        inc.driverId = driverId;
        inc.gameTime = static_cast<float>(frame.et > 0.0 ? frame.et : state.gameTime);
        inc.magnitude = static_cast<float>(mag);
        inc.active = true;
        inc.worldPos = frame.pos;
        inc.involvedDrivers.push_back(other.driverId);

        char buf[96];
        snprintf(buf, sizeof(buf), "Car contact with #%d: %.1fG", other.driverId, mag);
        inc.description = buf;

        history.lastCrashTime = inc.gameTime;
        return inc;
    }

    return std::nullopt;
}
