#include "ReplayManager.h"
#include "core/GameDataReader.h"
#include "core/CameraSystem.h"
#include "DriverAutopilot.h"
#include "CameraAutopilot.h"
#include <iostream>
#include <algorithm>
#include <locale>
#include <iomanip>

namespace {
const char* replayRequestOrigin(ReplayRequestOrigin origin) {
    switch (origin) {
        case ReplayRequestOrigin::AutomaticIncident: return "automatic_incident";
        case ReplayRequestOrigin::SelectedIncident: return "selected_incident";
        case ReplayRequestOrigin::ManualRewind: return "manual_rewind";
        case ReplayRequestOrigin::RepeatLast: return "repeat_last";
    }
    return "unknown";
}
}

ReplayManager::ReplayManager() = default;
ReplayManager::~ReplayManager() { stopDiagnostics(); }

bool ReplayManager::startDiagnostics(const std::filesystem::path& directory) {
    if (diagnosticsActive()) return false;
    try {
        const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        auto path = std::filesystem::absolute(directory / ("replay_diag_" + std::to_string(stamp) + ".tsv"));
        // Never overwrite a prior test capture.
        for (int suffix = 1; std::filesystem::exists(path); ++suffix) {
            path = std::filesystem::absolute(directory / ("replay_diag_" + std::to_string(stamp) +
                "_" + std::to_string(suffix) + ".tsv"));
        }
        diagnosticPath_ = path.string();
        diagnosticFile_.clear();
        diagnosticFile_.open(path, std::ios::out | std::ios::trunc);
        if (!diagnosticFile_) {
            diagnosticStatus_ = "Cannot open diagnostic file";
            return false;
        }
        diagnosticFile_.imbue(std::locale::classic());
        diagnosticFile_ << "elapsed_ms\tevent\tresult\tvalue\tcommand_ms\tstate\tgame_time_s\tstate_timer_s\tdriver_id\tcamera_id\tevent_time_s\tqueue_size\n";
        diagnosticFile_ << std::fixed << std::setprecision(3);
        diagnosticStart_ = diagnosticLastSample_ = DiagnosticClock::now();
        diagnosticMaxFrameMs_ = 0.0;
        diagnosticRows_ = 0;
        diagnosticSnapshots_ = 0;
        diagnosticStatus_ = "Recording: " + diagnosticPath_;
        recordDiagnostic("start", "format_v2");
        if (isReplayActive()) recordDiagnostic("request_source", replayRequestOrigin(currentEvent_.origin));
        recordDiagnostic("config_delay_s", "", config_.delaySeconds);
        recordDiagnostic("config_duration_s", "", config_.durationSeconds);
        recordDiagnostic("config_offset_s", "", config_.offsetSeconds);
        recordDiagnostic("config_cooldown_s", "", config_.cooldownSeconds);
        recordDiagnostic("config_max_depth_s", "", config_.maxReplayDepth);
        return diagnosticsActive();
    } catch (const std::exception&) {
        if (diagnosticFile_.is_open()) diagnosticFile_.close();
        diagnosticStatus_ = "Cannot create diagnostic file";
        return false;
    }
}

void ReplayManager::stopDiagnostics() {
    if (!diagnosticsActive()) return;
    recordDiagnostic("stop");
    if (!diagnosticsActive()) return; // write error or row limit
    diagnosticFile_.close();
    diagnosticStatus_ = diagnosticFile_.fail()
        ? "Error saving: " + diagnosticPath_ : "Saved: " + diagnosticPath_;
}

void ReplayManager::markDiagnostic(bool visualOk) {
    recordDiagnostic("visual_observation", visualOk ? "ok" : "problem");
}

void ReplayManager::recordDiagnostic(const char* event, const char* result, double value, double durationMs) {
    if (!diagnosticsActive()) return;
    const double elapsed = std::chrono::duration<double, std::milli>(
        DiagnosticClock::now() - diagnosticStart_).count();
    diagnosticFile_ << elapsed << '\t' << event << '\t' << result << '\t' << value << '\t'
        << durationMs << '\t' << getStateName() << '\t' << currentGameTime_ << '\t'
        << timer_ << '\t' << currentEvent_.driverId << '\t' << currentEvent_.cameraId << '\t'
        << currentEvent_.gameTime << '\t' << queue_.size() << '\n';
    diagnosticFile_.flush();
    if (!diagnosticFile_) {
        diagnosticFile_.close();
        diagnosticStatus_ = "Diagnostic write failed: " + diagnosticPath_;
    } else if (++diagnosticRows_ >= MAX_DIAGNOSTIC_ROWS) {
        diagnosticFile_.close();
        diagnosticStatus_ = diagnosticFile_.fail()
            ? "Error saving: " + diagnosticPath_ : "Recording limit reached; saved: " + diagnosticPath_;
    }
}

std::optional<bool> ReplayManager::queryReplayState() {
    if (!reader_) return std::nullopt;
    if (!diagnosticsActive()) return reader_->queryReplayActive();
    const auto start = DiagnosticClock::now();
    const auto result = reader_->queryReplayActive();
    const double ms = std::chrono::duration<double, std::milli>(DiagnosticClock::now() - start).count();
    recordDiagnostic("query_replay", result.has_value() ? (*result ? "replay" : "live") : "unknown", 0, ms);
    return result;
}

void ReplayManager::setState(ReplayState newState) {
    if (state_ == newState) return;
    ReplayState oldState = state_;
    const auto previousName = diagnosticsActive() ? getStateName() : std::string{};
    state_ = newState;
    recordDiagnostic("transition", previousName.c_str());
    timer_ = 0.0f;
    startupCommandFailed_ = false;
    if (newState == ReplayState::PLAYING ||
        newState == ReplayState::RETURNING_TO_LIVE ||
        newState == ReplayState::COOLDOWN ||
        newState == ReplayState::IDLE) {
        startupTimer_ = 0.0f;
    }
    if (stateCallback_) {
        stateCallback_(oldState, newState);
    }
}

void ReplayManager::tick(float deltaTime, const GameState& state) {
    // Track game time always (replay gameTime is still valid for seeking)
    if (state.gameTime > 0.0f) {
        currentGameTime_ = state.gameTime;
    }
    if (diagnosticsActive()) {
        const auto now = DiagnosticClock::now();
        diagnosticMaxFrameMs_ = (std::max)(diagnosticMaxFrameMs_, static_cast<double>(deltaTime) * 1000.0);
        if (state.gameTime > 0.0f) ++diagnosticSnapshots_;
        if (now - diagnosticLastSample_ >= std::chrono::seconds(1)) {
            // value is the current tick's supplied game time (0 may mean no new snapshot);
            // command_ms carries the maximum frame interval for this sample.
            recordDiagnostic("sample", state.gameTime > 0.0f ? "snapshot_time" : "no_positive_time",
                             state.gameTime, diagnosticMaxFrameMs_);
            recordDiagnostic("positive_time_snapshots", "", diagnosticSnapshots_);
            diagnosticSnapshots_ = 0;
            if (reader_) {
                const auto shmStatus = reader_->getSharedMemoryStatus();
                recordDiagnostic("shared_memory", shmStatus.c_str());
            }
            diagnosticLastSample_ = now;
            diagnosticMaxFrameMs_ = 0.0;
        }
    }
    if (!config_.enabled) {
        pendingManualEvent_.reset();
        if (isReplayActive() && state_ != ReplayState::RETURNING_TO_LIVE) {
            abortReplay();
        }
        // Disabling replay must not prevent completion of return-to-live.
        if (state_ != ReplayState::RETURNING_TO_LIVE) {
            if (state_ == ReplayState::COOLDOWN) setState(ReplayState::IDLE);
            return;
        }
    }

    switch (state_) {
        case ReplayState::IDLE: {
            cooldownTimer_ = (std::max)(0.0f, cooldownTimer_ - deltaTime);
            if (cooldownTimer_ <= 0.0f && !queue_.empty()) {
                processQueue();
            }
            break;
        }

        case ReplayState::COOLDOWN: {
            cooldownTimer_ -= deltaTime;
            if (cooldownTimer_ <= 0.0f) {
                setState(ReplayState::IDLE);
            }
            break;
        }

        case ReplayState::ENTERING_REPLAY: {
            timer_ += deltaTime;
            startupTimer_ += deltaTime;
            if (startupTimer_ > STARTUP_TIMEOUT) { abortStartup(); break; }
            // config_.delaySeconds controls how long we wait after the incident
            // is triggered before actually toggling into replay mode.
            float enterDelay = (std::max)(config_.delaySeconds, 0.0f);
            if (timer_ >= enterDelay) {
                tryToggleReplay();
            }
            break;
        }

        case ReplayState::SEEKING: {
            timer_ += deltaTime;
            startupTimer_ += deltaTime;
            if (startupTimer_ > STARTUP_TIMEOUT) { abortStartup(); break; }
            if (timer_ >= SEEK_DELAY) {
                // Lead-in is the offset before the incident for incident replays;
                // manual rewinds already specify their exact target and must not
                // go further back (offset may push the seek past available data).
                bool manual = !currentEvent_.applyLeadIn;
                float leadIn = manual ? 0.0f : (std::max)(config_.offsetSeconds, 0.0f);
                float targetTime = (std::max)(0.0f, currentEvent_.gameTime - leadIn);

                // Bound the seek to the replay range the game plausibly still
                // holds: never seek past live nor further back than the game's
                // replay buffer depth. Seeking into dead data is what left some
                // replays frozen on start.
                float latest = currentGameTime_;
                float earliest = (std::max)(0.0f, currentGameTime_ - config_.maxReplayDepth);
                targetTime = (std::max)(earliest, (std::min)(latest, targetTime));

                if (reader_ && traceCommand("seek", targetTime, [&] { return reader_->setReplayTime(targetTime); })) {
                    setState(ReplayState::FOCUSING);
                } else {
                    std::cerr << "[Replay] Failed to set replay time\n";
                    returnToLive();
                }
            }
            break;
        }

        case ReplayState::FOCUSING: {
            timer_ += deltaTime;
            startupTimer_ += deltaTime;
            if (startupTimer_ > STARTUP_TIMEOUT) { abortStartup(); break; }
            if (timer_ >= (startupCommandFailed_ ? STARTUP_COMMAND_RETRY_DELAY : FOCUS_DELAY)) {
                // The incident is reproduced at a past time; the LIVE standings
                // no longer reflect the car's state at that moment (it may be
                // pitting / towed / DNF by now), so never abort based on live
                // status. Just apply the focus when a specific driver was asked.
                if (currentEvent_.driverId >= 0 &&
                    (!reader_ || !reader_->canFocusDriver(currentEvent_.driverId, currentEvent_.driverName) ||
                     !traceCommand("focus_driver", currentEvent_.driverId,
                        [&] { return reader_->focusDriver(currentEvent_.driverId); }))) {
                    startupCommandFailed_ = true;
                    timer_ = 0.0f;
                    std::cerr << "[Replay] Driver focus failed; retrying\n";
                    break;
                }
                setState(ReplayState::FOCUSING_CAMERA);
            }
            break;
        }

        case ReplayState::FOCUSING_CAMERA: {
            timer_ += deltaTime;
            startupTimer_ += deltaTime;
            if (startupTimer_ > STARTUP_TIMEOUT) { abortStartup(); break; }
            if (timer_ >= (startupCommandFailed_ ? STARTUP_COMMAND_RETRY_DELAY : CAMERA_SWITCH_DELAY)) {
                if (!applyReplayCamera()) {
                    startupCommandFailed_ = true;
                    timer_ = 0.0f;
                    std::cerr << "[Replay] Camera selection failed; retrying\n";
                    break;
                }
                focusRefreshTimer_ = 0.0f;
                setState(ReplayState::PLAYING);
            }
            break;
        }

        case ReplayState::PLAYING: {
            timer_ += deltaTime;

            // Periodic focus refresh every 1s
            focusRefreshTimer_ += deltaTime;
            if (focusRefreshTimer_ >= FOCUS_REFRESH_INTERVAL) {
                focusRefreshTimer_ = 0.0f;
                if (currentEvent_.driverId >= 0 && reader_ &&
                    reader_->canFocusDriver(currentEvent_.driverId, currentEvent_.driverName)) {
                    traceCommand("refresh_driver", currentEvent_.driverId,
                        [&] { return reader_->focusDriver(currentEvent_.driverId); });
                }
            }

            // Periodic camera refresh every 2s to maintain the desired camera
            cameraRefreshTimer_ += deltaTime;
            if (cameraRefreshTimer_ >= CAMERA_REFRESH_INTERVAL) {
                cameraRefreshTimer_ = 0.0f;
                if (!applyReplayCamera()) {
                    std::cerr << "[Replay] Camera refresh failed\n";
                }
            }

            // Periodically verify the game is still in replay mode
            replayVerifyTimer_ += deltaTime;
            if (replayVerifyTimer_ >= REPLAY_VERIFY_INTERVAL) {
                replayVerifyTimer_ = 0.0f;
                const auto active = queryReplayState();
                if (active.has_value() && !*active) {
                    std::cerr << "[Replay] Game exited replay mode unexpectedly\n";
                    returnToLive();
                    break;
                }
            }

            if (timer_ >= config_.durationSeconds) {
                returnToLive();
            }
            break;
        }

        case ReplayState::RETURNING_TO_LIVE: {
            timer_ += deltaTime;
            const float retryDelay = returnToLiveRetryCount_ >= MAX_RETURN_RETRIES
                ? 2.0f : RETURN_TO_LIVE_DELAY;
            if (timer_ >= retryDelay) {
                timer_ = 0.0f;
                const auto active = queryReplayState();
                if (active.has_value() && !*active) {
                    // Restore control only after the game confirms live mode.
                    returnToLiveRetryCount_ = 0;
                    if (camSystem_) camSystem_->invalidateSelection();
                    restoreAutopilots();
                    cooldownTimer_ = config_.cooldownSeconds;
                    setState(ReplayState::COOLDOWN);
                    if (config_.enabled && pendingManualEvent_) {
                        const auto event = *pendingManualEvent_;
                        pendingManualEvent_.reset();
                        beginReplay(event);
                    }
                } else {
                    // A toggle is not idempotent: only send it when replay
                    // is confirmed active. Re-check on the next tick.
                    if (active.has_value() && *active) {
                        traceCommand("toggle_to_live", 0, [&] { return reader_->toggleReplayMode(); });
                    }
                    if (returnToLiveRetryCount_ < MAX_RETURN_RETRIES) {
                        ++returnToLiveRetryCount_;
                        if (returnToLiveRetryCount_ == MAX_RETURN_RETRIES) {
                            std::cerr << "[Replay] Live mode not confirmed; continuing recovery with slower retries\n";
                        }
                    }
                }
            }
            break;
        }
    }
}

bool ReplayManager::applyReplayCamera() {
    if (currentEvent_.driverId < 0) return true; // No particular driver requested.
    if (!reader_ || !reader_->canFocusDriver(currentEvent_.driverId, currentEvent_.driverName))
        return false;
    if (!camSystem_) {
        return traceCommand("replay_camera", currentEvent_.cameraId, [&] {
            return reader_->sendCameraCommand(currentEvent_.cameraId, currentEvent_.driverId);
        });
    }
    CameraDef cam;
    cam.id = currentEvent_.cameraId;
    cam.name = "ReplayCam";
    cam.type = CameraType::TV1;
    cam.targetDriverId = currentEvent_.driverId;
    // The simulator can change focus independently while entering/playing replay.
    return traceCommand("replay_camera", currentEvent_.cameraId, [&] {
        return camSystem_->applyCamera(cam, currentEvent_.driverId, true);
    });
}

void ReplayManager::tryToggleReplay() {
    if (!reader_) {
        std::cerr << "[Replay] No reader available\n";
        returnToLive();
        return;
    }

    // Verify the game is not already in replay mode
    const auto active = queryReplayState();
    if (active.has_value() && *active) {
        // Already in replay — proceed directly to seeking
        replayRetryCount_ = 0;
        setState(ReplayState::SEEKING);
        return;
    }

    if (active.has_value() && !*active && traceCommand("toggle_to_replay", 0, [&] { return reader_->toggleReplayMode(); })) {
        // Confirm the game actually entered replay mode
        const auto confirmed = queryReplayState();
        if (confirmed.has_value() && *confirmed) {
            replayRetryCount_ = 0;
            setState(ReplayState::SEEKING);
            return;
        }
        std::cerr << "[Replay] toggleReplayMode returned true but game is not in replay\n";
    }

    replayRetryCount_++;
    std::cerr << "[Replay] Failed to enter replay mode (attempt " << replayRetryCount_
              << "/" << MAX_REPLAY_RETRIES << ")\n";
    if (replayRetryCount_ < MAX_REPLAY_RETRIES) {
        timer_ = 0.0f;
    } else {
        std::cerr << "[Replay] Max retries reached, aborting\n";
        returnToLive();
    }
}

void ReplayManager::queueIncident(const ReplayIncidentEvent& event) {
    // Dedup: skip if the same driverId + gameTime is already queued or is
    // currently being replayed (would otherwise re-trigger the same crash).
    for (const auto& e : queue_) {
        if (e.driverId == event.driverId &&
            std::abs(e.gameTime - event.gameTime) < 0.5f) {
            return;
        }
    }
    if (currentEvent_.driverId == event.driverId &&
        std::abs(currentEvent_.gameTime - event.gameTime) < 0.5f) {
        return;
    }

    // Insert keeping the queue sorted by priority (highest first) so the most
    // important incidents replay first; trimming drops the lowest priority.
    auto it = std::find_if(queue_.begin(), queue_.end(),
        [&](const ReplayIncidentEvent& e) { return e.priority < event.priority; });
    auto queued = event;
    queued.origin = ReplayRequestOrigin::AutomaticIncident;
    queue_.insert(it, queued);
    size_t maxQueue = static_cast<size_t>((std::max)(config_.maxQueueSize, 0));
    while (queue_.size() > maxQueue) {
        queue_.pop_back();
    }
}

void ReplayManager::triggerManualReplay(float secondsBack, int driverId, int cameraId) {
    ReplayIncidentEvent event;
    event.driverId = driverId;
    event.cameraId = cameraId;
    // Manual rewind: go back the requested amount from live. offsetSeconds is
    // only a lead-in for incident replays and must NOT be added here, otherwise
    // the playback point moves toward live and can overrun the available replay
    // data, cutting the replay short.
    event.gameTime = (std::max)(0.0f, currentGameTime_ - secondsBack);
    event.driverName = reader_ && driverId >= 0 ? reader_->getDriverIdentity(driverId) : "";
    event.applyLeadIn = false; // exact rewind, never add the incident offset
    event.origin = ReplayRequestOrigin::ManualRewind;
    lastManualEvent_ = event;
    hasLastManualEvent_ = true;
    beginReplay(event);
}

void ReplayManager::triggerIncidentReplay(int driverId, float gameTime, int cameraId,
                                          const std::string& driverName) {
    ReplayIncidentEvent event;
    event.driverId = driverId;
    event.cameraId = cameraId;
    event.gameTime = gameTime;
    event.driverName = driverName.empty() && reader_ ? reader_->getDriverIdentity(driverId) : driverName;
    event.origin = ReplayRequestOrigin::SelectedIncident;
    lastManualEvent_ = event;
    hasLastManualEvent_ = true;
    beginReplay(event);
}

void ReplayManager::repeatLastManualReplay() {
    if (!hasLastManualEvent_) return;
    auto event = lastManualEvent_;
    event.origin = ReplayRequestOrigin::RepeatLast;
    beginReplay(event);
}

void ReplayManager::abortReplay() {
    recordDiagnostic("abort_requested");
    pendingManualEvent_.reset();
    if (!isReplayActive() || state_ == ReplayState::RETURNING_TO_LIVE) return;
    returnToLiveRetryCount_ = 0;
    returnToLive();
}

const ReplayIncidentEvent* ReplayManager::getCurrentEvent() const {
    if (state_ == ReplayState::IDLE || state_ == ReplayState::COOLDOWN) return nullptr;
    return &currentEvent_;
}

std::string ReplayManager::getStateName() const {
    switch (state_) {
        case ReplayState::IDLE: return "Idle";
        case ReplayState::ENTERING_REPLAY: return "Entering Replay";
        case ReplayState::SEEKING: return "Seeking";
        case ReplayState::FOCUSING: return "Focusing";
        case ReplayState::FOCUSING_CAMERA: return "Switching Camera";
        case ReplayState::PLAYING: return "Playing";
        case ReplayState::RETURNING_TO_LIVE: return "Returning to Live";
        case ReplayState::COOLDOWN: return "Cooldown";
    }
    return "Unknown";
}

void ReplayManager::beginReplay(const ReplayIncidentEvent& event) {
    if (!config_.enabled || !reader_ || !reader_->supportsReplay()) return;
    if (event.driverId >= 0 && !reader_->canFocusDriver(event.driverId, event.driverName)) {
        recordDiagnostic("request_rejected", "unverified_driver");
        return;
    }
    if (isReplayActive()) {
        // Preserve a replacement manual request until live mode is confirmed.
        pendingManualEvent_ = event;
        if (state_ != ReplayState::RETURNING_TO_LIVE) returnToLive();
        return;
    }
    currentEvent_ = event;
    recordDiagnostic("begin_replay", event.applyLeadIn ? "incident" : "manual");
    recordDiagnostic("request_source", replayRequestOrigin(event.origin));
    recordDiagnostic("requested_duration_s", "", config_.durationSeconds);
    recordDiagnostic("requested_offset_s", "", config_.offsetSeconds);
    recordDiagnostic("effective_lead_in_s", "", event.applyLeadIn ? config_.offsetSeconds : 0.0f);
    replayRetryCount_ = 0;
    returnToLiveRetryCount_ = 0;
    startupTimer_ = 0.0f;
    cameraRefreshTimer_ = 0.0f;
    replayVerifyTimer_ = 0.0f;

    if (driverAutopilot_) {
        driverAutopilotWasEnabled_ = driverAutopilot_->isEnabled();
        driverAutopilot_->setEnabled(false);
    }
    if (cameraAutopilot_) {
        cameraAutopilotWasEnabled_ = cameraAutopilot_->isEnabled();
        cameraAutopilot_->setEnabled(false);
    }

    setState(ReplayState::ENTERING_REPLAY);
}

void ReplayManager::restoreAutopilots() {
    if (driverAutopilotWasEnabled_ && driverAutopilot_) {
        driverAutopilot_->setEnabled(true);
    }
    if (cameraAutopilotWasEnabled_ && cameraAutopilot_) {
        cameraAutopilot_->setEnabled(true);
    }
}

void ReplayManager::abortStartup() {
    recordDiagnostic("startup_timeout");
    std::cerr << "[Replay] Replay startup timed out, aborting to live\n";
    startupTimer_ = 0.0f;
    replayRetryCount_ = 0;
    returnToLiveRetryCount_ = 0;
    currentEvent_ = ReplayIncidentEvent{};
    returnToLive();
}

void ReplayManager::returnToLive() {
    setState(ReplayState::RETURNING_TO_LIVE);
}

void ReplayManager::processQueue() {
    while (!queue_.empty()) {
        auto event = queue_.front();
        queue_.pop_front();
        if (event.driverId < 0) continue;

        // Replay the incident as it happened in the past. We deliberately do
        // NOT gate on the car's LIVE state (pitting / DNF / garage): by the
        // time cooldown+delay elapse, live standings no longer reflect the
        // moment of the crash, and dropping the event would silently skip the
        // very incidents we want to replay.
        beginReplay(event);
        return;
    }
}
