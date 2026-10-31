#include "StoppedCarDetector.h"
#include "IncidentConfig.h"
#include <cmath>
#include <cstdio>

std::optional<Incident> StoppedCarDetector::detect(int driverId, const DriverInfo& current, CarHistory& hist, const GameState& state) {
    if (state.gameTime - hist.lastCrashTime < minInterval_) return std::nullopt;

    auto inc = checkStoppedOnTrack(driverId, current, hist, state);
    if (inc) return inc;

    inc = checkFrozenPosition(driverId, current, hist, state);
    if (inc) return inc;

    return std::nullopt;
}

std::optional<Incident> StoppedCarDetector::checkStoppedOnTrack(int id, const DriverInfo& current, CarHistory& hist, const GameState& state) {
    if (current.isPitting || current.status == DriverStatus::PIT ||
        current.inGarageStall || current.pitState > 0) return std::nullopt;
    if (current.lapsCompleted > hist.lastLaps) return std::nullopt;
    if (hist.lastTrackPos > 100.0f && current.lapDistance + 100.0f < hist.lastTrackPos) return std::nullopt;

    if (current.speed < IncidentConfig::StoppedCarSpeed && current.status == DriverStatus::RUNNING) {
        if (hist.reportedStopped) return std::nullopt;

        if (hist.stoppedTimerStart == 0.0f)
            hist.stoppedTimerStart = state.gameTime;

        hist.stoppedTime = state.gameTime - hist.stoppedTimerStart;
        if (hist.stoppedTime >= IncidentConfig::StoppedCarDuration) {
            hist.stoppedTimerStart = 0.0f;
            hist.stoppedTime = 0.0f;
            hist.reportedStopped = true;
            Incident inc;
            inc.type = IncidentType::STOPPED;
            inc.driverId = id;
            float earliest = -1.0f;
            for (int i = static_cast<int>(hist.snapshots.size()) - 1; i >= 0; --i) {
                if (hist.snapshots[i].speed < IncidentConfig::StoppedCarSpeed) {
                    earliest = hist.snapshots[i].gameTime;
                } else {
                    break;
                }
            }
            inc.gameTime = (earliest > 0.0f) ? earliest : (state.gameTime - 1.0f);
            hist.lastCrashTime = inc.gameTime;
            inc.description = "Stopped on track";
            inc.magnitude = 0.5f;
            inc.active = true;
            inc.worldPos = current.worldPos;
            return inc;
        }
    } else {
        hist.stoppedTimerStart = 0.0f;
        hist.stoppedTime = 0.0f;
        hist.reportedStopped = false;
    }

    return std::nullopt;
}

std::optional<Incident> StoppedCarDetector::checkFrozenPosition(int id, const DriverInfo& current, CarHistory& hist, const GameState& state) {
    if (hist.lastTrackPos > 0 && current.status == DriverStatus::RUNNING && !current.isPitting) {
        float trackDelta = std::abs(current.lapDistance - hist.frozenTrackPos);
        if (trackDelta < IncidentConfig::StoppedCarFrozenTrackDelta && current.speed > 0.0f) {
            // Accumulate real elapsed game time instead of a hard-coded 0.02 s
            // per frame (that assumed 50 Hz and skewed at other frame rates).
            if (hist.frozenSince <= 0.0f) hist.frozenSince = state.gameTime;
            hist.frozenTime = state.gameTime - hist.frozenSince;
            if (hist.frozenTime >= IncidentConfig::StoppedCarFrozenSeconds) {
                hist.frozenTime = 0.0f;
                hist.frozenSince = 0.0f;
                Incident inc;
                inc.type = IncidentType::STOPPED;
                inc.driverId = id;
                float earliest = -1.0f;
                for (int i = static_cast<int>(hist.snapshots.size()) - 1; i >= 0; --i) {
                    if (std::abs(hist.snapshots[i].gapLeader - current.gapLeader) < 0.5f) {
                        earliest = hist.snapshots[i].gameTime;
                    } else {
                        break;
                    }
                }
                inc.gameTime = (earliest > 0.0f) ? earliest : (state.gameTime - 1.0f);
                hist.lastCrashTime = inc.gameTime;
                inc.description = "Stuck on track";
                inc.magnitude = 0.5f;
                inc.active = true;
                inc.worldPos = current.worldPos;
                return inc;
            }
        } else {
            hist.frozenTime = 0.0f;
            hist.frozenSince = 0.0f;
            hist.frozenTrackPos = current.lapDistance;
        }
    }
    return std::nullopt;
}
