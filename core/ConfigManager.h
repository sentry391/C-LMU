#pragma once
#include "data/types.h"
#include <string>
#include <vector>
#include <set>
#include <nlohmann/json.hpp>

struct AppConfig {
    std::string dataSource = "rest";
    bool driverAutopilotEnabled = true;
    float driverAutopilotInterval = 8.0f;
    bool accidentFocusEnabled = true;
    float accidentHoldDuration = 4.0f;
    bool cameraAutopilotEnabled = true;
    float cameraAutopilotInterval = 6.0f;
    float cameraMinSwitchCooldown = 15.0f;
    std::set<int> favoriteDrivers;
    std::set<Category> enabledClasses = {
        Category::HYPERCAR, Category::LMP2, Category::LMP3, Category::LMGT3, Category::LMGTE
    };
    AutopilotWeights customWeights;
    AutopilotMode autopilotMode = AutopilotMode::BALANCED;
    struct {
        int port = 5606;
        std::string address = "127.0.0.1";
    } udp;
    struct {
        std::string name = "LMU_Data";
    } sharedMemory;
    struct {
        std::string apiUrl = "http://localhost:6397";
    } rest;
    struct {
        std::string url = "ws://127.0.0.1:6398";
    } websocket;
    ReplayConfig replay;
    struct {
        bool session = false;
        bool standings = false;
        bool focusedDriver = false;
        bool airStatus = false;
        bool battleGraphic = false;
        bool fastestGraphic = false;
        bool pitGraphic = false;
        int towerMode = 0; // classes, overall, rotate, focused class
        bool autonomousOnly = true;
        bool editLayout = false;
        bool alwaysOnTop = true;
        int backgroundOpacity = 100; // percent, live background alpha
        int onCameraScale = 100; // 70-150 percent
        int onCameraOpacity = -1; // -1 inherits the global background opacity
    } broadcastOverlays;
    struct {
        bool showDrivers = true;
        bool showIncidents = true;
        bool showCamera = true;
        bool showAutopilot = true;
        bool showReplay = true;
    } ui;
};

class ConfigManager {
public:
    ConfigManager(const std::string& path = "config.json");

    bool load();
    bool save();

    AppConfig& get() { return config_; }
    const AppConfig& get() const { return config_; }

    void setFavoriteDrivers(const std::set<int>& ids);
    void toggleFavorite(int driverId);

    // Persists only if something changed since the last save/load.
    bool saveIfDirty();
    void markSaved();

private:
    std::string path_;
    AppConfig config_;
    std::string lastSavedDump_;
    nlohmann::json toJson() const;
    void fromJson(const nlohmann::json& j);
};
