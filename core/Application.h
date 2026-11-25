#pragma once
#include <windows.h>
#include <d3d11.h>
#include "core/ConfigManager.h"
#include "core/GameDataReader.h"
#include "core/ReaderFactory.h"
#include "core/CameraSystem.h"
#include "broadcast/DriverListManager.h"
#include "broadcast/IncidentTracker.h"
#include "broadcast/IncidentDetector.h"
#include "broadcast/ImpactDetector.h"
#include "broadcast/ContactDetector.h"
#include "broadcast/SurfaceDetector.h"
#include "broadcast/SuddenStopDetector.h"
#include "broadcast/SpinDetector.h"
#include "broadcast/DamageDetector.h"
#include "broadcast/StoppedDetector.h"
#include "broadcast/MechanicalDetector.h"
#include "broadcast/DriverAutopilot.h"
#include "broadcast/CameraAutopilot.h"
#include "broadcast/AnchoredCar.h"
#include "broadcast/FavoritesManager.h"
#include "broadcast/ReplayManager.h"
#include "broadcast/AutomaticReplayGuard.h"
#include "ui/MainOverlay.h"
#include "ui/CameraControlPanel.h"
#include "ui/ManifestWindow.h"
#include "ui/Theme.h"
#include <memory>
#include <functional>
#include <chrono>

class Application {
public:
    Application(HINSTANCE hInstance, int nCmdShow);
    ~Application();

    int run();

private:
    void initWindow();
    void initD3D();
    void initImGui();
    void initSystems();
    void mainLoop();
    void shutdown();
    void handleReconnect();
    void persistConfig();
    void createRenderTargetView();
    void handleResize(UINT width, UINT height);
    static LRESULT WINAPI WndProcStatic(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

    // Window / D3D
    HINSTANCE hInstance_;
    int nCmdShow_;
    HWND hwnd_ = nullptr;
    WNDCLASSEX wc_{};
    ID3D11Device* pd3dDevice_ = nullptr;
    ID3D11DeviceContext* pd3dDeviceContext_ = nullptr;
    IDXGISwapChain* pSwapChain_ = nullptr;
    ID3D11RenderTargetView* mainRenderTargetView_ = nullptr;

    // Systems
    ConfigManager configManager_;
    std::unique_ptr<IGameDataReader> reader_;
    CameraSystem cameraSystem_;
    DriverListManager driverListManager_;
    IncidentTracker incidentTracker_;
    IncidentDetector incidentDetector_;
    FavoritesManager favoritesManager_;
    DriverAutopilot driverAutopilot_;
    CameraAutopilot cameraAutopilot_;
    AnchoredCar anchoredCar_;
    CameraControlPanel camPanel_;
    ReplayManager replayManager_;
    AutomaticReplayGuard autoReplayGuard_;
    ManifestWindow manifestWindow_;
    MainOverlay mainOverlay_;

    // State
    int highlightedDriverId_ = -1;
    int targetDriverId_ = -1;
    int prevGamePhase_ = 0;
    std::chrono::steady_clock::time_point lastTime_;

    // UI visibility
    bool showDrivers_ = true;
    bool showIncidents_ = true;
    bool showCamera_ = true;
    bool showAutopilot_ = true;
    bool showReplay_ = true;
    bool showManifest_ = false;

    // Focus driver SHM
    struct FocusedDriverInfo {
        int id;
        char name[64];
        uint32_t generation; // bumped on every publish (L42)
    };
    HANDLE hFocusShm_ = nullptr;
    HANDLE hFocusChangedEvent_ = nullptr; // heartbeat: "Local\\LMUFocusedDriverChanged"
    FocusedDriverInfo* focusShmData_ = nullptr;

    // Callbacks
    std::function<void(int)> onFocusDriver_;
    std::function<void(int, int, int)> onFocusCamera_;
    std::function<void(int, float)> onTriggerReplay_;
    std::function<void(int)> onSetAnchored_;
};