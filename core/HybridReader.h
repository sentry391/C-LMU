#pragma once
#include "GameDataReader.h"
#include <memory>
#include <string>
#include <chrono>
#include <unordered_map>
#include <cstdint>
#include <thread>
#include "NativeSampleQueue.h"

class RESTReader;
#ifdef HAVE_LMU_SDK
class SHMReader;
#endif

// Native shared memory is authoritative for session, standings and physics.
 // REST provides complementary fields and translated camera/replay commands.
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
    std::vector<GameState> takeIncidentSamples() override;
    bool sendCameraCommand(int cameraId, int driverId) override;
    bool focusDriver(int slotId) override;
    bool canFocusDriver(int driverId, const std::string& expectedName = {}) const override;
    std::string getDriverIdentity(int driverId) const override;
    bool focusCamera(int cameraType, int trackSideGroup, int shouldAdvance = 0) override;
    bool toggleReplayMode() override;
    bool isReplayActive() override;
    std::optional<bool> queryReplayActive() override;
    bool supportsReplay() const override;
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
    // Build native-ID standings; REST metadata is optional, command IDs require
    // unique identity and compatible clocks. No REST position/time overwrite.
    static GameState buildNativeState(const GameState& native, const GameState* rest,
                                       std::unordered_map<int,int>& commandIds);
    static GameState nativeIncidentSample(const GameState& native);

private:
    std::unique_ptr<RESTReader> rest_;
#ifdef HAVE_LMU_SDK
    std::unique_ptr<SHMReader> shm_;
    std::jthread nativeWorker_;
    std::jthread metadataWorker_;
    void runNativeWorker(std::stop_token stop);
    void runMetadataWorker(std::stop_token stop, std::string baseUrl);
    mutable std::mutex metadataMutex_;
    std::optional<GameState> metadataLatest_;
    std::chrono::steady_clock::time_point metadataCapturedAt_{};
    uint64_t metadataGeneration_ = 0;
    uint64_t consumedMetadataGeneration_ = 0;
#endif
    NativeSampleQueue nativeQueue_;
    int lastMatchedDrivers_ = -1;
    std::chrono::steady_clock::time_point nextRestAttempt_{};
    std::chrono::steady_clock::time_point nextUiPublish_{};
    std::chrono::steady_clock::time_point restSampleAt_{};
    std::chrono::steady_clock::time_point shmSampleAt_{};
    std::optional<GameState> lastRest_;
    std::optional<GameState> lastShm_;
    std::vector<GameState> incidentSamplesPending_;
    bool nativeDiscontinuity_ = false;
    std::unordered_map<int,int> commandIds_;
    uint64_t incidentSamples_ = 0;
    uint64_t rejectedSamples_ = 0;
    void resetSampling();
    bool restFresh() const;
    std::optional<int> resolveCommandId(int driverId, const std::string& expectedName = {}) const;
};