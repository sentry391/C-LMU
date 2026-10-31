#pragma once
#include "IDetector.h"
#include <unordered_map>

// DamageDetector (primary event: DamageEvent).
//
// Responsible only for the CAR BODY state, using mDentSeverity[] and mDetached.
// It is a secondary event: it can modify an incident but never defines the
// primary category by itself.
class DamageDetector : public IDetector {
public:
    std::optional<Incident> detect(int driverId, const DriverInfo& current,
                                   CarHistory& history, const GameState& state) override;
    const char* name() const override { return "DamageDetector"; }
    void reset() override { states_.clear(); }
    void resetDriver(int driverId) override { states_.erase(driverId); }

private:
    struct State {
        // -999 sentinel: gameTime may legitimately be 0.0, so distinguish
        // "never reported" from a first report at session zero (L10/L11).
        float lastReportTime = -999.0f;
    };
    std::unordered_map<int, State> states_;
};