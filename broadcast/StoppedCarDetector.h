#pragma once
#include "IDetector.h"

class StoppedCarDetector : public IDetector {
public:
    StoppedCarDetector(float minInterval = 5.0f) : minInterval_(minInterval) {}
    std::optional<Incident> detect(int driverId, const DriverInfo& current, CarHistory& history, const GameState& state) override;
    const char* name() const override { return "StoppedCarDetector"; }
    void reset() override {}                       // state lives in CarHistory (cleared by IncidentDetector)
private:
    float minInterval_;
    std::optional<Incident> checkStoppedOnTrack(int id, const DriverInfo& current, CarHistory& hist, const GameState& state);
    std::optional<Incident> checkFrozenPosition(int id, const DriverInfo& current, CarHistory& hist, const GameState& state);
};
