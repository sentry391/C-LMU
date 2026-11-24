#pragma once
// Central configuration for the incident detection engine (v2).
// All thresholds, debounce times and score weights live here so there are
// no magic numbers scattered across the detectors.

namespace IncidentConfig {

// ---------------------------------------------------------------------------
// Master activation gate (spec 2-6). Corrección de cabeceras oficiales
// (ScoringInfoV01::mGamePhase, InternalsPlugin.hpp):
//   5 = Green flag  -> ÚNICA fase que abre el motor de incidentes.
//   6 = FCY / safety car -> NO abre el motor (cerrado, igual que 0-4, 7, 8, 9).
// ---------------------------------------------------------------------------
inline constexpr int GreenFlagPhase = 5;
inline constexpr int SafetyCarPhase = 6;  // documental; NO usa el gate (solo 5 abre)

// ---------------------------------------------------------------------------
// ImpactDetector
// ---------------------------------------------------------------------------
inline constexpr double ImpactMinMagnitude = 0.15;    // below this: ignore (was 0.03)
inline constexpr double ImpactLightMax = 0.3;           // <  : light
inline constexpr double ImpactModerateMax = 1.0;        // <  : moderate
inline constexpr double ImpactSevereMax = 2.0;          // <  : severe, else critical
inline constexpr double ImpactHysteresisSeconds = 0.25; // ignore repeats of same impact ET
inline constexpr double ImpactCorrelationWindow = 0.5;  // time window to correlate multi-car

// ---------------------------------------------------------------------------
// OffTrackDetector (surface based, uses mSurfaceType per wheel)
// ---------------------------------------------------------------------------
inline constexpr int OffTrackDebounceFrames = 10;  // require sustained off-surface state
inline constexpr float OffTrackDebounceSeconds = 1.5f; // cooldown between off-track reports
inline constexpr float OffTrackPartialWheels = 2.0f; // >=2 wheels off -> partial
inline constexpr float OffTrackExcursionWheels = 3.0f; // >=3 wheels off -> excursion

// ---------------------------------------------------------------------------
// SpinDetector
// ---------------------------------------------------------------------------
inline constexpr float SpinYawRateCorrection = 0.6f;  // rad/s
inline constexpr float SpinYawRateOversteer = 1.2f;   // rad/s
inline constexpr float SpinYawRateSemi = 2.0f;        // rad/s
inline constexpr float SpinYawRateFull = 3.5f;        // rad/s
inline constexpr float SpinHeadingDeltaSemi = 1.6f;   // radians (~90 deg heading change)
inline constexpr float SpinHeadingDeltaFull = 4.5f;   // radians (~260 deg)
inline constexpr float SpinDebounceSeconds = 2.0f;    // min gap between spin reports
inline constexpr float  SpinMinSpeed = 15.0f;          // km/h, avoid pit-lane crawling
inline constexpr float  SpinPrimaryMinMagnitude = 0.7f; // half-spin+: only these surface as a standalone SPIN incident (corrections/oversteer = modifiers only)
inline constexpr float  SpinHighMinMagnitude = 0.85f;   // full-spin+ magnitude: may promote to ACCIDENT on body damage alone

// ---------------------------------------------------------------------------
// SuddenStopDetector (ACCIDENT source) + StoppedCarDetector corroboration
// ---------------------------------------------------------------------------
inline constexpr float MechStoppedSpeed = 8.0f;       // km/h considered "stopped"
inline constexpr float MechStoppedSeconds = 8.0f;     // time stopped before reporting
inline constexpr float MechDamageSevere = 12.0f;      // accumulated impact damage threshold

// ---------------------------------------------------------------------------
// MultiCarDetector (grouping) - spec names: GroupingTime / GroupingDistance
// ---------------------------------------------------------------------------
inline constexpr float GroupingTimeWindow = 0.5f;      // seconds
inline constexpr float GroupingDistanceMeters = 30.0f; // spatial proximity for grouping
inline constexpr float GroupingTime = 0.5f;            // == GroupingTimeWindow (spec)
inline constexpr float GroupingDistance = 30.0f;       // == GroupingDistanceMeters (spec)
inline constexpr float MultiCarMinCars = 2;

// ---------------------------------------------------------------------------
// Incident Score Engine - weights
// ---------------------------------------------------------------------------
inline constexpr float ScoreWeightImpact = 1.0f;
inline constexpr float ScoreWeightDamage = 1.0f;
inline constexpr float ScoreWeightDetached = 1.0f;
inline constexpr float ScoreWeightOffTrack = 1.0f;
inline constexpr float ScoreWeightStopped = 1.0f;
inline constexpr float ScoreWeightSpin = 1.0f;
inline constexpr float ScoreWeightWheelLock = 1.0f;
inline constexpr float ScoreWeightTrackBlocking = 1.0f;

// Score thresholds
inline constexpr float ScoreMinorMax = 20.0f;         // "Minor event"
inline constexpr float ScoreIncidentMax = 40.0f;      // "Incident"
inline constexpr float ScoreAccidentMax = 60.0f;      // "Accident"
inline constexpr float ScoreSevereMax = 80.0f;        // "Severe accident", above = critical

// ---------------------------------------------------------------------------
// Replay Priority Engine - base priorities per incident type (spec 31).
// Multi-Car 100 / Critical 95 / Major 90 / Accident 80 / Spin 70 /
// Major OffTrack 60 / OffTrack 40 / Mechanical 30 / Minor Contact 20
// ---------------------------------------------------------------------------
inline constexpr float ReplayPriorityMultiCar = 100.0f;
inline constexpr float ReplayPriorityCritical = 95.0f;
inline constexpr float ReplayPriorityMajor = 90.0f;       // Major accident
inline constexpr float ReplayPrioritySevere = 90.0f;      // == Major (kept for compat)
inline constexpr float ReplayPriorityAccident = 80.0f;    // Accident (moderate)
inline constexpr float ReplayPrioritySpin = 70.0f;
inline constexpr float ReplayPriorityMajorOffTrack = 60.0f;
inline constexpr float ReplayPriorityOffTrack = 40.0f;
inline constexpr float ReplayPriorityPartialOffTrack = 30.0f;
inline constexpr float ReplayPriorityMechanical = 30.0f;
inline constexpr float ReplayPriorityMinor = 20.0f;       // Minor contact
inline constexpr float ReplayPriorityWheelLock = 20.0f;
inline constexpr float ReplayPriorityPit = 25.0f;

// ---------------------------------------------------------------------------
// v3 Primary-event pipeline (Surface/Damage/Stopped/Mechanical) + Classifier
// ---------------------------------------------------------------------------
// SurfaceDetector: sustained off-surface time (RUMBLE_STRIP never counts).
// A single-frame surface change can never fire: at least SurfaceDebounceMs of
// continuous off-surface time is required (spec 17).
inline constexpr int    SurfaceDebounceFrames = 6;        // used by OffTrackDetector (legacy)
inline constexpr int    SurfaceDebounceMs = 400;          // sustained off-surface time (ms)
inline constexpr float  SurfaceDebounceSeconds = 1.5f;    // cooldown between surface reports
inline constexpr int    SurfacePartialWheels = 2;         // >=2 wheels off -> partial
inline constexpr int    SurfaceExcursionWheels = 3;       // >=3 wheels off -> excursion
inline constexpr float  SurfacePartialSeverity = 0.5f;    // PartialOffTrack
inline constexpr float  SurfaceExcursionSeverity = 0.7f;  // OffTrack
inline constexpr float  SurfaceGravelSeverity = 0.8f;     // GravelExcursion
inline constexpr float  SurfaceFullSeverity = 0.9f;       // FullOffTrack

// DamageDetector: only vehicle body state (mDentSeverity / mDetached).
inline constexpr uint8_t DamageDentSevere = 2;            // mDentSeverity level meaning "more"
inline constexpr float   DamageDebounceSeconds = 2.0f;
inline constexpr float   DamageMagnitudeDetached = 0.5f;
inline constexpr float   DamageMagnitudeDent = 0.3f;

// StoppedDetector: pure "stopped, for how long, where" (no classification).
inline constexpr float  StoppedSpeed = 8.0f;              // km/h considered stopped
inline constexpr float  StoppedDuration = 3.0f;           // s stopped before reporting
inline constexpr float  StoppedMagnitude = 0.5f;

// StoppedCarDetector (legacy corroborator; kept for the test suite).
inline constexpr float  StoppedCarSpeed = 10.0f;          // km/h considered stopped
inline constexpr float  StoppedCarDuration = 3.0f;        // s stopped before reporting
inline constexpr float  StoppedCarFrozenTrackDelta = 0.1f;// lap-distance jitter considered "frozen"
inline constexpr float  StoppedCarFrozenSeconds = 3.0f;   // s frozen before reporting

// MechanicalDetector: symptoms only, NEVER a crash signature.
inline constexpr float  MechanicalSlowSpeed = 45.0f;      // km/h "extremely slow"
inline constexpr float  MechanicalSlowDuration = 5.0f;    // s persisted slow
inline constexpr float  MechanicalRacingSpeed = 80.0f;    // km/h the car must have reached before a slow-drop counts (rejects grid/never-moved cars)
inline constexpr float  MechanicalDebounceSeconds = 8.0f;
inline constexpr float  MechanicalMagnitudeDetached = 0.9f;
inline constexpr float  MechanicalMagnitudeSlow = 0.6f;

// ---------------------------------------------------------------------------
// SuddenStopDetector (single ACCIDENT source from an abrupt racing-speed drop)
// ---------------------------------------------------------------------------
inline constexpr float  SuddenStopDropThreshold = 80.0f;  // km/h peak-to-current required
inline constexpr float  SuddenStopPeakResetSpeed = 30.0f; // km/h: only count real peaks
inline constexpr float  SuddenStopPeakTimeout = 8.0f;     // s: forget stale peaks
inline constexpr float  SuddenStopStoppedMax = 30.0f;     // km/h reject gate (below = candidate)
inline constexpr int    SuddenStopConfirmFrames = 3;      // minimum distinct low-speed samples
inline constexpr float  SuddenStopConfirmSeconds = 0.2f;  // first-to-third sample at the former 10 Hz
inline constexpr float  IncidentHistorySeconds = 2.0f;
inline constexpr int    IncidentHistoryMaxSamples = 256;

// ---------------------------------------------------------------------------
// WheelLockDetector
// ---------------------------------------------------------------------------
inline constexpr float  WheelLockRatio = 0.45f;           // wheel/vehicle speed ratio
inline constexpr float  WheelLockMinSpeed = 30.0f;        // km/h, ignore low speed crawling
inline constexpr float  WheelLockMinBrake = 0.2f;         // brake input required to count a lock
inline constexpr float  WheelLockWheelRadius = 0.32f;     // approx rolling radius (m)
inline constexpr float  WheelLockDebounceSeconds = 3.0f;

// IncidentClassifier rules.
inline constexpr float  ImpactTimeout = 10.0f;            // s: recent-impact window (blocks MECHANICAL)
inline constexpr float  MechanicalImpactExclusionSeconds = 10.0f; // spec name for ImpactTimeout
inline constexpr float  AccidentCorroborationDamage = 0.15f; // damage needed to corroborate a light impact
inline constexpr float  EpisodeMinInterval = 6.0f;        // s: min gap between incidents per car

} // namespace IncidentConfig
