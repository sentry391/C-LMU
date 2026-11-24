#pragma once
#include "GameDataReader.h"
#include <memory>
#include <string>
#include <chrono>

class RESTReader;
#ifdef HAVE_LMU_SDK
class SHMReader;
#endif

// HybridReader uses the REST API as the primary source for standings, session
// info and (crucially) all replay / camera commands, while optionally enriching
// each driver with real-time telemetry from shared memory when the LMU
// SharedMemory plugin is available. The REST API does not expose impact /
// off-track / wheel telemetry, so without the SHM enrichment incident
// detection degrades to basic scoring data.
class HybridReader : public IGameDataReader {
public:
    explicit HybridReader(std::unique_ptr<RESTReader> primary,
#ifdef HAVE_LMU_SDK
                          std::unique_ptr<SHMReader> telemetry = nullptr);
#else
                          std::nullptr_t = nullptr);
#endif
    ~HybridReader() override;

    bool connect() override;
    void disconnect() override;
    bool isConnected() const override;
    std::string getSourceName() const override;
    std::string getSharedMemoryStatus() const override;

    std::optional<GameState> poll() override;
    bool usesIndependentIncidentSamples() const override;
    std::optional<GameState> takeIncidentSample() override;
    bool sendCameraCommand(int cameraId, int driverId) override;
    bool focusDriver(int slotId) override;
    bool focusCamera(int cameraType, int trackSideGroup, int shouldAdvance = 0) override;
    bool toggleReplayMode() override;
    bool isReplayActive() override;
    std::optional<bool> queryReplayActive() override;
    bool supportsReplay() const override { return true; }
    bool setReplayTime(float seconds) override;

    // Enriches `primary` (REST-based) with every piece of data `telemetry`
    // (LMU native shared memory) provides, never the other way around: fields
    // REST cannot provide (battery, compounds, tyre pressure/temp/wear) keep
    // the SHM value, and fields REST does provide are taken from SHM when
    // fresher. Returns the number of drivers enriched.
    static int mergeTelemetry(GameState& primary, const GameState& telemetry,
                              std::vector<int>* matchedIds = nullptr);
    static std::optional<GameState> buildIncidentSample(const GameState& standings,
                                                        const GameState& telemetry);

private:
    std::unique_ptr<RESTReader> rest_;
#ifdef HAVE_LMU_SDK
    std::unique_ptr<SHMReader> shm_;
#endif
    bool telemetryConnected_ = false;
    bool warnedNoMatch_ = false;
    int lastMatchedDrivers_ = -1;
    std::chrono::steady_clock::time_point nextShmAttempt_{};
    std::chrono::steady_clock::time_point nextShmPoll_{};
    std::chrono::steady_clock::time_point restSampleAt_{};
    std::chrono::steady_clock::time_point shmSampleAt_{};
    std::optional<GameState> lastRest_;
    std::optional<GameState> lastShm_;
    std::optional<GameState> incidentSample_;
    uint64_t incidentSamples_ = 0;
    uint64_t rejectedSamples_ = 0;
    void resetSampling();
};