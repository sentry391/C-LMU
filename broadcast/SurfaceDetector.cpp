#include "SurfaceDetector.h"
#include "IncidentConfig.h"
#include <cstdio>

namespace {
inline bool isOffSurface(SurfaceType s) {
    return s == SurfaceType::GRASS || s == SurfaceType::DIRT || s == SurfaceType::GRAVEL;
}

const char* dominantName(SurfaceType s) {
    switch (s) {
        case SurfaceType::GRASS:  return "grass";
        case SurfaceType::DIRT:   return "dirt";
        case SurfaceType::GRAVEL: return "gravel";
        default:                  return "off-track";
    }
}
} // namespace

std::optional<Incident> SurfaceDetector::detect(int driverId, const DriverInfo& current,
                                                CarHistory& history, const GameState& state)
{
    if (current.isPitting || current.status == DriverStatus::PIT ||
        current.inGarageStall || current.pitState > 0)
        return std::nullopt;

    auto& st = states_[driverId];

    int off = 0;
    int countGrass = 0, countDirt = 0, countGravel = 0;
    for (int i = 0; i < 4; ++i) {
        SurfaceType s = current.wheelSurface[i];
        if (isOffSurface(s)) ++off;
        if (s == SurfaceType::GRASS) ++countGrass;
        else if (s == SurfaceType::DIRT) ++countDirt;
        else if (s == SurfaceType::GRAVEL) ++countGravel;
    }

    if (off == 0) {
        st = State{};
        return std::nullopt;
    }

    SurfaceType dominant = SurfaceType::GRASS;
    if (countGravel > countDirt && countGravel > countGrass) dominant = SurfaceType::GRAVEL;
    else if (countDirt > countGrass) dominant = SurfaceType::DIRT;

    // Sustained off-surface debounce (time based, spec 17): a single-frame
    // surface change can never fire. Requires `off >= 1` for at least
    // SurfaceDebounceMs of continuous time.
    if (st.offSince == 0.0f) st.offSince = state.gameTime;
    const float debounceSeconds = IncidentConfig::SurfaceDebounceMs / 1000.0f;
    if ((state.gameTime - st.offSince) < debounceSeconds)
        return std::nullopt;
    if (st.reported && (state.gameTime - st.reportTime) < IncidentConfig::SurfaceDebounceSeconds)
        return std::nullopt;

    st.reported = true;
    st.reportTime = state.gameTime;
    st.offSince = 0.0f;

    const char* label;
    float mag;
    if (off >= IncidentConfig::SurfaceExcursionWheels + 1) { // all 4 wheels off
        if (dominant == SurfaceType::GRAVEL) {
            label = "Gravel excursion";
            mag = IncidentConfig::SurfaceGravelSeverity;
        } else {
            label = "Full off-track";
            mag = IncidentConfig::SurfaceFullSeverity;
        }
    } else if (off >= IncidentConfig::SurfaceExcursionWheels) {
        label = "Off track";
        mag = IncidentConfig::SurfaceExcursionSeverity;
    } else {
        label = "Partial off-track";
        mag = IncidentConfig::SurfacePartialSeverity;
    }

    Incident inc;
    inc.type = IncidentType::OFF_TRACK;
    inc.driverId = driverId;
    inc.gameTime = state.gameTime;
    inc.magnitude = mag;
    inc.active = true;
    inc.worldPos = current.worldPos;

    char buf[96];
    snprintf(buf, sizeof(buf), "%s (%d wheels on %s)", label, off, dominantName(dominant));
    inc.description = buf;

    return inc;
}