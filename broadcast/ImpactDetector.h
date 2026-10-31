#pragma once
#include "IDetector.h"
#include <unordered_map>

// ImpactDetector (v2).
//
// Uses the official SDK impact fields (mLastImpactET / mLastImpactMagnitude /
// mLastImpactPos) instead of inferring impact from speed loss. Each new impact
// is classified by magnitude into light / moderate / severe / critical, and a
// hysteresis guard prevents a single crash from being reported repeatedly as
// consecutive "new" impacts (same ET window).
class ImpactDetector : public IDetector {
public:
    ImpactDetector() = default;
    std::optional<Incident> detect(int driverId, const DriverInfo& current,
                                   CarHistory& history, const GameState& state) override;
    const char* name() const override { return "ImpactDetector"; }
    void reset() override { lastSeenET_.clear(); }
    void resetDriver(int driverId) override { lastSeenET_.erase(driverId); }

private:
    // lastImpactET last seen per driver (hysteresis dedup).
    std::unordered_map<int, double> lastSeenET_;
};
