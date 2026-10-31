#pragma once
#include "IDetector.h"
#include <unordered_map>

// SuddenStopDetector is the single source of ACCIDENT events.
//
// It fires when a car reliably decelerates from racing speed to a (near) stop,
// and corroborates that it was a real crash rather than a normal slowdown.
// Corroboration follows the original (2 Aug) approach: an impact signature or
// accumulated crash damage, or the car being effectively stopped for a while.
// A kerb / grass / light-contact touch never produces a big speed drop to a
// stop, and rarely registers accumulated damage, so it is rejected.
class SuddenStopDetector : public IDetector {
public:
    SuddenStopDetector(float minInterval = 10.0f) : minInterval_(minInterval) {}
    std::optional<Incident> detect(int driverId, const DriverInfo& current, CarHistory& history, const GameState& state) override;
    const char* name() const override { return "SuddenStopDetector"; }
    void reset() override { stoppedSince_.clear(); }
    void resetDriver(int driverId) override { stoppedSince_.erase(driverId); }
private:
    float minInterval_;
    // Per-driver continuous time the car has been effectively stopped (speed
    // based, since StoppedCarDetector is no longer registered to feed it).
    std::unordered_map<int, float> stoppedSince_;
};