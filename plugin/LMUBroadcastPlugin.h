#pragma once
#include "../DOCS/InternalsPlugin.hpp"
#include "../data/lmu_structures.h"
#include <windows.h>
#include <string>
#include <unordered_map>

struct BroadcastControl {
    // H2: shared cross-process. Scalar (4-byte) fields are read/written with
    // Interlocked*, 1-byte flags via volatile loads/stores, and the char
    // buffers under the flag/event ordering, so neither side of the mapping
    // can observe a torn value. Member types intentionally kept the same size
    // (volatile does not change layout) so the ABI matches the broadcast app.
    volatile LONG commandId;
    volatile int targetDriverId;
    volatile int cameraType;
    volatile bool setCamera;
    char message[256];
    volatile bool displayMessage;
    volatile bool pluginActive;
    volatile LONG lastCommandProcessed;
    char statusMessage[256];
};

// H2: atomic accessors for the shared 4-byte control fields (a plain int
// read/write is not guaranteed atomic or ordered across processes).
static inline int ctlLoadInt(const volatile int* p) {
    return static_cast<int>(InterlockedCompareExchange(
        const_cast<volatile LONG*>(reinterpret_cast<const volatile LONG*>(p)), 0, 0));
}
static inline void ctlStoreInt(volatile int* p, int v) {
    InterlockedExchange(reinterpret_cast<volatile LONG*>(p), static_cast<LONG>(v));
}
static inline LONG ctlLoadLong(const volatile LONG* p) {
    return InterlockedCompareExchange(const_cast<volatile LONG*>(p), 0, 0);
}
static inline void ctlStoreLong(volatile LONG* p, LONG v) {
    InterlockedExchange(p, v);
}

class LMUBroadcastPlugin : public InternalsPluginV08 {
public:
    LMUBroadcastPlugin();
    ~LMUBroadcastPlugin();

    // Game flow
    void Startup(long version) override;
    void Shutdown() override;
    void Load() override;
    void Unload() override;
    void StartSession() override;
    void EndSession() override;
    void EnterRealtime() override;
    void ExitRealtime() override;

    // Data output
    bool WantsScoringUpdates() override { return true; }
    void UpdateScoring(const ScoringInfoV01& info) override;

    long WantsTelemetryUpdates() override { return 1; }
    void UpdateTelemetry(const TelemInfoV01& info) override;

    // Camera control
    unsigned char WantsToViewVehicle(CameraControlInfoV01& camControl) override;

    // Message display
    bool WantsToDisplayMessage(MessageInfoV01& msgInfo) override;

private:
    bool initControlMemory();
    void closeControlMemory();
    bool initDamageMemory();
    void closeDamageMemory();
    void processCommands();

    HANDLE hMapFile_;
    HANDLE hEvent_;
    BroadcastControl* control_;
    HANDLE hMapEvent_;

    // Damage tracking
    HANDLE hMapDamage_;
    PluginDamageEntry* damageData_;
    HANDLE hDamageEvent_;

    long version_;
    bool active_;
    int currentTargetDriver_;
    double lastImpactET_[PLUGIN_DAMAGE_ENTRIES] = {};
};
