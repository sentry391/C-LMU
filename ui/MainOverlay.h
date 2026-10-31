#pragma once
#include "data/types.h"
#include <imgui.h>
#include <vector>
#include <functional>
#include <optional>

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
                bool& showReplay, bool& showOverlay,
                int& highlightedDriverId, int& targetDriverId,
                float deltaTime,
                const GameState* gameState = nullptr);

    void setOnTriggerReplay(std::function<void(int, float)> fn) { onTriggerReplay_ = fn; }
    void setOnFocusDriver(std::function<void(int)> fn) { onFocusDriver_ = fn; }
    void setOnSetAnchored(std::function<void(int)> fn) { onSetAnchored_ = fn; }
    static void setOverlayFont(ImFont* font) { overlayFont_ = font; }
    static void setOverlaySmallFont(ImFont* font) { overlaySmallFont_ = font; }
    static void setOverlayBadgeFont(ImFont* font) { overlayBadgeFont_ = font; }
    static void setOverlayTelemetryFont(ImFont* font) { overlayTelemetryFont_ = font; }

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

    std::function<void(int, float)> onTriggerReplay_;
    std::function<void(int)> onFocusDriver_;
    std::function<void(int)> onSetAnchored_;

    // Timing grid state
    enum class TimingSortColumn : uint8_t {
        POSITION, CLASS_POS, NUMBER, DRIVER, BEST_LAP, LAST_LAP,
        GAP_LEADER, GAP_NEXT, LAPS
    };
    TimingSortColumn timingSortCol_ = TimingSortColumn::POSITION;
    bool timingSortAsc_ = true;
    int timingCategoryFilter_ = -1; // -1 = all, 0=Hypercar, 1=LMP2, 2=LMGT3

    // Incident list state
    int incidentFilter_ = 0; // 0=All, 1=Active, 2=Recent
    int incidentSeverityMask_ = 0xF; // bit0=LEVE, bit1=MEDIO, bit2=FUERTE, bit3=MUY_FUERTE

    void renderDriversWindow(int& highlightedDriverId, const GameState* gameState = nullptr);
    void renderIncidentsWindow();
    void renderCameraWindow(int& targetDriverId);
    void renderAutopilotWindow();
    void renderReplayWindow();
    void renderOverlayWindow();
    void renderStatusOverlay();
    void renderTelemetryOverlay();
    void renderTimingGrid(const std::vector<DriverInfo>& drivers, int& highlightedDriverId);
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

    struct OverlayConfig {
        float posX = 12.0f;
        float posY = 50.0f;
        float bgAlpha = 0.85f;
        bool showTelemetry = true;
    };
    OverlayConfig overlayCfg_;

    // Reusable overlay panel: translucent rounded box with accent bar.
    // Returns the draw context; must be paired with endOverlayPanel().
    struct OverlayPanel {
        ImVec2 pos;
        ImVec2 size;
        ImDrawList* dl = nullptr;
        ImU32 accent;
        ImU32 accentDim;
    };
    OverlayPanel beginOverlayPanel(float winW, float winH, bool isReplay,
                                   const char* windowId, float posX, float posY);
    void endOverlayPanel();
    void drawDriverBadge(const OverlayPanel& p, int driverId);
    std::optional<DriverInfo> getFocusedDriver() const;
    static const char* categoryLabel(Category cat);

    void renderAutopilotStats();
    void renderCustomWeights(AutopilotWeights& weights);
    void renderClassFilters();

    static ImFont* overlayFont_;
    static ImFont* overlaySmallFont_;
    static ImFont* overlayBadgeFont_;
    static ImFont* overlayTelemetryFont_;

    // Helpers
    static ImU32 colorForIncidentType(IncidentType type);
    static ImU32 colorForSeverity(Severity sev);
    static std::string formatTime(float seconds);
    ImVec4 catColorVec(Category cat) const;
};
