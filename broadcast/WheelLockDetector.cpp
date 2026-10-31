#include "WheelLockDetector.h"
#include "IncidentConfig.h"
#include <cstdio>
#include <algorithm>

std::optional<Incident> WheelLockDetector::detect(int driverId, const DriverInfo& current,
                                                  CarHistory& history, const GameState& state)
{
    // No wheels -> nothing to compare (e.g. no telemetry for remote cars).
    if (current.wheelRotation[0] == 0.0f && current.wheelRotation[1] == 0.0f &&
        current.wheelRotation[2] == 0.0f && current.wheelRotation[3] == 0.0f)
        return std::nullopt;

    // Only meaningful at speed and while braking. Config-driven (L13).
    if (current.speed < IncidentConfig::WheelLockMinSpeed) return std::nullopt;
    if (current.brakeInput < IncidentConfig::WheelLockMinBrake) return std::nullopt;

    // Rolling radius for rad/s -> m/s. From config (L13); only used as a ratio
    // so the exact value is not critical.
    const float wheelRadius = IncidentConfig::WheelLockWheelRadius;
    float vehicleMs = current.speed / 3.6f;

    int locked = 0;
    for (int i = 0; i < 4; ++i) {
        if (current.wheelFlat[i]) continue; // flat tyre is damage, not a lock
        // A wheel spinning backwards (negative rad/s) means reversing the car,
        // never a brake lock; a wheel at exactly 0 IS a full lock (L15).
        if (current.wheelRotation[i] < 0.0f) continue;
        float wheelMs = current.wheelRotation[i] * wheelRadius;
        if (wheelMs < vehicleMs * IncidentConfig::WheelLockRatio) {
            ++locked;
        }
    }

    if (locked == 0) return std::nullopt;

    auto& st = states_[driverId];
    if ((state.gameTime - st.lastReportTime) < IncidentConfig::WheelLockDebounceSeconds)
        return std::nullopt;
    st.lastReportTime = state.gameTime;

    Incident inc;
    inc.type = IncidentType::WHEEL_LOCK;
    inc.severity = (locked >= 2) ? Severity::MODERATE : Severity::LIGHT;
    inc.driverId = driverId;
    inc.gameTime = state.gameTime;
    inc.magnitude = (locked >= 2) ? 0.6f : 0.35f;
    inc.active = true;
    inc.worldPos = current.worldPos; // consistent with the other detectors (L14)

    char buf[64];
    snprintf(buf, sizeof(buf), "Wheel lock: %d wheel(s) locked", locked);
    inc.description = buf;

    return inc;
}
