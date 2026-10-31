#pragma once
#include "data/types.h"

// Incident Score Engine (v2).
//
// Replaces the simple rule-based severity classification with a weighted
// numeric score in the range 0-100. Each detector still emits its own type;
// the score engine combines magnitude, damage, detachment, off-track,
// stopping, spin, wheel lock and track-blocking contributions using the
// configurable weights in IncidentConfig.h.
//
// It also produces a replay priority (0-100) that downstream systems (e.g.
// ReplayManager) can use to decide which incident deserves a replay first.

struct IncidentScoreResult {
    float score = 0.0f;           // 0-100
    Severity severity = Severity::LIGHT;
    float replayPriority = 0.0f;  // 0-100
};

class IncidentScoreEngine {
public:
    IncidentScoreEngine() = default;

    // Compute score/severity/priority for an incident. `driver` is optional;
    // when present, the engine pulls damage & detached state from the SDK data.
    IncidentScoreResult evaluate(const Incident& inc,
                                 const DriverInfo* driver,
                                 const GameState& state) const;

    static const char* scoreLabel(float score);
    static float magnitudeToScore(float magnitude);
    static float severityToPriority(IncidentType type, Severity sev, bool multiCar);
};
