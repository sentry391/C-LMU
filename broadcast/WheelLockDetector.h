#pragma once
#include "IDetector.h"
#include <unordered_map>

// WheelLockDetector (v2).
//
// Compares each wheel's rotation (mWheel[i].mRotation, rad/s) against the
// vehicle speed. When one or more wheels are spinning far slower than the
// vehicle during a braking phase, the wheel is (likely) locked. Detects
// lock-ups, flat-spotted tyres and extreme braking events using only official
// SDK fields. Debounce prevents re-reporting a single long brake zone.
class WheelLockDetector : public IDetector {
public:
    WheelLockDetector() = default;
    std::optional<Incident> detect(int driverId, const DriverInfo& current,
                                   CarHistory& history, const GameState& state) override;
    const char* name() const override { return "WheelLockDetector"; }
    void reset() override { states_.clear(); }
    void resetDriver(int driverId) override { states_.erase(driverId); }

private:
    struct LockState {
        float lastReportTime = -999.0f;
    };
    std::unordered_map<int, LockState> states_;
};
