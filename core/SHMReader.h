#pragma once
#include "GameDataReader.h"
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <chrono>
#include <cstdint>

struct SharedMemoryLayout;   // defined in SharedMemoryInterface.hpp (SDK)
struct SharedMemoryObjectOut;
class SharedMemoryLock;

class SHMReader : public IGameDataReader {
public:
    explicit SHMReader(const std::string& mapName = "LMU_Data");
    ~SHMReader() override;

    bool connect() override;
    void disconnect() override;
    bool isConnected() const override;
    std::string getSourceName() const override;
    std::string getSharedMemoryStatus() const override;

    std::optional<GameState> poll() override;
    bool sendCameraCommand(int cameraId, int driverId) override;

    // Shared core of the reader (test seam): builds a GameState out of a
    // caller-provided, already-coherent snapshot. In production the snapshot is
    // captured from LMU_Data under the native SharedMemoryLock (see poll());
    // tests drive every reader behavior (newness gating, rollback, slot
    // identity resets) through this method without any OS-level sync object.
    //
    // Unless `forceProcess` is true the snapshot is consumed ONLY when at least
    // one of SME_UPDATE_SCORING / SME_UPDATE_TELEMETRY is set in
    // snap.generic.events (the SDK's "new publish" marker); this is what
    // guarantees a snapshot with no new update is never reprocessed. The
    // degraded fallback path (no native lock/event) sets `forceProcess` and
    // performs its own dedupe on mCurrentET instead.
    std::optional<GameState> processSnapshot(const SharedMemoryObjectOut& snap,
                                             bool forceProcess = false);
    // Testable change detection for the current SDK's lock-protected polling.
    static bool hasChangedSnapshot(const SharedMemoryObjectOut& previous,
                                   const SharedMemoryObjectOut& current);

private:
    // Occupant fingerprint of a slot. Primary key is mSteamID (stable for
    // online humans). When mSteamID == 0 (AI / offline) we fall back to a
    // best-effort driverName+vehicleName fingerprint.
    struct SlotFingerprint {
        unsigned long long steamId = 0;
        std::string driverName;
        std::string vehicleName;
    };

    std::string mapName_;
    void* hMapFile_ = nullptr;
    void* hEvent_ = nullptr;   // LMU_Data_Event (native wake-up signal)
    bool mapWritable_ = false;
    bool connected_ = false;
    bool syncEnabled_ = false; // simulator's native lock is available
    SharedMemoryLayout* layout_ = nullptr;
    std::unique_ptr<SharedMemoryLock> lock_; // LMU_SharedMemoryLockData

    // Local, coherent snapshot of the last published update. All downstream
    // processing reads only this copy, so scoring/telemetry/generic always come
    // from a single atomic capture and never from different publishes.
    std::unique_ptr<SharedMemoryObjectOut> copied_;
    std::string connectionError_;
    std::uint64_t receivedFrames_ = 0;
    std::uint64_t pollAttempts_ = 0;
    std::uint64_t lockBusyCount_ = 0;
    std::chrono::steady_clock::time_point lastFrameAt_{};
    int lastTelemetryVehicles_ = 0;
    long lastGameVersion_ = 0;
    std::optional<GameState> processReceivedSnapshot(bool forceProcess = false);

    // Persistent per-driver crash state (survives the per-frame DriverInfo copies).
    std::unordered_map<int, double> lastImpactETByDriver_;
    std::unordered_map<int, double> accumulatedDamageByDriver_;
    std::unordered_map<int, double> maxImpactByDriver_;

    // Per-slot occupant identity, used to reset per-slot state when a slot is
    // re-occupied by a different vehicle/pilot (mID is documented as reusable).
    std::unordered_map<int, SlotFingerprint> slotIdentity_;

    // Session clock of the last processed snapshot. Used ONLY to detect a
    // rollback (new session); it is NOT the newness/dedupe key (that role is
    // played by the SME_UPDATE_* event flags captured under the lock).
    double prevET_ = 0.0;

    // Green-flag boundary (spec "Green flag ET"): session ET of the FIRST
    // observed mGamePhase == 5 snapshot. Any SDK impact whose mLastImpactET is
    // BEFORE this instant is pre-green (formation lap / latched from before we
    // started reading) and must never surface as an incident; impacts at/after
    // it are eligible. 0 = green flag not yet observed this session.
    double greenFlagET_ = 0.0;
    // mGamePhase of the last processed snapshot. Detects the transition into
    // green (greenFlagET_ capture) and is wiped on rollback with it.
    int lastGamePhase_ = -1;

    bool captureSnapshot(); // native: lock + copy + consume flags; false = nothing new
    void clearConsumedEvents(); // write the consumed flags back under the lock
    void copySnapshotUnconditional(SharedMemoryObjectOut& dst, const SharedMemoryObjectOut& src);

    Category classifyCategory(const std::string& carClass) const;
};
