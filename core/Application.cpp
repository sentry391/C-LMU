#define _CRT_SECURE_NO_WARNINGS
#include "Application.h"
#include <windows.h>
#include <tlhelp32.h>
#include <d3d11.h>
#include <imgui.h>
#include <imgui_impl_win32.h>
#include <imgui_impl_dx11.h>
#include <iostream>
#include <chrono>
#include <random>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

// Global SHM handles for atexit cleanup
static HANDLE gFocusShm = nullptr;
static void* gFocusShmData = nullptr;

static void cleanupFocusShm() {
    if (gFocusShmData) UnmapViewOfFile(gFocusShmData);
    if (gFocusShm) CloseHandle(gFocusShm);
}

static void snapToGameMonitor(HWND ourWindow) {
    HWND gameHwnd = FindWindowA("rFactor2", nullptr);
    if (!gameHwnd) gameHwnd = FindWindowA(nullptr, "Le Mans Ultimate");
    if (!gameHwnd) gameHwnd = FindWindowA(nullptr, "LMU");

    if (!gameHwnd) {
        static const wchar_t* names[] = { L"LMU.exe", L"LeMansUltimate.exe", L"rFactor2.exe" };
        DWORD targetPid = 0;
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap != INVALID_HANDLE_VALUE) {
            PROCESSENTRY32W pe = { sizeof(pe) };
            if (Process32FirstW(snap, &pe)) do {
                for (const wchar_t* n : names) {
                    if (_wcsicmp(pe.szExeFile, n) == 0) { targetPid = pe.th32ProcessID; break; }
                }
                if (targetPid) break;
            } while (Process32NextW(snap, &pe));
            CloseHandle(snap);
        }
        if (targetPid) {
            struct { DWORD pid; HWND hwnd; } ctx = { targetPid, nullptr };
            EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
                auto* c = reinterpret_cast<decltype(ctx)*>(lp);
                DWORD pid = 0;
                GetWindowThreadProcessId(hwnd, &pid);
                if (pid == c->pid && IsWindowVisible(hwnd)) {
                    char buf[128] = {};
                    if (GetWindowTextA(hwnd, buf, sizeof(buf)) > 0) {
                        c->hwnd = hwnd;
                        return FALSE;
                    }
                }
                return TRUE;
            }, reinterpret_cast<LPARAM>(&ctx));
            gameHwnd = ctx.hwnd;
        }
    }

    if (!gameHwnd) return;

    HMONITOR mon = MonitorFromWindow(gameHwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = { sizeof(mi) };
    if (!GetMonitorInfoA(mon, &mi)) return;

    int monW = mi.rcWork.right - mi.rcWork.left;
    int monH = mi.rcWork.bottom - mi.rcWork.top;

    int winW = 1280;
    int winH = 800;
    int x = mi.rcWork.left + (monW - winW) / 2;
    int y = mi.rcWork.top + (monH - winH) / 2;
    SetWindowPos(ourWindow, nullptr, x, y, winW, winH, SWP_NOSIZE);
}

void Application::createRenderTargetView() {
    if (mainRenderTargetView_) {
        mainRenderTargetView_->Release();
        mainRenderTargetView_ = nullptr;
    }
    ID3D11Texture2D* pBackBuffer = nullptr;
    HRESULT hr = pSwapChain_->GetBuffer(0, IID_PPV_ARGS(&pBackBuffer));
    if (SUCCEEDED(hr) && pBackBuffer) {
        pd3dDevice_->CreateRenderTargetView(pBackBuffer, nullptr, &mainRenderTargetView_);
        pBackBuffer->Release();
    }
}

void Application::handleResize(UINT width, UINT height) {
    if (!pd3dDevice_ || !pSwapChain_) return;
    if (width == 0 || height == 0) return; // minimized

    if (mainRenderTargetView_) {
        mainRenderTargetView_->Release();
        mainRenderTargetView_ = nullptr;
    }

    HRESULT hr = pSwapChain_->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0);
    if (SUCCEEDED(hr)) {
        createRenderTargetView();
    }
}

LRESULT WINAPI Application::WndProcStatic(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    Application* app = reinterpret_cast<Application*>(GetWindowLongPtr(hWnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        CREATESTRUCT* cs = reinterpret_cast<CREATESTRUCT*>(lParam);
        app = reinterpret_cast<Application*>(cs->lpCreateParams);
        SetWindowLongPtr(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
    }
    if (app) {
        if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam))
            return TRUE;
        switch (msg) {
            case WM_SIZE:
                if (wParam != SIZE_MINIMIZED && app->pd3dDevice_ && app->pSwapChain_) {
                    app->handleResize(LOWORD(lParam), HIWORD(lParam));
                }
                return 0;
            case WM_DESTROY:
                PostQuitMessage(0);
                return 0;
        }
    }
    return DefWindowProc(hWnd, msg, wParam, lParam);
}

Application::Application(HINSTANCE hInstance, int nCmdShow)
    : hInstance_(hInstance), nCmdShow_(nCmdShow)
    , favoritesManager_(&configManager_)
    , driverAutopilot_()
    , cameraAutopilot_()
    , mainOverlay_(&configManager_, &driverListManager_, &incidentTracker_,
                   &driverAutopilot_, &cameraAutopilot_, &anchoredCar_,
                   &favoritesManager_, &camPanel_, &cameraSystem_, &replayManager_)
{
    // Set working directory to executable's directory
    wchar_t exeDir[MAX_PATH];
    GetModuleFileNameW(nullptr, exeDir, MAX_PATH);
    wchar_t* lastSlash = wcsrchr(exeDir, L'\\');
    if (lastSlash) { *lastSlash = L'\0'; SetCurrentDirectoryW(exeDir); }
}

Application::~Application() {
    shutdown();
}

int Application::run() {
    initWindow();
    initD3D();
    initImGui();
    initSystems();
    mainLoop();
    return 0;
}

void Application::initWindow() {
    wc_ = {
        sizeof(WNDCLASSEX), CS_CLASSDC, Application::WndProcStatic, 0L, 0L,
        hInstance_, nullptr, nullptr, nullptr, nullptr,
        L"LMUBroadcast", nullptr
    };
    RegisterClassEx(&wc_);

    hwnd_ = CreateWindow(L"LMUBroadcast", L"LMU Broadcasting Tool",
                         WS_OVERLAPPEDWINDOW, 100, 100, 1280, 800,
                         nullptr, nullptr, wc_.hInstance, this);

    snapToGameMonitor(hwnd_);
    ShowWindow(hwnd_, nCmdShow_);
    UpdateWindow(hwnd_);
}

void Application::initD3D() {
    DXGI_SWAP_CHAIN_DESC sd = {};
    sd.BufferCount = 2;
    sd.BufferDesc.Width = 0;
    sd.BufferDesc.Height = 0;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.Flags = 0;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd_;
    sd.SampleDesc.Count = 1;
    sd.SampleDesc.Quality = 0;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    UINT createDeviceFlags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    D3D_FEATURE_LEVEL featureLevel;
    const D3D_FEATURE_LEVEL featureLevelArray[2] = {
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_0,
    };
    HRESULT res = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, createDeviceFlags,
        featureLevelArray, 2, D3D11_SDK_VERSION, &sd,
        &pSwapChain_, &pd3dDevice_, &featureLevel, &pd3dDeviceContext_);
    if (res != S_OK) {
        MessageBox(nullptr, L"Failed to create D3D11 device", L"Error", MB_ICONERROR);
        exit(1);
    }

    ID3D11Texture2D* pBackBuffer = nullptr;
    pSwapChain_->GetBuffer(0, IID_PPV_ARGS(&pBackBuffer));
    pd3dDevice_->CreateRenderTargetView(pBackBuffer, nullptr, &mainRenderTargetView_);
    pBackBuffer->Release();
}

void Application::initImGui() {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;
    io.ConfigWindowsMoveFromTitleBarOnly = true;

    Theme::apply();

    auto loadFont = [](const char* path, float size, ImFontConfig* cfg) -> ImFont* {
        if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) {
            std::cerr << "[Application] Font not found: " << path << ", using default\n";
            return nullptr;
        }
        ImFont* font = ImGui::GetIO().Fonts->AddFontFromFileTTF(path, size, cfg);
        if (!font) {
            std::cerr << "[Application] Failed to load font: " << path << ", using default\n";
        }
        return font;
    };

    ImFontConfig fontCfg;
    fontCfg.FontDataOwnedByAtlas = false;
    ImFont* defaultFont = io.Fonts->AddFontDefault();
    ImFont* fntBarlowBold16   = loadFont("fonts/BarlowCondensed-Bold.ttf", 16.0f, &fontCfg);

    if (!fntBarlowBold16) fntBarlowBold16 = defaultFont;

    io.FontDefault = fntBarlowBold16;
    // Render large broadcast text from a high-resolution atlas rather than
    // enlarging the 16px control-panel font. Atlas owns this font's data.
    ImFontConfig broadcastFontCfg;
    auto* broadcastFont=loadFont("fonts/BarlowCondensed-Bold.ttf",64.0f,&broadcastFontCfg);
    mainOverlay_.setBroadcastDisplayFont(broadcastFont ? broadcastFont : fntBarlowBold16);

    ImGui_ImplWin32_Init(hwnd_);
    ImGui_ImplDX11_Init(pd3dDevice_, pd3dDeviceContext_);

}

void Application::initSystems() {
    configManager_.load();

    reader_ = ReaderFactory::create(configManager_.get());
    reader_->connect();

    cameraSystem_.setReader(reader_.get());

    // Incident detectors (only ACCIDENT type emitted)
    incidentDetector_.addDetector(std::make_unique<ImpactDetector>());
    incidentDetector_.addDetector(std::make_unique<ContactDetector>());
    incidentDetector_.addDetector(std::make_unique<SurfaceDetector>());
    incidentDetector_.addDetector(std::make_unique<SuddenStopDetector>());
    incidentDetector_.addDetector(std::make_unique<SpinDetector>());
    incidentDetector_.addDetector(std::make_unique<DamageDetector>());
    incidentDetector_.addDetector(std::make_unique<StoppedDetector>());
    incidentDetector_.addDetector(std::make_unique<MechanicalDetector>());

    replayManager_.setReader(reader_.get());
    replayManager_.setCameraSystem(&cameraSystem_);
    replayManager_.setDriverAutopilot(&driverAutopilot_);
    replayManager_.setCameraAutopilot(&cameraAutopilot_);
    replayManager_.setConfig(configManager_.get().replay);

    // Restore autopilot state
    {
        auto& cfg = configManager_.get();
        driverAutopilot_.setCustomWeights(cfg.customWeights);
        driverAutopilot_.setEnabledClasses(cfg.enabledClasses);
    }

    // Callbacks
    mainOverlay_.setOnFocusDriver([&](int driverId) {
        if (reader_) reader_->focusDriver(driverId);
    });

    camPanel_.setOnFocusCamera([&](int cameraType, int trackSideGroup) {
        if (reader_) reader_->focusCamera(cameraType, trackSideGroup, 0);
    });

    mainOverlay_.setOnTriggerReplay([&](int driverId, float gameTime, const std::string& driverName) {
        if (configManager_.get().replay.enabled) {
            replayManager_.triggerIncidentReplay(driverId, gameTime, 4, driverName);
        }
    });

    mainOverlay_.setOnSetAnchored([&](int driverId) {
        if (driverId >= 0) {
            anchoredCar_.setEnabled(true);
            anchoredCar_.anchorToDriver(driverId);
        } else {
            anchoredCar_.setEnabled(false);
            anchoredCar_.release();
        }
    });

    // UI state from config
    auto& cfg = configManager_.get();
    showDrivers_ = cfg.ui.showDrivers;
    showIncidents_ = cfg.ui.showIncidents;
    showCamera_ = cfg.ui.showCamera;
    showAutopilot_ = cfg.ui.showAutopilot;
    showReplay_ = cfg.ui.showReplay;

    lastTime_ = std::chrono::steady_clock::now();

    // Focus driver SHM
    gFocusShm = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
        0, sizeof(FocusedDriverInfo), L"Local\\LMUFocusedDriver");
    if (gFocusShm)
        gFocusShmData = MapViewOfFile(gFocusShm, FILE_MAP_WRITE, 0, 0, sizeof(FocusedDriverInfo));
    hFocusShm_ = gFocusShm;
    focusShmData_ = (FocusedDriverInfo*)gFocusShmData;

    // A restart must not leave stale bytes behind for readers: reset the slot
    // and publish a fresh heartbeat event so external tools can tell a live
    // writer from a frozen one (L42).
    if (focusShmData_) {
        focusShmData_->id = 0;
        focusShmData_->name[0] = '\0';
        focusShmData_->generation = 0;
    }
    hFocusChangedEvent_ = CreateEventW(nullptr, FALSE, FALSE, L"Local\\LMUFocusedDriverChanged");
    if (hFocusChangedEvent_) SetEvent(hFocusChangedEvent_);

    // Register atexit cleanup for abnormal termination (crash/kill)
    static bool atexitRegistered = false;
    if (!atexitRegistered) {
        std::atexit(cleanupFocusShm);
        atexitRegistered = true;
    }
}

void Application::mainLoop() {
    bool running = true;
    bool wasReplayActive = false;
    while (running) {
        auto now = std::chrono::steady_clock::now();
        float deltaTime = std::chrono::duration<float>(now - lastTime_).count();
        lastTime_ = now;

        MSG msg;
        while (PeekMessage(&msg, nullptr, 0U, 0U, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
            if (msg.message == WM_QUIT) running = false;
        }
        if (!running) break;

        auto state = reader_->poll();
        auto& cfg = configManager_.get();

        if (state) {
            driverListManager_.update(*state);
            if (prevGamePhase_ == 8 && state->gamePhase != 8) {
                incidentTracker_.clearAll();
                driverAutopilot_.reset();
            }
            prevGamePhase_ = state->gamePhase;
        }

        // Independent native incident samples must be consumed even between
        // REST standings polls. The camera/autopilot path below keeps its
        // original cadence. Never analyze the cached UI copy of a SHM impact.
        auto nativeSamples = reader_->takeIncidentSamples();
        if (!reader_->usesIndependentIncidentSamples() && state)
            nativeSamples.push_back(*state);
        const bool replayActive = replayManager_.isReplayActive();

        if (!cfg.replay.autoReplayEnabled) replayManager_.clearQueue();
        // Samples collected before a confirmed return to live may belong
        // to the replay timeline. Discard this boundary batch and re-seed.
        if (replayActive || wasReplayActive) {
            nativeSamples.clear();
            autoReplayGuard_.interruptRecovery();
            if (wasReplayActive && !replayActive) incidentDetector_.invalidateHistory();
        }
        wasReplayActive = replayActive;
        for (auto& sample : nativeSamples) {
            auto* detectionState = &sample;
            autoReplayGuard_.observe(*detectionState);
            auto detected = incidentDetector_.analyze(*detectionState);
            detectionState->newIncidents.insert(detectionState->newIncidents.end(),
                detected.begin(), detected.end());
            for (auto& inc : detectionState->newIncidents) {
                if (!inc.driverName.empty()) continue;
                for (const auto& d : detectionState->drivers) {
                    if (d.id == inc.driverId) { inc.driverName = d.name; break; }
                }
            }
            incidentTracker_.update(*detectionState);
            if (cfg.replay.enabled && cfg.replay.autoReplayEnabled) {
                for (const auto& inc : detectionState->newIncidents) {
                    if (inc.type != IncidentType::ACCIDENT ||
                        !accidentShown(cfg.replay, inc.severity)) continue;
                    ReplayIncidentEvent ev;
                    ev.driverId = inc.driverId;
                    ev.gameTime = inc.gameTime;
                    ev.priority = inc.replayPriority;
                    // Use the identity from the exact native incident sample,
                    // not the slower UI snapshot. Retain the recorded incident
                    // even if no verified REST target is currently available.
                    ev.driverName = inc.driverName;
                    if (reader_->supportsReplay() && reader_->canFocusDriver(ev.driverId, ev.driverName)) {
                        if (autoReplayGuard_.allowAndRemember(inc,*detectionState))
                            replayManager_.queueIncident(ev);
                        else
                            replayManager_.noteSuppressedAutomaticIncident(ev.driverId);
                    }
                }
            }
        }
        if (state && !replayActive) {
            cameraAutopilot_.onFlagChanged(state->isFullCourseYellow);
            driverAutopilot_.tick(deltaTime, *state, incidentTracker_, favoritesManager_);
        }

        replayManager_.setConfig(cfg.replay);
        replayManager_.tick(deltaTime, state.value_or(GameState{}));

        // Replay owns camera and driver selection throughout its transition states.
        const bool replayOwnsControl = replayManager_.isReplayActive();
        driverAutopilot_.setEnabled(cfg.driverAutopilotEnabled && !replayOwnsControl);
        driverAutopilot_.setSwitchInterval(cfg.driverAutopilotInterval);
        driverAutopilot_.setAccidentFocusEnabled(cfg.accidentFocusEnabled);
        driverAutopilot_.setMode(cfg.autopilotMode);

        cameraAutopilot_.setEnabled(cfg.cameraAutopilotEnabled && !replayOwnsControl);
        cameraAutopilot_.setSwitchInterval(cfg.cameraAutopilotInterval);
        cameraAutopilot_.setMinSwitchCooldown(cfg.cameraMinSwitchCooldown);

        if (state) {
            bool inReplay = replayOwnsControl;

            if (!inReplay && targetDriverId_ < 0 && !anchoredCar_.isAnchored() &&
                driverAutopilot_.isEnabled() && driverAutopilot_.getCurrentDriverId() >= 0) {
                int curId = driverAutopilot_.getCurrentDriverId();
                for (const auto& d : state->drivers) {
                    if (d.id == curId && (d.isPitting || d.status == DriverStatus::PIT)) {
                        driverAutopilot_.forceReselect();
                        break;
                    }
                }
            }

            int camTargetId = -1;
            CameraDef targetCam;

            if (inReplay) {
                // During replay, don't override camera
            } else if (anchoredCar_.isAnchored()) {
                camTargetId = anchoredCar_.getDriverId();
                targetCam = anchoredCar_.getActiveCamera();
            } else if (targetDriverId_ >= 0) {
                camTargetId = targetDriverId_;
                targetCam = cameraSystem_.getCurrent();
                if (targetCam.id <= 0) {
                    const DriverInfo* driver = nullptr;
                    for (const auto& d : state->drivers) {
                        if (d.id == camTargetId) { driver = &d; break; }
                    }
                    targetCam = cameraAutopilot_.getActiveCamera(targetDriverId_, driver);
                }
            } else if (driverAutopilot_.isEnabled() && driverAutopilot_.getCurrentDriverId() >= 0) {
                camTargetId = driverAutopilot_.getCurrentDriverId();
                cameraAutopilot_.tick(deltaTime);
                const DriverInfo* driver = nullptr;
                for (const auto& d : state->drivers) {
                    if (d.id == camTargetId) { driver = &d; break; }
                }
                targetCam = cameraAutopilot_.getActiveCamera(camTargetId, driver);
            }

            if (camTargetId >= 0) {
                cameraSystem_.applyCamera(targetCam, camTargetId);
            }

            // Write focused driver info for external tools
            if (focusShmData_) {
                ++focusShmData_->generation;
                focusShmData_->id = camTargetId;
                focusShmData_->name[0] = '\0';
                if (camTargetId > 0) {
                    for (const auto& d : state->drivers) {
                        if (d.id == camTargetId) {
                            strncpy(focusShmData_->name, d.name.c_str(), sizeof(focusShmData_->name) - 1);
                            focusShmData_->name[sizeof(focusShmData_->name) - 1] = '\0';
                            break;
                        }
                    }
                }
                if (hFocusChangedEvent_) SetEvent(hFocusChangedEvent_);
            }
        }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        if (ImGui::BeginMainMenuBar()) {
            if (ImGui::BeginMenu("Windows")) {
                ImGui::MenuItem("Drivers", nullptr, &showDrivers_);
                ImGui::MenuItem("Incidents", nullptr, &showIncidents_);
                ImGui::MenuItem("Camera", nullptr, &showCamera_);
                ImGui::MenuItem("Autopilot", nullptr, &showAutopilot_);
                ImGui::MenuItem("Replay", nullptr, &showReplay_);
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Overlays")) {
                auto& o = cfg.broadcastOverlays;
                ImGui::MenuItem("Race status", nullptr, &o.session);
                ImGui::MenuItem("Timing tower", nullptr, &o.standings);
                if (ImGui::BeginMenu("Timing tower mode")) {
                    const char* modes[] = {"Top 5 per class", "Overall top 5", "Rotate classes (12 s)", "Focused class"};
                    for (int i = 0; i < 4; ++i)
                        if (ImGui::MenuItem(modes[i], nullptr, o.towerMode == i)) o.towerMode = i;
                    ImGui::EndMenu();
                }
                ImGui::MenuItem("On Camera", nullptr, &o.focusedDriver);
                if (ImGui::BeginMenu("On Camera settings")) {
                    ImGui::SetNextItemWidth(190.0f);
                    ImGui::SliderInt("Scale", &o.onCameraScale, 70, 150, "%d%%");
                    if (ImGui::IsItemDeactivatedAfterEdit()) configManager_.saveIfDirty();
                    bool inherit=o.onCameraOpacity<0;
                    if (ImGui::Checkbox("Use global opacity", &inherit)) {
                        o.onCameraOpacity=inherit ? -1 : o.backgroundOpacity;
                        configManager_.saveIfDirty();
                    }
                    if (!inherit) {
                        ImGui::SetNextItemWidth(190.0f);
                        ImGui::SliderInt("Background opacity##camera", &o.onCameraOpacity, 0, 100, "%d%%");
                        if (ImGui::IsItemDeactivatedAfterEdit()) configManager_.saveIfDirty();
                    }
                    if (ImGui::MenuItem("Reset On Camera position")) mainOverlay_.resetOnCameraLayout();
                    ImGui::TextDisabled("Edit layout to move; scale sets bar size");
                    ImGui::EndMenu();
                }
                ImGui::MenuItem("Live / Replay", nullptr, &o.airStatus);
                ImGui::Separator();
                ImGui::MenuItem("Battle for position", nullptr, &o.battleGraphic);
                ImGui::MenuItem("Fastest lap", nullptr, &o.fastestGraphic);
                ImGui::MenuItem("Pit stop", nullptr, &o.pitGraphic);
                ImGui::Separator();
                ImGui::MenuItem("Autonomous mode only", nullptr, &o.autonomousOnly);
                ImGui::MenuItem("Always on top", nullptr, &o.alwaysOnTop);
                ImGui::SetNextItemWidth(190.0f);
                ImGui::SliderInt("Background opacity", &o.backgroundOpacity, 0, 100, "%d%%");
                if (ImGui::IsItemDeactivatedAfterEdit()) configManager_.saveIfDirty();
                int composed=0, fallback=0;
                for (auto* viewport : ImGui::GetPlatformIO().Viewports) {
                    const int status=ImGui_ImplDX11_GetCompositionStatus(viewport);
                    if (status>0) ++composed;
                    else if (status<0) ++fallback;
                }
                ImGui::TextDisabled("Alpha composition: %d active / %d fallback",composed,fallback);
                if (fallback>0) ImGui::TextColored(ImVec4(1,0.7f,0.2f,1),"Some overlays use opaque fallback");
                if (o.editLayout) ImGui::TextDisabled("Edit layout: opaque preview");
                ImGui::MenuItem("Edit layout", nullptr, &o.editLayout);
                if (ImGui::MenuItem("Reset layout")) mainOverlay_.resetBroadcastLayout();
                if (ImGui::MenuItem("Enable all")) o.session = o.standings = o.focusedDriver = o.airStatus = o.battleGraphic = o.fastestGraphic = o.pitGraphic = true;
                if (ImGui::MenuItem("Disable all")) o.session = o.standings = o.focusedDriver = o.airStatus = o.battleGraphic = o.fastestGraphic = o.pitGraphic = false;
                ImGui::TextDisabled(o.editLayout ? "Layout preview - disable before broadcast" :
                    "Live data panels hidden during managed replays / stale data");
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Connection")) {
                ImGui::Text("Source: %s", reader_->getSourceName().c_str());
                ImGui::Text("Status: %s", reader_->isConnected() ? "Connected" : "Disconnected");
                ImGui::TextWrapped("Shared Memory: %s", reader_->getSharedMemoryStatus().c_str());
                std::string srcName = reader_->getSourceName();
                if (srcName.find("REST") == std::string::npos) {
                    ImGui::TextColored(ImVec4(1, 0.8f, 0, 1), "Camera control: REST only");
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("Camera commands are only supported via the REST reader.\nSwitch data_source to \"rest\" in config.json for camera control.");
                }
                if (ImGui::Button("Reconnect")) {
                    handleReconnect();
                }
                ImGui::EndMenu();
            }
            if (ImGui::MenuItem("Manifiesto")) {
                showManifest_ = true;
            }
            ImGui::EndMainMenuBar();
        }

        // A snapshot polled before replay returned to live may still belong
        // to the replay timeline. Never present it as a fresh live graphic.
        mainOverlay_.render(showDrivers_, showIncidents_, showCamera_, showAutopilot_,
                           showReplay_,
                           highlightedDriverId_, targetDriverId_, deltaTime,
                           state.has_value() ? &state.value() : nullptr,
                           !replayActive && !replayOwnsControl);

        manifestWindow_.render(showManifest_);

        // Persist UI state (throttled to 1s)
        {
            static auto lastAutosave = std::chrono::steady_clock::now();
            auto& cfg = configManager_.get();
            cfg.ui.showDrivers = showDrivers_;
            cfg.ui.showIncidents = showIncidents_;
            cfg.ui.showCamera = showCamera_;
            cfg.ui.showAutopilot = showAutopilot_;
            cfg.ui.showReplay = showReplay_;
            cfg.customWeights = driverAutopilot_.getCustomWeights();
            cfg.enabledClasses = driverAutopilot_.getEnabledClasses();
            auto now = std::chrono::steady_clock::now();
            if (std::chrono::duration<float>(now - lastAutosave).count() >= 1.0f) {
                configManager_.saveIfDirty();
                lastAutosave = now;
            }
        }

        ImGui::Render();
        const float clearColor[4] = {0.08f, 0.08f, 0.10f, 1.00f};
        pd3dDeviceContext_->OMSetRenderTargets(1, &mainRenderTargetView_, nullptr);
        pd3dDeviceContext_->ClearRenderTargetView(mainRenderTargetView_, clearColor);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

        ImGuiIO& io = ImGui::GetIO();
        if (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable) {
            ImGui::UpdatePlatformWindows();
            ImGui::RenderPlatformWindowsDefault();
        }

        pSwapChain_->Present(1, 0);
        Sleep(1);
    }
}

void Application::handleReconnect() {
    autoReplayGuard_.interruptRecovery();
    mainOverlay_.resetBroadcastData();
    configManager_.saveIfDirty();
    reader_->disconnect();
    reader_ = ReaderFactory::create(configManager_.get());
    reader_->connect();
    cameraSystem_.setReader(reader_.get());
    replayManager_.setReader(reader_.get());
}

void Application::shutdown() {
    if (reader_) reader_->disconnect();
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();

    if (mainRenderTargetView_) { mainRenderTargetView_->Release(); mainRenderTargetView_ = nullptr; }
    if (pSwapChain_) { pSwapChain_->Release(); pSwapChain_ = nullptr; }
    if (pd3dDeviceContext_) { pd3dDeviceContext_->Release(); pd3dDeviceContext_ = nullptr; }
    if (pd3dDevice_) { pd3dDevice_->Release(); pd3dDevice_ = nullptr; }

    // Cleanup focus SHM (also clears globals so atexit doesn't double-free)
    cleanupFocusShm();
    gFocusShm = nullptr;
    gFocusShmData = nullptr;
    if (hFocusChangedEvent_) { CloseHandle(hFocusChangedEvent_); hFocusChangedEvent_ = nullptr; }
    hFocusShm_ = nullptr;
    focusShmData_ = nullptr;

    if (hwnd_) { DestroyWindow(hwnd_); hwnd_ = nullptr; }
    UnregisterClass(wc_.lpszClassName, wc_.hInstance);
}