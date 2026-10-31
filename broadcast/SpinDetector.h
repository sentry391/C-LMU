#pragma once
#include "IDetector.h"
#include <unordered_map>

// SpinDetector (v2).
//
// Detects spins from the official local rotation (mLocalRot.y -> yaw rate in
// rad/s), heading (mOri -> world yaw) and local velocity. It distinguishes
//   - correction       (small yaw rate, low heading change)
//   - oversteer        (moderate yaw rate)
//   - half spin        (large yaw rate / ~90deg heading change)
//   - full spin        (very large yaw rate / ~260deg heading change)
//   - spin with impact (spin while the SDK reports a fresh impact)
class SpinDetector : public IDetector {
public:
    SpinDetector() = default;
    std::optional<Incident> detect(int driverId, const DriverInfo& current,
                                   CarHistory& history, const GameState& state) override;
    const char* name() const override { return "SpinDetector"; }
    void reset() override { states_.clear(); }
    void resetDriver(int driverId) override { states_.erase(driverId); }

private:
    struct SpinState {
        float lastYaw = 0.0f;
        bool initialized = false;
        float headingAccum = 0.0f;
        float peakYawRate = 0.0f;   // max |yaw rate| during the current episode
        float lastReportTime = -999.0f;
        bool armed = true;          // false once a spin episode has been reported
    };
    std::unordered_map<int, SpinState> states_;
};
