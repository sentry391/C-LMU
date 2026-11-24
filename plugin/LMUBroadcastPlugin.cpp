#include "LMUBroadcastPlugin.h"
#include "../data/lmu_structures.h"
#include <cstring>
#include <cstdio>

#define CONTROL_MEM_NAME  L"Local\\LMU_Broadcast_Control"
#define CONTROL_EVENT_NAME "Local\\LMU_Broadcast_Control_Event"
#define DATA_EVENT_NAME    "Local\\LMU_Broadcast_Data_Event"
#define DAMAGE_MEM_NAME   L"Local\\LMU_Broadcast_Damage"
#define DAMAGE_EVENT_NAME  "Local\\LMU_Broadcast_Damage_Event"

// ======================================================================
// Construction / destruction
// ======================================================================

LMUBroadcastPlugin::LMUBroadcastPlugin()
    : hMapFile_(NULL), hEvent_(NULL), control_(nullptr), hMapEvent_(NULL),
      hMapDamage_(NULL), damageData_(nullptr), hDamageEvent_(NULL),
      version_(0), active_(false), currentTargetDriver_(-1)
{
    for (double& et : lastImpactET_) et = -1.0;
}

LMUBroadcastPlugin::~LMUBroadcastPlugin()
{
    closeDamageMemory();
    closeControlMemory();
}

// ======================================================================
// Shared memory setup
// ======================================================================

bool LMUBroadcastPlugin::initControlMemory()
{
    // Create shared memory for control data
    hMapFile_ = CreateFileMappingW(
        INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE,
        0, sizeof(BroadcastControl), CONTROL_MEM_NAME);

    if (!hMapFile_) return false;

    control_ = (BroadcastControl*)MapViewOfFile(
        hMapFile_, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(BroadcastControl));

    if (!control_) {
        CloseHandle(hMapFile_);
        hMapFile_ = NULL;
        return false;
    }

    // Only reset on first creation (not on subsequent opens by the same process)
    if (GetLastError() != ERROR_ALREADY_EXISTS) {
        memset(control_, 0, sizeof(BroadcastControl));
        InterlockedExchange(&control_->commandId, 0);
        ctlStoreLong(&control_->lastCommandProcessed, 0);
        control_->pluginActive = true;
        strcpy_s(control_->statusMessage, "Plugin loaded");
    } else {
        control_->pluginActive = true;
        strcpy_s(control_->statusMessage, "Plugin reconnected");
    }

    // Event to signal data availability to broadcast app
    hEvent_ = CreateEventA(NULL, FALSE, FALSE, DATA_EVENT_NAME);
    if (!hEvent_) {
        UnmapViewOfFile(control_);
        CloseHandle(hMapFile_);
        control_ = nullptr;
        hMapFile_ = NULL;
        return false;
    }

    // Event to receive commands from broadcast app
    hMapEvent_ = CreateEventA(NULL, FALSE, FALSE, CONTROL_EVENT_NAME);
    if (!hMapEvent_) {
        // Event creation failed: release everything taken above so no handle
        // leaks out of a half-initialized control mapping.
        UnmapViewOfFile(control_);
        CloseHandle(hMapFile_);
        CloseHandle(hEvent_);
        control_ = nullptr;
        hMapFile_ = NULL;
        hEvent_ = NULL;
        return false;
    }

    return true;
}

void LMUBroadcastPlugin::closeControlMemory()
{
    if (control_) {
        control_->pluginActive = false;
        UnmapViewOfFile(control_);
        control_ = nullptr;
    }
    if (hMapFile_) { CloseHandle(hMapFile_); hMapFile_ = NULL; }
    if (hEvent_)   { CloseHandle(hEvent_);   hEvent_ = NULL; }
    if (hMapEvent_){ CloseHandle(hMapEvent_);hMapEvent_ = NULL; }
}

bool LMUBroadcastPlugin::initDamageMemory()
{
    size_t sz = sizeof(PluginDamageEntry) * PLUGIN_DAMAGE_ENTRIES;
    hMapDamage_ = CreateFileMappingW(
        INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE,
        0, static_cast<DWORD>(sz), DAMAGE_MEM_NAME);
    if (!hMapDamage_) return false;

    damageData_ = static_cast<PluginDamageEntry*>(MapViewOfFile(
        hMapDamage_, FILE_MAP_ALL_ACCESS, 0, 0, sz));
    if (!damageData_) {
        CloseHandle(hMapDamage_);
        hMapDamage_ = NULL;
        return false;
    }

    if (GetLastError() != ERROR_ALREADY_EXISTS) {
        memset(damageData_, 0, sz);
        for (int i = 0; i < PLUGIN_DAMAGE_ENTRIES; ++i)
            damageData_[i].mID = -1;
    }

    hDamageEvent_ = CreateEventA(NULL, FALSE, FALSE, DAMAGE_EVENT_NAME);
    if (!hDamageEvent_) {
        // Event creation failed: release the damage mapping so no handle or
        // view survives a failed init (M27).
        UnmapViewOfFile(damageData_);
        CloseHandle(hMapDamage_);
        damageData_ = nullptr;
        hMapDamage_ = NULL;
        return false;
    }
    return true;
}

void LMUBroadcastPlugin::closeDamageMemory()
{
    if (damageData_) { UnmapViewOfFile(damageData_); damageData_ = nullptr; }
    if (hMapDamage_) { CloseHandle(hMapDamage_); hMapDamage_ = NULL; }
    if (hDamageEvent_) { CloseHandle(hDamageEvent_); hDamageEvent_ = NULL; }
}

// ======================================================================
// Command processing (called from callbacks)
// ======================================================================

void LMUBroadcastPlugin::processCommands()
{
    if (!control_) return;

    LONG cmd = ctlLoadLong(&control_->commandId);
    if (cmd == ctlLoadLong(&control_->lastCommandProcessed)) return;

    // Process camera command
    if (control_->setCamera) {
        currentTargetDriver_ = ctlLoadInt(&control_->targetDriverId);
        control_->setCamera = false;
    }

    ctlStoreLong(&control_->lastCommandProcessed, cmd);
}

// ======================================================================
// Game flow callbacks
// ======================================================================

void LMUBroadcastPlugin::Startup(long version)
{
    version_ = version;
    active_ = false;
    currentTargetDriver_ = -1;
}

void LMUBroadcastPlugin::Shutdown()
{
    closeDamageMemory();
    closeControlMemory();
}

void LMUBroadcastPlugin::Load()
{
    // LMU may call Load again for a track change without an intervening Unload.
    // Release any previously opened mappings/events first so the re-init below
    // cannot leak the old handles (M28).
    closeDamageMemory();
    closeControlMemory();

    if (!initControlMemory()) return;
    if (!initDamageMemory()) {
        closeControlMemory();
        return;
    }
    strcpy_s(control_->statusMessage, "Track loaded");
}

void LMUBroadcastPlugin::Unload()
{
    closeDamageMemory();
    closeControlMemory();
}

void LMUBroadcastPlugin::StartSession()
{
    active_ = true;
    for (double& et : lastImpactET_) et = -1.0;
    if (control_) strcpy_s(control_->statusMessage, "Session started");

    // Reset damage tracking
    if (damageData_) {
        size_t sz = sizeof(PluginDamageEntry) * PLUGIN_DAMAGE_ENTRIES;
        memset(damageData_, 0, sz);
        for (int i = 0; i < PLUGIN_DAMAGE_ENTRIES; ++i) {
            damageData_[i].mID = -1;
            lastImpactET_[i] = -1.0;
        }
    }
}

void LMUBroadcastPlugin::EndSession()
{
    active_ = false;
    if (control_) strcpy_s(control_->statusMessage, "Session ended");
}

void LMUBroadcastPlugin::EnterRealtime()
{
    if (control_) strcpy_s(control_->statusMessage, "On track");
}

void LMUBroadcastPlugin::ExitRealtime()
{
    if (control_) strcpy_s(control_->statusMessage, "Off track");
}

// ======================================================================
// Scoring updates (called ~5 times/sec)
// ======================================================================

void LMUBroadcastPlugin::UpdateScoring(const ScoringInfoV01& info)
{
    processCommands();

    // Signal broadcast app that new data + damage data are available
    if (hEvent_) SetEvent(hEvent_);
    if (hDamageEvent_) SetEvent(hDamageEvent_);
}

// ======================================================================
// Telemetry updates (called per-vehicle each frame)
// ======================================================================

void LMUBroadcastPlugin::UpdateTelemetry(const TelemInfoV01& info)
{
    processCommands();

    if (!damageData_) return;

    // Locate this vehicle's damage slot. The hash home (mID % entries) can
    // collide between two cars; instead of overwriting (which would mix two
    // cars' accumulators in one cell) reuse the cell this mID already owns, or
    // take a free (-1) cell on a miss. Only if the entire table is busy do we
    // fall back to the hash home.
    auto isFree = [](const PluginDamageEntry& e) { return e.mID == -1; };
    int home = (info.mID % PLUGIN_DAMAGE_ENTRIES + PLUGIN_DAMAGE_ENTRIES) % PLUGIN_DAMAGE_ENTRIES;
    int idx = home;

    int owned = -1, free = -1;
    for (int i = 0; i < PLUGIN_DAMAGE_ENTRIES; ++i) {
        if (damageData_[i].mID == info.mID) { owned = i; break; }
        if (free < 0 && isFree(damageData_[i])) free = i;
    }
    if (owned >= 0) idx = owned;
    else if (free >= 0) idx = free;

    auto& entry = damageData_[idx];

    // Slot re-occupation: this table cell now names a different car. The
    // impact magnitudes are per-current-occupant, so reset them instead of
    // letting the accumulator grow forever across occupants (M29).
    if (entry.mID != info.mID) {
        entry.mMaxImpactMagnitude = 0.0f;
        entry.mAccumulatedImpactMagnitude = 0.0f;
        lastImpactET_[idx] = -1.0;
    }
    entry.mID = info.mID;

    // The SDK keeps the last impact latched across telemetry frames. Count it
    // once per distinct impact timestamp, not once per frame.
    constexpr double IMPACT_ET_HYSTERESIS_SECONDS = 0.25;
    const bool newImpact = info.mLastImpactMagnitude > 0.03 &&
        info.mLastImpactET > lastImpactET_[idx] + IMPACT_ET_HYSTERESIS_SECONDS;
    if (newImpact) {
        lastImpactET_[idx] = info.mLastImpactET;
        // Shared-memory ABI stores these accumulators as float; make the
        // precision conversion explicit at the boundary.
        const float impactMagnitude = static_cast<float>(info.mLastImpactMagnitude);
        if (impactMagnitude > entry.mMaxImpactMagnitude)
            entry.mMaxImpactMagnitude = impactMagnitude;
        entry.mAccumulatedImpactMagnitude += impactMagnitude;
    }

    // Copy dent severity and detached state
    memcpy(entry.mDentSeverity, info.mDentSeverity, sizeof(info.mDentSeverity));
    entry.mDetached = info.mDetached;
}

// ======================================================================
// Camera control via WantsToViewVehicle
// ======================================================================

unsigned char LMUBroadcastPlugin::WantsToViewVehicle(CameraControlInfoV01& camControl)
{
    if (currentTargetDriver_ < 0) return 0;

    camControl.mID = currentTargetDriver_;
    camControl.mCameraType = (control_ && ctlLoadInt(&control_->cameraType) >= 0)
        ? ctlLoadInt(&control_->cameraType) : 0;

    return 1; // set ID and camera type
}

// ======================================================================
// Message display
// ======================================================================

bool LMUBroadcastPlugin::WantsToDisplayMessage(MessageInfoV01& msgInfo)
{
    if (!control_ || !control_->displayMessage) return false;

    strncpy_s(msgInfo.mText, sizeof(msgInfo.mText), control_->message, _TRUNCATE);
    msgInfo.mDestination = 0; // message center
    msgInfo.mTranslate = 0;
    control_->displayMessage = false;

    return true;
}
