#pragma once
#include "IDetector.h"
#include <unordered_map>

// StoppedDetector (primary event: StoppedEvent).
//
// Detects ONLY that a vehicle is stopped, for how long and where. It never
// classifies. The event is used by the classifier as a modifier / corroboration
// (e.g. an accident the car is standing, a mechanical failure that immobilised
// the car), never as a primary category on its own.
class StoppedDetector : public IDetector {
public:
    std::optional<Incident> detect(int driverId, const DriverInfo& current,
                                   CarHistory& history, const GameState& state) override;
    const char* name() const override { return "StoppedDetector"; }
    void reset() override { states_.clear(); }
    void resetDriver(int driverId) override { states_.erase(driverId); }

private:
    struct State {
        float since = 0.0f;
        bool reported = false;
    };
    std::unordered_map<int, State> states_;
};