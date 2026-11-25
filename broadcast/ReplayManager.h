#pragma once
#include "data/types.h"
#include <vector>
#include <deque>
#include <functional>
#include <optional>
#include <chrono>
#include <fstream>
#include <filesystem>

class IGameDataReader;
class CameraSystem;
class DriverAutopilot;
class CameraAutopilot;
class IncidentTracker;

enum class ReplayRequestOrigin {
    AutomaticIncident, SelectedIncident, ManualRewind, RepeatLast
};

struct ReplayIncidentEvent {
    int driverId = -1;
    float gameTime = 0.0f;
    int cameraId = 4;
    std::string driverName;
    float priority = 0.0f;
    bool applyLeadIn = true;   // subtract offsetSeconds before the incident (incident replays) vs. exact rewind (manual)
    ReplayRequestOrigin origin = ReplayRequestOrigin::AutomaticIncident;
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
    void noteSuppressedAutomaticIncident(int driverId) { recordDiagnostic("auto_replay_suppressed", "unrecovered_episode", driverId); }
    void clearQueue() { queue_.clear(); }
    void triggerManualReplay(float secondsBack, int driverId = -1, int cameraId = 4);
    void triggerIncidentReplay(int driverId, float gameTime, int cameraId = 4,
                               const std::string& driverName = {});
    void repeatLastManualReplay();
    void abortReplay();

    bool hasLastManualReplay() const { return hasLastManualEvent_; }

    void setEnabled(bool e) { config_.enabled = e; }
    bool isEnabled() const { return config_.enabled; }

    const ReplayIncidentEvent* getCurrentEvent() const;
    const std::deque<ReplayIncidentEvent>& getQueue() const { return queue_; }

    using ReplayStateCallback = std::function<void(ReplayState, ReplayState)>;
    void setStateCallback(ReplayStateCallback cb) { stateCallback_ = cb; }

    std::string getStateName() const;

    // Opt-in local diagnostics; called from the existing UI/replay thread.
    bool startDiagnostics(const std::filesystem::path& directory = ".");
    void stopDiagnostics();
    bool diagnosticsActive() const { return diagnosticFile_.is_open(); }
    const std::string& diagnosticsStatus() const { return diagnosticStatus_; }
    void markDiagnostic(bool visualOk);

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
    bool hasLastManualEvent_ = false;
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

    using DiagnosticClock = std::chrono::steady_clock;
    std::ofstream diagnosticFile_;
    std::string diagnosticStatus_ = "Not recording";
    std::string diagnosticPath_;
    DiagnosticClock::time_point diagnosticStart_{};
    DiagnosticClock::time_point diagnosticLastSample_{};
    double diagnosticMaxFrameMs_ = 0.0;
    unsigned diagnosticSnapshots_ = 0;
    size_t diagnosticRows_ = 0;
    static constexpr size_t MAX_DIAGNOSTIC_ROWS = 20000;
    void recordDiagnostic(const char* event, const char* result = "", double value = 0.0,
                          double durationMs = 0.0);
    std::optional<bool> queryReplayState();
    template<typename Command>
    bool traceCommand(const char* name, double value, Command&& command) {
        if (!diagnosticsActive()) return command();
        const auto start = DiagnosticClock::now();
        const bool ok = command();
        const double ms = std::chrono::duration<double, std::milli>(DiagnosticClock::now() - start).count();
        recordDiagnostic(name, ok ? "ok" : "failed", value, ms);
        return ok;
    }
};
