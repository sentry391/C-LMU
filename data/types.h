#pragma once
#include <optional>
#include <string>
#include <vector>
#include <set>
#include <cstdint>
#include <array>
#include <deque>
#include <cmath>
#include <unordered_map>
#include <functional>

struct Vector3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
};

inline Vector3 operator-(const Vector3& a, const Vector3& b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
inline float lengthSq(const Vector3& v) { return v.x * v.x + v.y * v.y + v.z * v.z; }
inline float length(const Vector3& v) { return std::sqrt(lengthSq(v)); }

enum class Category : uint8_t {
    HYPERCAR,
    LMP2,
    LMP3,
    LMGT3,
    LMGTE,
    UNKNOWN,
    IC = 6
};

enum class DriverStatus : uint8_t {
    RUNNING,
    PIT,
    DNF,
    DSQ,
    UNKNOWN
};

enum class IncidentType : uint8_t {
    ACCIDENT,
    DNF,
    DSQ,
    PENALTY,
    PIT_STOP,
    FLAG,
    MECHANICAL,
    OFF_TRACK,
    IMPACT,
    SPIN,
    WHEEL_LOCK,
    LOSS_CONTROL,
    SLOW_CAR,
    YELLOW_FLAG,
    MULTI_CAR,
    DAMAGE,
    STOPPED,
    UNKNOWN
};

// Surface type of each wheel contact patch (mirrors TelemWheelV01::mSurfaceType)
enum class SurfaceType : uint8_t {
    DRY = 0,
    WET = 1,
    GRASS = 2,
    DIRT = 3,
    GRAVEL = 4,
    RUMBLE_STRIP = 5,
    SPECIAL = 6,
    UNKNOWN = 255
};

enum class Severity : uint8_t {
    LIGHT = 0,      // ACCIDENT_LEVE
    MODERATE = 1,   // ACCIDENT_MEDIO
    SEVERE = 2,     // ACCIDENT_FUERTE
    CRITICAL = 3    // ACCIDENT_MUY_FUERTE
};

enum class CameraType : uint8_t {
    TV1,
    TV2,
    TV3,
    HELICOPTER,
    TRACKSIDE,
    ONBOARD,
    BUMPER,
    SWINGMAN,
    PITSTOP,
    UNKNOWN
};

enum class AutopilotMode : uint8_t {
    BALANCED,
    LEADER_ONLY,
    MAX_ACTION,
    WHOLE_GRID,
    CUSTOM
};

enum class RacePhase : uint8_t {
    COUNTDOWN,
    START,
    MID_RACE,
    CLOSING_LAPS,
    FINISH,
    UNKNOWN
};

// Live tyre state of a single wheel (mirrors the official TelemWheelV01 fields).
// Order: [0]=FL, [1]=FR, [2]=RL, [3]=RR.
struct WheelTelemetry {
    float pressure = 0.0f;      // mPressure (kPa)
    std::array<float, 3> temperature = {0.0f, 0.0f, 0.0f}; // mTemperature[3] (Kelvin)
    float wear = 0.0f;          // mWear (0.0-1.0)
};

struct DriverInfo {
    int id = 0;
    std::string name;
    std::string team;
    std::string carClass;
    Category category = Category::UNKNOWN;
    int position = 0;
    int positionClass = 0;
    float lastLapTime = 0.0f;
    float bestLapTime = 0.0f;
    float lapDelta = 0.0f;
    float speed = 0.0f;
    float gapLeader = 0.0f;
    float gapNext = 0.0f;
    int lapsCompleted = 0;
    DriverStatus status = DriverStatus::UNKNOWN;
    bool isPitting = false;
    bool isFavorite = false;
    int positionChange = 0;
    int sector = 0;
    float lapDistance = 0.0f;
    int pitStops = 0;

    // Standings presentation: keep race number distinct from command slot ID.
    std::string carNumber;
    std::string carName;
    bool hasSpeed = false;
    bool hasPitStops = false;
    bool hasFuelPercent = false;
    std::optional<float> virtualEnergyPercent;
    std::optional<int> lapsBehindLeader;
    std::optional<int> lapsBehindNext;
    bool hasGapLeader = false;
    bool hasGapNext = false;

    bool hasNativeTelemetry = false; // matched native physics record, not scoring only

    // Extended SHM data
    float fuelLiters = 0.0f;
    float fuelPercent = 0.0f;
    float fuelCapacity = 0.0f;
    std::string frontTireCompound;
    std::string rearTireCompound;
    float batteryPercent = 0.0f;
    float batterySoC = 0.0f;
    int penaltyCount = 0;
    int penaltyLapsLeft = 0;
    std::string penaltyType;
    float cuts = 0.0f;
    int cutsPoints = 0;
    double lastImpactMagnitude = 0.0;
    double lastImpactET = 0.0;
    bool hasImpact = false;
    double damageMaxImpact = 0.0;
    double damageAccumulatedImpact = 0.0;
    double rpm = 0.0;
    long gear = 0;

    // Native telemetry for collision detection
    float brakeInput = 0.0f;
    float throttleInput = 0.0f;
    float steerInput = 0.0f;
    float yawRate = 0.0f;
    float gForceLong = 0.0f;
    float gForceLat = 0.0f;
    float wheelSpeedFL = 0.0f;
    float wheelSpeedFR = 0.0f;
    float wheelSpeedRL = 0.0f;
    float wheelSpeedRR = 0.0f;
    bool isControlUnderway = false;

    // ---- Official LMU Shared Memory (TelemInfoV01) extended data ----
    // Wheel state per corner (FL, FR, RL, RR)
    std::array<SurfaceType, 4> wheelSurface = {
        SurfaceType::DRY, SurfaceType::DRY, SurfaceType::DRY, SurfaceType::DRY
    };
    std::array<bool, 4> wheelFlat = {false, false, false, false};
    std::array<bool, 4> wheelDetached = {false, false, false, false};
    // wheel rotation (rad/s) from mWheel[i].mRotation
    std::array<float, 4> wheelRotation = {0.0f, 0.0f, 0.0f, 0.0f};
    std::array<float, 4> wheelBrakePressure = {0.0f, 0.0f, 0.0f, 0.0f};
    std::array<float, 4> wheelLongPatchVel = {0.0f, 0.0f, 0.0f, 0.0f}; // m/s, m/s
    std::array<float, 4> wheelLatPatchVel = {0.0f, 0.0f, 0.0f, 0.0f};
    // Live tyre pressure / temperature / wear per corner (mWheel[i]).
    std::array<WheelTelemetry, 4> wheels = {};

    // Dent severity at 8 locations (0=none, 1=some, 2=more) - mDentSeverity[]
    std::array<uint8_t, 8> dentSeverity = {0, 0, 0, 0, 0, 0, 0, 0};
    bool hasDetachedParts = false;   // mDetached (any non-wheel part detached)
    double lastImpactMagnitudeOfficial = 0.0; // always from SDK, no heuristic
    Vector3 lastImpactPos;            // mLastImpactPos (world space)
    Vector3 worldPos;                 // mPos (current world position)

    // Local dynamics (m/s, m/s^2, rad/s)
    Vector3 localVel;                 // mLocalVel
    Vector3 localAccel;               // mLocalAccel
    Vector3 localRot;                 // mLocalRot (pitch, yaw, roll)
    Vector3 localRotAccel;            // mLocalRotAccel
    // Orientation matrix rows (mOri[3]) - converted to yaw/pitch/roll
    float yaw = 0.0f;                 // heading (radians, world yaw)
    float pitch = 0.0f;
    float roll = 0.0f;

    // Flags from scoring / telemetry
    bool underYellow = false;         // mUnderYellow
    bool speedLimiterActive = false;  // mSpeedLimiterActive
    bool inGarageStall = false;       // mInGarageStall
    int pitState = 0;                 // mPitState (0=none,1=request,2=entering,3=stopped,4=exiting)
    int controlType = 0;              // mControl (-1=nobody,0=local player,1=local AI,2=remote,3=replay)
    bool isPaceCar = false;           // safety car / pace car
};

struct TelemetrySnapshot {
    float brakeInput = 0.0f;
    float throttleInput = 0.0f;
    float steerInput = 0.0f;
    float speed = 0.0f;
    float yawRate = 0.0f;
    float gForceLong = 0.0f;
    float gForceLat = 0.0f;
    float wheelSpeedFL = 0.0f;
    float wheelSpeedFR = 0.0f;
    float wheelSpeedRL = 0.0f;
    float wheelSpeedRR = 0.0f;
};

struct Incident {
    int id = 0;
    IncidentType type = IncidentType::UNKNOWN;
    Severity severity = Severity::LIGHT;
    int driverId = -1;
    float gameTime = 0.0f;
    std::string description;
    std::string location;
    float magnitude = 0.0f;
    bool active = true;
    std::vector<int> involvedDrivers;
    TelemetrySnapshot telemetrySnapshot;
    Vector3 impactVector;

    // Incident Score Engine v2
    float score = 0.0f;           // 0-100 incident score
    float replayPriority = 0.0f;  // 0-100 priority for choosing replay
    Vector3 worldPos;             // spatial position (for multi-car grouping)

    // Primary-event pipeline: the single primary category is `type`; secondary
    // events (spin/damage/stopped) that accompanied it are listed here and
    // never replace the primary category.
    std::vector<IncidentType> modifiers;
    std::string driverName; // identity captured when the incident was detected
};

struct CameraDef {
    int id = 0;
    std::string name;
    CameraType type = CameraType::UNKNOWN;
    int targetDriverId = -1;
};

struct AutopilotWeights {
    float proximity = 1.0f;
    float position = 1.0f;
    float pace = 1.0f;
    float battle = 1.0f;
    float overtake = 1.0f;
    float fuel = 1.0f;
    float consistency = 1.0f;
    float storyline = 1.0f;
    float prediction = 1.0f;
    float urgency = 1.0f;
    float cluster = 1.0f;
    float trending = 1.0f;
    float volatility = 1.0f;
    float closingLaps = 1.0f;
    float preferred = 0.5f;
};

enum class ReplayState : uint8_t {
    IDLE,
    ENTERING_REPLAY,
    SEEKING,
    FOCUSING,
    FOCUSING_CAMERA,
    PLAYING,
    RETURNING_TO_LIVE,
    COOLDOWN
};

struct ReplayConfig {
    bool enabled = true;
    bool autoReplayEnabled = true;
    // ACCIDENT only: per-severity broadcast filter (overlay / alerts /
    // auto-replay). Legacy replay_accident migrated into these four flags.
    bool showAccidentLight = true;      // ACCIDENT_LEVE
    bool showAccidentMedium = true;     // ACCIDENT_MEDIO
    bool showAccidentStrong = true;     // ACCIDENT_FUERTE
    bool showAccidentVeryStrong = true; // ACCIDENT_MUY_FUERTE
    float cooldownSeconds = 12.0f;
    float delaySeconds = 1.0f;
    float durationSeconds = 10.0f;
    float offsetSeconds = 5.0f;
    int maxQueueSize = 5;
    float maxReplayDepth = 3600.0f; // s: how far back replay seeks may go (1 h)
};

// Broadcast filter helper: whether an accident of the given severity is
// selected for overlay / alerts / auto-replay. The incident system only ever
// surfaces ACCIDENT, so this is the single severity gate used everywhere.
inline bool accidentShown(const ReplayConfig& cfg, Severity s) {
    switch (s) {
        case Severity::LIGHT:     return cfg.showAccidentLight;
        case Severity::MODERATE:  return cfg.showAccidentMedium;
        case Severity::SEVERE:    return cfg.showAccidentStrong;
        case Severity::CRITICAL:  return cfg.showAccidentVeryStrong;
        default:                  return false; // unknown severity: do not broadcast
    }
}

struct GameState {
    std::vector<DriverInfo> drivers;
    std::vector<Incident> newIncidents;
    float gameTime = 0.0f;
    float sessionTimeRemaining = 0.0f;
    int sessionLaps = 0;
    int gamePhase = 0;
    std::string trackName;
    std::string session;
    std::string weather;
    bool isYellowFlag = false;
    bool isFullCourseYellow = false;
    bool isSafetyCar = false;
    bool isRaining = false;
    float ambientTemp = 0.0f;
    float trackTemp = 0.0f;
    RacePhase racePhase = RacePhase::UNKNOWN;

    // Driver ids whose slot occupant identity changed since the last frame
    // (the sim reuses mID when the vehicle/pilot of a slot changes). Every
    // consumer holding per-driver state MUST clear the state of these ids so
    // the new vehicle can never inherit the previous occupant's temporary
    // state (impact hysteresis, off-track episodes, damage, mechanical
    // cooldown, spin, episode cooldowns, stopped state).
    std::vector<int> slotResets;
    // Acquisition gap/remap: re-seed detector histories before comparisons.
    bool incidentDiscontinuity = false;
};
