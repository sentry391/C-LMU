#include "SpinDetector.h"
#include "IncidentConfig.h"
#include <cmath>
#include <cstdio>
#include <algorithm>

std::optional<Incident> SpinDetector::detect(int driverId, const DriverInfo& current,
                                             CarHistory& history, const GameState& state)
{
    // Ignore crawling cars (pit lane, grid, SC). Only meaningful at speed.
    if (current.speed < IncidentConfig::SpinMinSpeed) return std::nullopt;
    if (current.isPitting || current.status == DriverStatus::PIT) return std::nullopt;

    auto& st = states_[driverId];
    float yawRate = std::abs(current.localRot.y);

    if (!st.initialized) {
        st.lastYaw = current.yaw;
        st.initialized = true;
        return std::nullopt;
    }

    // A spin counts as ONE episode: once reported, it can only be re-armed once
    // the car actually stops rotating (yaw below the correction threshold). This
    // prevents a single sustained spin from being re-reported every debounce
    // window and stops repeated half-spin reports while the car is still turning.
    if (yawRate < IncidentConfig::SpinYawRateCorrection) {
        st.armed = true;
        st.headingAccum = 0.0f;
        st.peakYawRate = 0.0f;
    }

    // Keep lastYaw fresh every frame (armed or not) so that re-arming after a
    // spin never sees a big artificial heading jump from the frames we skipped.
    float delta = current.yaw - st.lastYaw;
    while (delta > 3.14159265f) delta -= 6.28318530f;
    while (delta < -3.14159265f) delta += 6.28318530f;
    st.lastYaw = current.yaw;

    if (!st.armed) return std::nullopt;

    // Accumulate heading change (shortest angular distance) for the classification.
    st.headingAccum += std::abs(delta);

    // Track the peak rotation rate of the episode. Requiring a real yaw-rate
    // signature in addition to accumulated heading avoids classifying a long,
    // low-rate corner sweep (hairpins, eSses) as a half/full spin: plain cornering
    // accumulates ~90 deg of heading over a couple of seconds without ever
    // reaching spin-like yaw rates.
    st.peakYawRate = (std::max)(st.peakYawRate, yawRate);

    if ((state.gameTime - st.lastReportTime) < IncidentConfig::SpinDebounceSeconds)
        return std::nullopt;

    bool withImpact = current.hasImpact &&
        current.lastImpactMagnitude >= IncidentConfig::ImpactMinMagnitude;

    const char* label = nullptr;
    float mag = 0.0f;
    IncidentType type = IncidentType::SPIN;

    // Full spin: a very high yaw rate, or a full ~260 deg heading sweep (which
    // alone is unambiguous rotation, so it does not need the yaw-rate pairing).
    if (st.peakYawRate >= IncidentConfig::SpinYawRateFull ||
        st.headingAccum >= IncidentConfig::SpinHeadingDeltaFull) {
        label = withImpact ? "Full spin with impact" : "Full spin";
        mag = withImpact ? 1.0f : 0.85f;
    } else if ((st.peakYawRate >= IncidentConfig::SpinYawRateSemi) ||
               (st.peakYawRate >= IncidentConfig::SpinYawRateOversteer &&
                st.headingAccum >= IncidentConfig::SpinHeadingDeltaSemi)) {
        label = withImpact ? "Half spin with impact" : "Half spin";
        mag = withImpact ? 0.9f : 0.7f;
    } else if (st.peakYawRate >= IncidentConfig::SpinYawRateOversteer) {
        label = "Oversteer";
        mag = 0.45f;
    } else if (st.peakYawRate >= IncidentConfig::SpinYawRateCorrection) {
        label = "Correction";
        mag = 0.25f;
    }

    if (!label) return std::nullopt;

    st.lastReportTime = state.gameTime;
    st.headingAccum = 0.0f;
    st.peakYawRate = 0.0f;
    st.armed = false; // this spin episode is reported; re-arm once rotation stops

    Incident inc;
    inc.type = type;
    inc.severity = mag > 0.8f ? Severity::SEVERE :
                   (mag > 0.5f ? Severity::MODERATE : Severity::LIGHT);
    inc.driverId = driverId;
    inc.gameTime = state.gameTime;
    inc.magnitude = mag;
    inc.active = true;
    inc.worldPos = current.worldPos;
    inc.description = label;

    return inc;
}
