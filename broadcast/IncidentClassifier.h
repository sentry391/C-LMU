#pragma once
#include "data/types.h"
#include "IncidentScoreEngine.h"
#include <unordered_map>
#include <vector>

// IncidentClassifier.
//
// The incident system exposes exactly ONE public concept: ACCIDENT, with a
// severity of LIGHT/MODERATE/SEVERE/CRITICAL (ACCIDENT_LEVE/MEDIO/FUERTE/
// MUY_FUERTE). Everything the detectors produce (impact, off-track, spin,
// damage, mechanical, wheel loss, stopped) is treated as EVIDENCE that decides
// whether there is an accident and how severe it is. No other incident type is
// ever emitted: off-track/spin/mechanical/damage without sufficient physical
// evidence produce NOTHING. The recent-impact window and episode cooldown keep
// an ongoing incident from being re-emitted every frame.
class IncidentClassifier {
public:
    // `raw` = every event the detectors produced this frame (any type).
    // Returns one ACCIDENT per car that has sufficient evidence.
    std::vector<Incident> process(std::vector<Incident> raw, const GameState& state);

    void reset() { lastEmit_.clear(); }

    // Clears the per-driver state of a single driver. Called on slot
    // re-occupation (mID reuse) so a new vehicle never inherits the previous
    // occupant's episode cooldown.
    void resetDriver(int driverId) {
        lastEmit_.erase(driverId);
    }

private:
    // Per-car last incident emission (episode cooldown) so an ongoing incident
    // is not re-emitted every frame.
    struct EmitStamp {
        float time = 0.0f;
    };
    std::unordered_map<int, EmitStamp> lastEmit_;

    IncidentScoreEngine scoreEngine_;
};