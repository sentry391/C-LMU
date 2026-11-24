#pragma once
// Minimal Windows x64 wire representation derived from TinyPedal/pyLMUSharedMemory
// (MIT), commit e9b71b65e52a67488eecf70505112ea2921f3b46. Unused fields are opaque.
// Copyright (c) 2021 Tony Whitley; Copyright (c) 2025 Xiang.
// See THIRD_PARTY_LICENSES/pyLMUSharedMemory.txt.
// This is not the Studio 397 SDK. Never dereference addresses from the game.
#include <cstdint>
#include <cstddef>
static_assert(sizeof(void*) == 8 && sizeof(long) == 4, "Windows x64 ABI required");
#pragma pack(push, 4)
struct alignas(4) TelemVect3 {
    double x;
    double y;
    double z;
};

struct alignas(4) TelemWheelV01 {
    std::uint8_t reserved0[32];
    double mBrakePressure;
    double mRotation;
    double mLateralPatchVel;
    double mLongitudinalPatchVel;
    std::uint8_t reserved1[56];
    double mPressure;
    double mTemperature[3];
    double mWear;
    std::uint8_t reserved2[16];
    std::uint8_t mSurfaceType;
    bool mFlat;
    bool mDetached;
    std::uint8_t reserved3[81];
};

struct alignas(4) TelemInfoV01 {
    long mID;
    std::uint8_t reserved0[8];
    double mElapsedTime;
    std::uint8_t reserved1[140];
    TelemVect3 mPos;
    TelemVect3 mLocalVel;
    TelemVect3 mLocalAccel;
    TelemVect3 mOri[3];
    TelemVect3 mLocalRot;
    TelemVect3 mLocalRotAccel;
    long mGear;
    double mEngineRPM;
    std::uint8_t reserved2[24];
    double mUnfilteredThrottle;
    double mUnfilteredBrake;
    std::uint8_t reserved3[32];
    double mFilteredSteering;
    std::uint8_t reserved4[80];
    double mFuel;
    std::uint8_t reserved5[10];
    bool mDetached;
    std::uint8_t reserved6[1];
    std::uint8_t mDentSeverity[8];
    double mLastImpactET;
    double mLastImpactMagnitude;
    TelemVect3 mLastImpactPos;
    std::uint8_t reserved7[16];
    double mFuelCapacity;
    std::uint8_t reserved8[4];
    char mFrontTireCompoundName[18];
    char mRearTireCompoundName[18];
    std::uint8_t reserved9[48];
    double mBatteryChargeFraction;
    std::uint8_t reserved10[36];
    bool mSpeedLimiterActive;
    std::uint8_t reserved11[23];
    float mSoC;
    std::uint8_t reserved12[72];
    TelemWheelV01 mWheel[4];
};

struct alignas(4) VehicleScoringInfoV01 {
    long mID;
    char mDriverName[32];
    char mVehicleName[64];
    std::int16_t mTotalLaps;
    std::int8_t mSector;
    std::int8_t mFinishStatus;
    double mLapDist;
    std::uint8_t reserved0[32];
    double mBestLapTime;
    std::uint8_t reserved1[16];
    double mLastLapTime;
    std::uint8_t reserved2[16];
    std::int16_t mNumPitstops;
    std::uint8_t reserved3[3];
    std::int8_t mControl;
    bool mInPits;
    std::uint8_t mPlace;
    char mVehicleClass[32];
    double mTimeBehindNext;
    long mLapsBehindNext;
    double mTimeBehindLeader;
    long mLapsBehindLeader;
    std::uint8_t reserved5[32];
    TelemVect3 mLocalVel;
    std::uint8_t reserved6[145];
    std::uint8_t mPitState;
    std::uint8_t reserved7[47];
    bool mUnderYellow;
    std::uint8_t reserved8[1];
    bool mInGarageStall;
    std::uint8_t reserved9[28];
    std::uint64_t mSteamID;
    std::uint8_t reserved10[34];
    std::uint8_t mFuelFraction;
    std::uint8_t reserved11[5];
};

struct alignas(4) ScoringInfoV01 {
    char mTrackName[64];
    long mSession;
    double mCurrentET;
    double mEndET;
    long mMaxLaps;
    std::uint8_t reserved0[8];
    char* mResultsStream;
    long mNumVehicles;
    std::uint8_t mGamePhase;
    std::int8_t mYellowFlagState;
    std::uint8_t reserved1[110];
    double mRaining;
    double mAmbientTemp;
    double mTrackTemp;
    std::uint8_t reserved2[96];
    float mSessionTimeRemaining;
    std::uint8_t reserved3[196];
    VehicleScoringInfoV01* mVehicle;
};

struct alignas(4) ApplicationStateV01 {
    std::uint8_t reserved0[260];
};

enum SharedMemoryEvent : std::uint32_t {
    SME_UPDATE_SCORING = 10,
    SME_UPDATE_TELEMETRY = 11,
    SME_MAX = 16
};
struct SharedMemoryGeneric {
    SharedMemoryEvent events[SME_MAX];
    long gameVersion;
    float FFBTorque;
    ApplicationStateV01 appInfo;
};
struct SharedMemoryPathData { std::uint8_t reserved[1300]; };
struct SharedMemoryTelemetryData {
    std::uint8_t activeVehicles;
    std::uint8_t playerVehicleIdx;
    bool playerHasVehicle;
    TelemInfoV01 telemInfo[104];
};
#pragma pack(pop)
#pragma pack(push, 8)
struct SharedMemoryScoringData {
    ScoringInfoV01 scoringInfo;
    std::uint64_t scoringStreamSize;
    VehicleScoringInfoV01 vehScoringInfo[104];
    char scoringStream[65536];
};
struct SharedMemoryObjectOut {
    SharedMemoryGeneric generic;
    SharedMemoryPathData paths;
    SharedMemoryScoringData scoring;
    SharedMemoryTelemetryData telemetry;
};
struct SharedMemoryLayout { SharedMemoryObjectOut data; };
#pragma pack(pop)
