#pragma once
#include "IDetector.h"
#include <unordered_map>

// SurfaceDetector (primary event: SurfaceEvent).
//
// Emits an OFF_TRACK primary event based exclusively on the four wheel contact
// patches (mSurfaceType per wheel). It never uses GPS position, spline,
// distance or speed. RUMBLE_STRIP (kerb) touches are NOT treated as off-track,
// so tapping a piano is ignored. It only classifies once the off-surface (grass/
// dirt/gravel) state has been sustained for a configurable debounce.
class SurfaceDetector : public IDetector {
public:
    std::optional<Incident> detect(int driverId, const DriverInfo& current,
                                   CarHistory& history, const GameState& state) override;
    const char* name() const override { return "SurfaceDetector"; }
    void reset() override { states_.clear(); }
    void resetDriver(int driverId) override { states_.erase(driverId); }

private:
    struct State {
        float offSince = 0.0f;      // gameTime the car first went off-surface
        bool reported = false;
        float reportTime = 0.0f;
    };
    std::unordered_map<int, State> states_;
};