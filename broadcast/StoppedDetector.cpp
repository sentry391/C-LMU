#include "StoppedDetector.h"
#include "IncidentConfig.h"

std::optional<Incident> StoppedDetector::detect(int driverId, const DriverInfo& current,
                                                CarHistory& history, const GameState& state)
{
    if (current.isPitting || current.status == DriverStatus::PIT ||
        current.inGarageStall || current.pitState > 0) {
        states_[driverId] = State{};
        return std::nullopt;
    }

    auto& st = states_[driverId];

    if (current.speed >= IncidentConfig::StoppedSpeed ||
        current.status != DriverStatus::RUNNING) {
        st.since = 0.0f;
        st.reported = false;
        return std::nullopt;
    }

    if (st.since == 0.0f)
        st.since = state.gameTime;

    float elapsed = state.gameTime - st.since;
    if (elapsed < IncidentConfig::StoppedDuration || st.reported)
        return std::nullopt;

    st.reported = true;

    Incident inc;
    inc.type = IncidentType::STOPPED;
    inc.driverId = driverId;
    inc.gameTime = st.since;
    inc.magnitude = IncidentConfig::StoppedMagnitude;
    inc.active = true;
    inc.worldPos = current.worldPos;
    inc.description = "Stopped on track";

    return inc;
}