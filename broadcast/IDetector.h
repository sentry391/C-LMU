#pragma once
#include "data/types.h"
#include "CarHistory.h"
#include <optional>

class IDetector {
public:
    virtual ~IDetector() = default;
    virtual std::optional<Incident> detect(int driverId, const DriverInfo& current, CarHistory& history, const GameState& state) = 0;
    virtual const char* name() const = 0;

    // Clears all per-driver internal state. Called by IncidentDetector when the
    // master detection gate transitions to green so that pre-green telemetry
    // (impacts, surface bursts, slow cars...) can never contaminate the first
    // on-track frames (spec 4).
    virtual void reset() {}

    // Clears the per-driver state of a SINGLE driver. Called by IncidentDetector
    // when a slot is re-occupied by a different vehicle (mID reuse), so the new
    // occupant can never inherit the previous occupant's temporary state
    // (impact hysteresis, off-track episodes, damage/mechanical/stopped/spin
    // debounce, classifier episode cooldowns). Default: no-op for detectors
    // without per-driver state.
    virtual void resetDriver(int driverId) {}
};
