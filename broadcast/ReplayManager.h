#pragma once
#include "data/types.h"
#include <vector>
#include <deque>
#include <functional>
#include <optional>

class IGameDataReader;
class CameraSystem;
class DriverAutopilot;
class CameraAutopilot;
class IncidentTracker;

struct ReplayIncidentEvent {
    int driverId = -1;
    float gameTime = 0.0f;
    int cameraId = 4;
    std::string driverName;
    float priority = 0.0f;
    bool applyLeadIn = true;   // subtract offsetSeconds before the incident (incident replays) vs. exact rewind (manual)
};

class ReplayManager {
public:
    ReplayManager();
    ~ReplayManager();

    void setReader(IGameDataReader* reader) { reader_ = reader; }
    void setCameraSystem(CameraSystem* cs) { camSystem_ = cs; }
    void setDriverAutopilot(DriverAutopilot* da) { driverAutopilot_ = da; }
    void setCameraAutopilot(CameraAutopilot* ca) { cameraAutopilot_ = ca; }

    void setConfig(const ReplayConfig& cfg) { config_ = cfg; }
    const ReplayConfig& getConfig() const { return config_; }
    ReplayConfig& getConfig() { return config_; }

    void tick(float deltaTime, const GameState& state);

    bool isReplayActive() const { return state_ != ReplayState::IDLE && state_ != ReplayState::COOLDOWN; }
    bool isPlayingReplay() const { return state_ == ReplayState::PLAYING; }
    ReplayState getState() const { return state_; }
    float getTimer() const { return timer_; }
    float getCooldownRemaining() const { return cooldownTimer_; }
    float getCooldownSeconds() const { return config_.cooldownSeconds; }

    void queueIncident(const ReplayIncidentEvent& event);
    void clearQueue() { queue_.clear(); }
    void triggerManualReplay(float secondsBack, int driverId = -1, int cameraId = 4);
    void triggerIncidentReplay(int driverId, float gameTime, int cameraId = 4);
    void repeatLastManualReplay();
    void abortReplay();

    bool hasLastManualReplay() const { return lastManualEvent_.driverId >= 0; }

    void setEnabled(bool e) { config_.enabled = e; }
    bool isEnabled() const { return config_.enabled; }

    const ReplayIncidentEvent* getCurrentEvent() const;
    const std::deque<ReplayIncidentEvent>& getQueue() const { return queue_; }

    using ReplayStateCallback = std::function<void(ReplayState, ReplayState)>;
    void setStateCallback(ReplayStateCallback cb) { stateCallback_ = cb; }

    std::string getStateName() const;

private:
    IGameDataReader* reader_ = nullptr;
    CameraSystem* camSystem_ = nullptr;
    DriverAutopilot* driverAutopilot_ = nullptr;
    CameraAutopilot* cameraAutopilot_ = nullptr;

    ReplayConfig config_;
    ReplayState state_ = ReplayState::IDLE;
    float timer_ = 0.0f;
    float cooldownTimer_ = 0.0f;
    float startupTimer_ = 0.0f;
    bool startupCommandFailed_ = false;
    static constexpr float STARTUP_COMMAND_RETRY_DELAY = 0.5f;
    float currentGameTime_ = 0.0f;
    std::deque<ReplayIncidentEvent> queue_;

    ReplayIncidentEvent currentEvent_;
    std::optional<ReplayIncidentEvent> pendingManualEvent_;
    ReplayIncidentEvent lastManualEvent_;
    bool driverAutopilotWasEnabled_ = false;
    bool cameraAutopilotWasEnabled_ = false;

    ReplayStateCallback stateCallback_;

    // Focus refresh during PLAYING
    float focusRefreshTimer_ = 0.0f;
    static constexpr float FOCUS_REFRESH_INTERVAL = 1.0f;

    // Camera refresh during PLAYING
    float cameraRefreshTimer_ = 0.0f;
    static constexpr float CAMERA_REFRESH_INTERVAL = 2.0f;

    // Retry logic for replay activation
    int replayRetryCount_ = 0;
    static constexpr int MAX_REPLAY_RETRIES = 3;

    // Retry logic for returning to live
    int returnToLiveRetryCount_ = 0;
    static constexpr int MAX_RETURN_RETRIES = 3;

    // Periodic check: verify game is actually in replay mode
    float replayVerifyTimer_ = 0.0f;
    static constexpr float REPLAY_VERIFY_INTERVAL = 2.0f;

    // Timing constants
    static constexpr float SEEK_DELAY = 0.1f;
    static constexpr float FOCUS_DELAY = 0.1f;
    static constexpr float CAMERA_SWITCH_DELAY = 0.15f;
    static constexpr float RETURN_TO_LIVE_DELAY = 0.5f;
    static constexpr float STARTUP_TIMEOUT = 12.0f; // abort if replay never reaches PLAYING in time

    void beginReplay(const ReplayIncidentEvent& event);
    void returnToLive();
    void processQueue();
    void setState(ReplayState newState);
    void tryToggleReplay();
    bool applyReplayCamera();
    void restoreAutopilots();
    void abortStartup();
};
