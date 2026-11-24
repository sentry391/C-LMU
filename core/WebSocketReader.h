#pragma once
#include "GameDataReader.h"
#include <string>
#include <thread>
#include <mutex>
#include <atomic>
#include <optional>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#include <nlohmann/json.hpp>

class WebSocketReader : public IGameDataReader {
public:
    explicit WebSocketReader(const std::string& url = "ws://127.0.0.1:6398");
    ~WebSocketReader() override;

    bool connect() override;
    void disconnect() override;
    bool isConnected() const override;
    std::string getSourceName() const override;

    std::optional<GameState> poll() override;
    bool sendCameraCommand(int cameraId, int driverId) override;

private:
    std::string url_;
    std::string host_;
    int port_ = 6398;
    std::string path_ = "/";
    bool secure_ = false;

    HINTERNET hSession_ = nullptr;
    HINTERNET hWebSocket_ = nullptr;
    std::atomic<bool> connected_{false};
    std::atomic<bool> shutdown_{false};

    // Serialize public lifecycle calls and protect handle creation/cleanup.
    std::mutex lifecycleMutex_;
    std::mutex handlesMutex_;
    std::thread receiveThread_;
    std::mutex stateMutex_;
    std::optional<GameState> latestState_;

    bool parseUrl();
    bool connectInternal();
    void receiveLoop();
    void processMessage(const std::string& msg);
    void processStandings(const nlohmann::json& j);
    void processSessionInfo(const nlohmann::json& j);
    DriverInfo parseDriver(const nlohmann::json& j);
    Category classifyCategory(const std::string& carClass) const;
    
    // Internal helper to get state without locking (caller must hold lock)
    std::optional<GameState> getStateInternal() const { return latestState_; }
};
