#include "IncidentDetector.h"
#include "IDetector.h"
#include "IncidentConfig.h"
#include "core/Utils.h"
#include <cmath>
#include <algorithm>
#include <cstdio>

IncidentDetector::IncidentDetector() = default;
IncidentDetector::~IncidentDetector() = default;

void IncidentDetector::addDetector(std::unique_ptr<IDetector> detector) {
    detectors_.push_back(std::move(detector));
}

void IncidentDetector::resetDetectionState() {
    // Clear every per-driver history and every detector's internal timers /
    // hysteresis / references so pre-green telemetry cannot contaminate the
    // first frames after the green flag (spec 4).
    history_.clear();
    for (auto& det : detectors_) det->reset();
    classifier_.reset();
}

void IncidentDetector::invalidateHistory() {
    resetDetectionState();
    graceFrame_ = true;
}

// Returns {} immediately when the session is not on a green flag
// (mGamePhase != 5, per the official SDK — 6 FCY/SC, 0-4 pre-session, 7-9
// stopped/over/paused never open the gate). On the transition into green
// (oldGamePhase != 5 && newGamePhase == 5) it resets all detector state
// (histéresis, debounce, agrupaciones y estados internos) and treats the very
// first green frame as a reference-only frame that emits nothing (spec 3).
std::vector<Incident> IncidentDetector::analyze(const GameState& state) {
    if (state.incidentDiscontinuity || state.gameTime < gameTime_ - 1.0f)
        invalidateHistory();
    gameTime_ = state.gameTime;
    const int phase = state.gamePhase;

    const bool enteredGreen = (lastPhase_ != IncidentConfig::GreenFlagPhase) &&
                              (phase == IncidentConfig::GreenFlagPhase);

    if (firstCall_) {
        firstCall_ = false;
        if (phase != IncidentConfig::GreenFlagPhase) {
            lastPhase_ = phase;
            if (FILE* f = diagLogFileAppend()) {
                std::fprintf(f, "[IncidentDetection] DISABLED - Session not green\n");
                std::fclose(f);
            }
            return {};
        }
    }

    if (enteredGreen) {
        // oldGamePhase != 5 && newGamePhase == 5: clear lastSeenET/histéresis/
        // debounce/agrupaciones/estados internos so grid & formation telemetry
        // can never leak incidents into the race.
        resetDetectionState();
        graceFrame_ = true;
        if (FILE* f = diagLogFileAppend()) {
            std::fprintf(f, "[IncidentDetection] ENABLED - Green flag\n");
            std::fprintf(f, "[IncidentDetection] RESET - Green flag transition\n");
            std::fclose(f);
        }
    } else if (lastPhase_ == IncidentConfig::GreenFlagPhase &&
               phase != IncidentConfig::GreenFlagPhase) {
        lastPhase_ = phase;
        if (FILE* f = diagLogFileAppend()) {
            std::fprintf(f, "[IncidentDetection] DISABLED - Green flag lost\n");
            std::fclose(f);
        }
        return {};
    }

    if (phase != IncidentConfig::GreenFlagPhase) return {};
    lastPhase_ = phase;

    // Slot re-occupation (mID reuse): a slot that now holds a different
    // vehicle/pilot must start from a clean slate. Erase the reader history and
    // every detector's per-driver state for those ids so the new occupant can
    // never inherit the previous one's impact hysteresis, off-track episodes,
    // damage/mechanical/stopped/spin debounce or classifier episode cooldowns.
    if (!state.slotResets.empty()) {
        for (int id : state.slotResets) {
            history_.erase(id);
            classifier_.resetDriver(id);
            for (auto& det : detectors_) det->resetDriver(id);
        }
    }

    const bool graceFrame = graceFrame_;
    graceFrame_ = false;

    // First pass: run every primary detector over every driver and collect the
    // raw primary events. Each detector is fully independent and responsible
    // for exactly one concept (impact, surface, spin, damage, stopped,
    // mechanical).
    std::vector<Incident> raw;
    raw.reserve(state.drivers.size() * 2);

    for (const auto& d : state.drivers) {
        auto& hist = history_[d.id];

        hist.snapshots.push_back({gameTime_, d.speed, d.position, d.gapLeader});
        // Keep a time window instead of shortening history when SHM
        // delivers more frames per second. A hard cap bounds paused clocks.
        hist.snapshots.erase(std::remove_if(hist.snapshots.begin(), hist.snapshots.end(),
            [&](const Snapshot& snapshot) {
                return snapshot.gameTime < gameTime_ - IncidentConfig::IncidentHistorySeconds;
            }), hist.snapshots.end());
        if (hist.snapshots.size() > IncidentConfig::IncidentHistoryMaxSamples)
            hist.snapshots.erase(hist.snapshots.begin(), hist.snapshots.begin() +
                (hist.snapshots.size() - IncidentConfig::IncidentHistoryMaxSamples));

        for (auto& det : detectors_) {
            auto result = det->detect(d.id, d, hist, state);
            if (result) raw.push_back(std::move(*result));
        }

        hist.lastPosition = d.position;
        hist.lastGapLeader = d.gapLeader;
        hist.lastGapNext = d.gapNext;
        hist.lastSpeed = d.speed;
        hist.lastLaps = d.lapsCompleted;
        hist.lastTrackPos = d.lapDistance;
        hist.lastStatus = d.status;
        hist.lastPenaltyCount = d.penaltyCount;
        hist.lastPenaltyType = d.penaltyType;
        hist.lastIsFullCourseYellow = state.isFullCourseYellow;
        hist.lastIsYellowFlag = state.isYellowFlag;
        hist.lastIsSafetyCar = state.isSafetyCar;
    }

    // The grace frame seeds every detector's references AND hysteresis (so a
    // latched pre-green impact is consumed and can never re-fire), but must NOT
    // touch the classifier: emitting bookkeeping there (episode cooldown, last
    // emit timestamps) would wrongly suppress a real incident on the first
    // racing frame after the green flag (e.g. a T1 accident).
    if (graceFrame) return {};

    // Second pass: the IncidentClassifier assigns each car ONE primary category
    // (ACCIDENT > OFF_TRACK > MECHANICAL > SPIN), folds secondary events
    // (Damage/Stopped/Spin) into modifiers, scores the incident and applies the
    // recent-impact window + per-car episode cooldown.
    auto incidents = classifier_.process(std::move(raw), state);

    // Third pass: group multi-car incidents by time AND spatial distance.
    incidents = multiCar_.group(std::move(incidents));

    // Last: recompute replay priority so a merged multi-car incident reads as
    // the highest priority (its involvedDrivers were set by the grouping step,
    // which happened after scoring).
    for (auto& inc : incidents) {
        inc.replayPriority = IncidentScoreEngine::severityToPriority(
            inc.type, inc.severity, !inc.involvedDrivers.empty());
    }

    // Sort by time for stable ordering.
    std::sort(incidents.begin(), incidents.end(),
        [](const Incident& a, const Incident& b) { return a.gameTime < b.gameTime; });

    for (auto& inc : incidents) {
        inc.id = nextId_++;
    }

    return incidents;
}