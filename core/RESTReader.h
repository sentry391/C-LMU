#pragma once
#include "GameDataReader.h"
#include <string>
#include <windows.h>
#include <winhttp.h>
#include <nlohmann/json.hpp>
#include <chrono>

class RESTReader : public IGameDataReader {
public:
    explicit RESTReader(const std::string& baseUrl = "http://localhost:6397");
    ~RESTReader() override;

    bool connect() override;
    // Open a command transport without polling standings.
    bool connectTransport();
    const std::string& baseUrl() const { return baseUrl_; }
    void disconnect() override;
    bool isConnected() const override;
    std::string getSourceName() const override;

    std::optional<GameState> poll() override;
    bool sendCameraCommand(int cameraId, int driverId) override;
    bool focusDriver(int slotId) override;
    bool focusCamera(int cameraType, int trackSideGroup, int shouldAdvance = 0) override;
    bool toggleReplayMode() override;
    bool isReplayActive() override;
    std::optional<bool> queryReplayActive() override;
    bool supportsReplay() const override { return true; }
    bool setReplayTime(float seconds) override;

    // Public parsing seam for regression tests; no network calls.
    GameState parseStandings(const std::string& json);

    void setPollIntervalMs(int ms) {
        // Explicit clamp (L5): sane bounds, never below 16 ms (frame rate floor)
        // and never above 5 s so the caller cannot accidentally wedge polling.
        pollIntervalMs_ = (std::clamp)(ms, 16, 5000);
    }

private:
    std::string baseUrl_;
    std::string host_;
    int port_ = 6397;
    bool useSsl_ = false;
    HINTERNET hSession_ = nullptr;
    HINTERNET hConnect_ = nullptr;
    bool connected_ = false;
    int pollIntervalMs_ = 100;
    std::chrono::steady_clock::time_point lastPollTime_;

    bool parseUrl();
    std::string httpGet(const std::string& path);
    std::string httpGetInternal(const std::string& path);
    bool httpPut(const std::string& path);
    bool httpPost(const std::string& path, const std::string& body);
    void parseSessionInfo(GameState& state, const std::string& json);
    DriverInfo parseDriver(const nlohmann::json& j);
    Category classifyCategory(const std::string& carClass) const;
};
