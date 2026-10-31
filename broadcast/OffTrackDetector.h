#pragma once
#include "IDetector.h"
#include "SurfaceDetector.h"

// OffTrackDetector (v2, LEGACY).
//
// Historical frame-based off-track detector. Functionally superseded by
// SurfaceDetector (time-based debounce, spec 17). Kept as a thin delegate so
// registering it AND SurfaceDetector cannot ever produce two differently
// parameterized OFF_TRACK streams: both share identical timing, labels and
// magnitudes. Prefer SurfaceDetector in production (Application.cpp registers
// it); this class exists for the test suite.
class OffTrackDetector : public IDetector {
public:
    OffTrackDetector() = default;
    std::optional<Incident> detect(int driverId, const DriverInfo& current,
                                   CarHistory& history, const GameState& state) override;
    const char* name() const override { return "OffTrackDetector"; }
    void reset() override { surface_.reset(); }
    void resetDriver(int driverId) override { surface_.resetDriver(driverId); }

private:
    SurfaceDetector surface_;
};