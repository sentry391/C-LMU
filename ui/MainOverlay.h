#pragma once
#include "data/types.h"
#include "BroadcastOverlayModel.h"
#include "BroadcastEvents.h"
#include <imgui.h>
#include <vector>
#include <functional>
#include <optional>
#include <chrono>

class ConfigManager;
class DriverListManager;
class IncidentTracker;
class DriverAutopilot;
class CameraAutopilot;
class AnchoredCar;
class FavoritesManager;
class CameraControlPanel;
class CameraSystem;
class ReplayManager;

class MainOverlay {
public:
    MainOverlay(ConfigManager* config,
                DriverListManager* driverList,
                IncidentTracker* incidents,
                DriverAutopilot* driverAutopilot,
                CameraAutopilot* cameraAutopilot,
                AnchoredCar* anchoredCar,
                FavoritesManager* favorites,
                CameraControlPanel* camPanel,
                CameraSystem* camSystem,
                ReplayManager* replayManager = nullptr);

    void render(bool& showDrivers, bool& showIncidents,
                bool& showCamera, bool& showAutopilot,
                bool& showReplay,
                int& highlightedDriverId, int& targetDriverId,
                float deltaTime,
                const GameState* gameState = nullptr,
                bool broadcastSnapshotEligible = true);

    void resetBroadcastData() { broadcastSnapshotAt_ = {}; fastestTracker_.reset(); fastestGraphic_.reset(); broadcastTrack_.clear(); broadcastSession_.clear(); broadcastGameTime_ = 0; }
    void resetBroadcastLayout() { broadcastResetMask_ = 0x7F; }
    void resetOnCameraLayout() { broadcastResetMask_ |= 4; }
    void setBroadcastDisplayFont(ImFont* font) { broadcastDisplayFont_ = font; }
    void setOnTriggerReplay(std::function<void(int, float, const std::string&)> fn) { onTriggerReplay_ = fn; }
    void setOnFocusDriver(std::function<void(int)> fn) { onFocusDriver_ = fn; }
    void setOnSetAnchored(std::function<void(int)> fn) { onSetAnchored_ = fn; }

private:
    ConfigManager* config_;
    DriverListManager* driverList_;
    IncidentTracker* incidents_;
    DriverAutopilot* driverAutopilot_;
    CameraAutopilot* cameraAutopilot_;
    AnchoredCar* anchoredCar_;
    FavoritesManager* favorites_;
    CameraControlPanel* camPanel_;
    CameraSystem* camSystem_;
    ReplayManager* replayManager_;

    std::function<void(int, float, const std::string&)> onTriggerReplay_;
    std::function<void(int)> onFocusDriver_;
    std::function<void(int)> onSetAnchored_;

    // Timing grid state
    int timingCategoryFilter_ = -1; // -1 = all, 0=Hypercar, 1=LMP2, 2=LMGT3

    // Incident list state
    int incidentFilter_ = 0; // 0=All, 1=Active, 2=Recent
    int incidentSeverityMask_ = 0xF; // bit0=LEVE, bit1=MEDIO, bit2=FUERTE, bit3=MUY_FUERTE

    void renderDriversWindow(int& highlightedDriverId, const GameState* gameState = nullptr);
    void renderIncidentsWindow();
    void renderCameraWindow(int& targetDriverId);
    void renderAutopilotWindow();
    void renderReplayWindow();
    void renderTimingGrid(std::vector<DriverInfo>& drivers, int& highlightedDriverId);
    void renderIncidentTable(const std::vector<Incident>& incidents);
    void renderSessionHeader(const GameState* gameState = nullptr);
    void updateCachedSession(const GameState& state);

    struct CachedSessionInfo {
        std::string trackName;
        std::string session;
        float sessionTimeRemaining = 0.0f;
        int gamePhase = 0;
        bool isYellowFlag = false;
        bool isFullCourseYellow = false;
        bool isSafetyCar = false;
        std::string weather;
        float ambientTemp = 0.0f;
        float trackTemp = 0.0f;
        bool hasData = false;
    };
    CachedSessionInfo cachedSession_;
    std::string lastSession_;

    std::chrono::steady_clock::time_point broadcastSnapshotAt_{};
    std::string broadcastTrack_, broadcastSession_;
    float broadcastGameTime_ = 0;
    void renderBroadcastOverlays(int targetDriverId, const GameState* gameState);
    unsigned broadcastResetMask_ = 0;
    ImFont* broadcastDisplayFont_ = nullptr;
    float broadcastBackgroundAlpha(unsigned bit = 0) const;
    bool beginBroadcastPanel(const char* title, bool& enabled, unsigned bit, ImVec2 offset, ImVec2 size);
    broadcast_overlay::FastestTracker fastestTracker_;
    std::optional<broadcast_overlay::FastestGraphic> fastestGraphic_;
    std::chrono::steady_clock::time_point fastestUntil_{};
    void renderBattleGraphic(bool& enabled, const std::optional<broadcast_overlay::BattleGraphic>& event);
    void renderFastestGraphic(bool& enabled);
    void renderPitGraphic(bool& enabled, const std::optional<DriverInfo>& event);
    void renderAirStatus(bool& enabled, broadcast_overlay::AirStatus status);
    void renderBroadcastSession(bool& enabled, bool liveData);
    void renderBroadcastStandings(bool& enabled, bool liveData);
    void renderBroadcastDriver(bool& enabled, bool autonomous, bool liveData);
    void renderAutopilotStats();
    void renderCustomWeights(AutopilotWeights& weights);
    void renderClassFilters();


    // Helpers
    static ImU32 colorForIncidentType(IncidentType type);
    static ImU32 colorForSeverity(Severity sev);
    static std::string formatTime(float seconds);
    ImVec4 catColorVec(Category cat) const;
};
