#pragma once
#include "data/types.h"
#include <vector>

struct Snapshot {
    float gameTime = 0.0f;
    float speed = 0.0f;
    int position = 0;
    float gapLeader = 0.0f;
};

struct CarHistory {
    int lastPosition = 0;
    float lastGapLeader = 0.0f;
    float lastGapNext = 0.0f;
    float lastSpeed = 0.0f;
    int lastLaps = 0;
    // Cross-detector quarantine: only ever written by detectors that proved a
    // real crash (Impact/Contact/SuddenStop/StoppedCar). Evidence-only
    // detectors (off-track, spin, damage, wheel-lock...) must NOT touch it, or
    // a routine off-track that the classifier discards would silence genuine
    // ACCIDENTs for the whole min-interval window.
    float lastCrashTime = -999.0f;
    float lastTrackPos = 0.0f;
    int suddenStopCount = 0;
    float suddenStopSince = -1.0f;
    float suddenStopLastSample = -1.0f;
    float peakSpeed = 0.0f;
    float peakSpeedTime = 0.0f;
    float stoppedTime = 0.0f;
    float stoppedTimerStart = 0.0f;
    float frozenTrackPos = 0.0f;
    float frozenTime = 0.0f;
    float frozenSince = 0.0f;   // gameTime when the frozen-period started
    DriverStatus lastStatus = DriverStatus::UNKNOWN;
    int lastPenaltyCount = 0;
    std::string lastPenaltyType;
    bool lastIsFullCourseYellow = false;
    bool lastIsYellowFlag = false;
    bool lastIsSafetyCar = false;
    bool reportedStopped = false;
    std::vector<Snapshot> snapshots;
};

inline float scanHistoryForEarliest(const std::vector<Snapshot>& snapshots, float threshold, int type) {
    if (snapshots.size() < 2) return -1.0f;
    if (threshold <= 0.0f) return -1.0f;
    for (size_t i = 0; i + 1 < snapshots.size(); ++i) {
        const auto& prev = snapshots[i];
        const auto& next = snapshots[i + 1];
        float value = 0.0f;
        switch (type) {
            case 0: value = static_cast<float>(next.position - prev.position); break;
            case 1: value = next.gapLeader - prev.gapLeader; break;
            case 2: value = prev.speed - next.speed; break;
            default: return -1.0f; // unknown metric: never fabricate a timestamp
        }
        if (value >= threshold) return prev.gameTime;
    }
    return -1.0f;
}
