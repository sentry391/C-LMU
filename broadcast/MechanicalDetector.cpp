#include "MechanicalDetector.h"
#include "IncidentConfig.h"

std::optional<Incident> MechanicalDetector::detect(int driverId, const DriverInfo& current,
                                                   CarHistory& history, const GameState& state)
{
    // The pre-race grid / formation is NOT a breakdown: cars are legitimately
    // parked (speed 0, RUNNING, not pitting). Never report mechanical there.
    // (In the production pipeline the IncidentDetector already gates on the
    // green phase, but the detector is also exercised standalone in tests, so
    // the guard stays as first-line defence — L28.)
    if (state.racePhase == RacePhase::COUNTDOWN) {
        states_[driverId] = State{};
        return std::nullopt;
    }

    // Under a full-course yellow / safety car every car runs slow on purpose;
    // do not let that accumulate as a "loss of performance".
    if (state.isFullCourseYellow || state.isSafetyCar)
        return std::nullopt;

    if (current.isPitting || current.status == DriverStatus::PIT ||
        current.inGarageStall || current.pitState > 0) {
        states_[driverId] = State{};
        return std::nullopt;
    }
    if (current.status != DriverStatus::RUNNING)
        return std::nullopt;

    auto& st = states_[driverId];

    bool detached = current.hasDetachedParts;
    for (bool w : current.wheelDetached)
        if (w) { detached = true; break; }

    // A slow-drop is only a breakdown symptom if the car was actually racing
    // first (it reached racing speed). A car that never moved (grid, or a
    // reader that cannot tell us the phase) is never "loss of performance".
    if (current.speed >= IncidentConfig::MechanicalRacingSpeed)
        st.hadRacingSpeed = true;

    if (st.hadRacingSpeed && current.speed < IncidentConfig::MechanicalSlowSpeed) {
        if (st.slowSince < 0.0f) st.slowSince = state.gameTime;
    } else {
        st.slowSince = -999.0f;
    }
    bool persistentSlow = st.hadRacingSpeed && st.slowSince >= 0.0f &&
        (state.gameTime - st.slowSince) >= IncidentConfig::MechanicalSlowDuration;

    if (!detached && !persistentSlow)
        return std::nullopt;

    if ((state.gameTime - st.lastReportTime) < IncidentConfig::MechanicalDebounceSeconds)
        return std::nullopt;
    st.lastReportTime = state.gameTime;

    Incident inc;
    inc.type = IncidentType::MECHANICAL;
    inc.driverId = driverId;
    inc.gameTime = state.gameTime;
    inc.magnitude = detached ? IncidentConfig::MechanicalMagnitudeDetached
                             : IncidentConfig::MechanicalMagnitudeSlow;
    inc.active = true;
    inc.worldPos = current.worldPos;
    inc.description = detached ? "Mechanical failure (detached part)"
                               : "Mechanical failure (loss of performance)";

    return inc;
}