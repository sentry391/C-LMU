#include "OffTrackDetector.h"

// Legacy v2 detector. All detection logic, debounce timing and severity
// mapping live in SurfaceDetector; this wrapper guarantees that both detectors
// (if ever registered together) emit byte-for-byte identical OFF_TRACK
// incidents, which the classifier then collapses per driver.
std::optional<Incident> OffTrackDetector::detect(int driverId, const DriverInfo& current,
                                                 CarHistory& history, const GameState& state)
{
    return surface_.detect(driverId, current, history, state);
}