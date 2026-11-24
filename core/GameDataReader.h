#pragma once
#include "data/types.h"
#include <vector>
#include <optional>

class IGameDataReader {
public:
    virtual ~IGameDataReader() = default;
    virtual bool connect() = 0;
    virtual void disconnect() = 0;
    virtual bool isConnected() const = 0;
    virtual std::string getSourceName() const = 0;
    virtual std::string getSharedMemoryStatus() const { return "Not available in this data source/build"; }

    virtual std::optional<GameState> poll() = 0;

    // Hybrid readers can deliver fresh incident samples independently of UI
    // standings. The caller consumes each sample at most once after poll().
    virtual bool usesIndependentIncidentSamples() const { return false; }
    virtual std::optional<GameState> takeIncidentSample() { return std::nullopt; }
    virtual std::vector<GameState> takeIncidentSamples() {
        std::vector<GameState> batch;
        if (auto sample = takeIncidentSample()) batch.push_back(std::move(*sample));
        return batch;
    }
    virtual bool sendCameraCommand(int cameraId, int driverId) = 0;

    // Focus a specific driver without changing camera type
    virtual bool focusDriver(int slotId) { return false; }
    // Optional identity guard for drivers whose public IDs differ from the command API.
    virtual bool canFocusDriver(int, const std::string& = {}) const { return true; }
    virtual std::string getDriverIdentity(int) const { return {}; }

    // Set camera by type and track side group
    // cameraType: 1=onboard(capó), 2=bumper, 3=swingman, 4=TV1
    // trackSideGroup: 1=default, shouldAdvance: 0=no
    virtual bool focusCamera(int cameraType, int trackSideGroup, int shouldAdvance = 0) { return false; }

    // Replay commands (default no-op for non-REST readers)
    virtual bool toggleReplayMode() { return false; }
    virtual bool isReplayActive() { return false; }
    // nullopt means unsupported or unavailable; never assume live on failure.
    virtual std::optional<bool> queryReplayActive() { return std::nullopt; }
    virtual bool supportsReplay() const { return false; }
    virtual bool setReplayTime(float seconds) { return false; }
};
