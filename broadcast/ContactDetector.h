#pragma once
#include "IDetector.h"
#include <unordered_map>

// ContactDetector.
//
// Correlates SDK impacts (mLastImpactET) across cars: when two or more cars
// report an impact within a small time window and close spatial proximity, the
// event is classified as IMPACT with the involved drivers listed (multi-car),
// rather than a single impact against scenery.
class ContactDetector : public IDetector {
public:
    ContactDetector() = default;
    std::optional<Incident> detect(int driverId, const DriverInfo& current,
                                   CarHistory& history, const GameState& state) override;
    const char* name() const override { return "ContactDetector"; }
    void reset() override { lastImpact_.clear(); }
    void resetDriver(int driverId) override { lastImpact_.erase(driverId); }

private:
    struct ImpactFrame {
        int driverId = -1;
        // -1 = "never impacted yet" sentinel: keeps an impact at ET exactly
        // 0.0 distinguishable from an uninitialized frame (L34).
        double et = -1.0;
        double magnitude = 0.0;
        Vector3 pos;
    };
    std::unordered_map<int, ImpactFrame> lastImpact_;
};
