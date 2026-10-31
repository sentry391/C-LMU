#include "DamageDetector.h"
#include "IncidentConfig.h"

std::optional<Incident> DamageDetector::detect(int driverId, const DriverInfo& current,
                                               CarHistory& history, const GameState& state)
{
    if (current.isPitting || current.status == DriverStatus::PIT)
        return std::nullopt;

    uint8_t dentMax = 0;
    for (uint8_t v : current.dentSeverity)
        if (v > dentMax) dentMax = v;

    bool detached = current.hasDetachedParts;
    for (bool w : current.wheelDetached)
        if (w) { detached = true; break; }

    if (dentMax < IncidentConfig::DamageDentSevere && !detached)
        return std::nullopt;

    auto& st = states_[driverId];
    if ((state.gameTime - st.lastReportTime) < IncidentConfig::DamageDebounceSeconds)
        return std::nullopt;
    st.lastReportTime = state.gameTime;

    Incident inc;
    inc.type = IncidentType::DAMAGE;
    inc.driverId = driverId;
    inc.gameTime = state.gameTime;
    inc.magnitude = detached ? IncidentConfig::DamageMagnitudeDetached
                             : IncidentConfig::DamageMagnitudeDent;
    inc.active = true;
    inc.worldPos = current.worldPos;
    inc.description = detached ? "Detached part" : "Structural damage";

    return inc;
}