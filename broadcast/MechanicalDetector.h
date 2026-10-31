#pragma once
#include "IDetector.h"
#include <unordered_map>

// MechanicalDetector (primary event: MechanicalEvent).
//
// Generates MECHANICAL events ONLY when a breakdown symptom is present and there
// is NO recent ImpactEvent (the "recent impact" window is enforced by the
// IncidentClassifier, which keeps per-car impact history). Symptoms: detached
// part, extremely slow car, persistent loss of performance. It never fires on a
// crash signature.
class MechanicalDetector : public IDetector {
public:
    std::optional<Incident> detect(int driverId, const DriverInfo& current,
                                   CarHistory& history, const GameState& state) override;
    const char* name() const override { return "MechanicalDetector"; }
    void reset() override { states_.clear(); }
    void resetDriver(int driverId) override { states_.erase(driverId); }

private:
    struct State {
        // -999 sentinels: gameTime may legitimately be 0.0, so "unset" must not
        // collide with a stop that starts exactly at session zero (L10/L11).
        float slowSince = -999.0f;
        float lastReportTime = -999.0f;
        bool hadRacingSpeed = false; // car reached racing speed at least once
    };
    std::unordered_map<int, State> states_;
};