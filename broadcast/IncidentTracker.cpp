#include "IncidentTracker.h"
#include <algorithm>
#include <iterator>
#include <cmath>
#include <cstddef>

void IncidentTracker::update(const GameState& state) {
    for (const auto& inc : state.newIncidents) {
        // Preserve the id the producer (classifier/detector) assigned: a second
        // renumbering here would collide with the producer's id space (L18).
        incidents_.push_back(inc);
        if (inc.gameTime > lastIncidentTime_)
            lastIncidentTime_ = inc.gameTime;
    }
    deactivateOld(state.gameTime, 30.0f);
    if (incidents_.size() > MaxIncidents) {
        cleanup(state.gameTime);
        if (incidents_.size() > MaxIncidents) {
            // The age-based cleanup may leave everything (all incidents recent);
            // enforce a hard size cap by dropping the oldest by gameTime so the
            // vector can never grow unbounded (L17).
            std::sort(incidents_.begin(), incidents_.end(),
                [](const Incident& a, const Incident& b) {
                    return a.gameTime < b.gameTime;
                });
            incidents_.erase(incidents_.begin() + static_cast<ptrdiff_t>(MaxIncidents),
                             incidents_.end());
        }
    }
}

std::vector<Incident> IncidentTracker::getByType(IncidentType type) const {
    std::vector<Incident> result;
    std::copy_if(incidents_.begin(), incidents_.end(), std::back_inserter(result),
        [type](const Incident& i) { return i.type == type; });
    return result;
}

std::vector<Incident> IncidentTracker::getActive() const {
    std::vector<Incident> result;
    std::copy_if(incidents_.begin(), incidents_.end(), std::back_inserter(result),
        [](const Incident& i) { return i.active; });
    return result;
}

std::vector<Incident> IncidentTracker::getRecent(float withinSeconds) const {
    if (incidents_.empty()) return {};
    // Incidents may arrive back-dated (classifier re-times the event to the
    // impact instant), so "latest" is the max gameTime, NOT the insertion tail
    // (L16).
    float latest = incidents_[0].gameTime;
    for (const auto& i : incidents_)
        if (i.gameTime > latest) latest = i.gameTime;
    std::vector<Incident> result;
    std::copy_if(incidents_.begin(), incidents_.end(), std::back_inserter(result),
        [&](const Incident& i) { return (latest - i.gameTime) <= withinSeconds; });
    return result;
}

std::vector<Incident> IncidentTracker::getForDriver(int driverId) const {
    std::vector<Incident> result;
    std::copy_if(incidents_.begin(), incidents_.end(), std::back_inserter(result),
        [driverId](const Incident& i) { return i.driverId == driverId; });
    return result;
}

bool IncidentTracker::hasActiveIncident() const {
    for (const auto& inc : incidents_) {
        if (inc.active) return true;
    }
    return false;
}

int IncidentTracker::getLatestIncidentDriverId() const {
    if (incidents_.empty()) return -1;
    return incidents_.back().driverId;
}

void IncidentTracker::deactivateOld(float currentGameTime, float maxAge) {
    for (auto& inc : incidents_) {
        if (inc.active && (currentGameTime - inc.gameTime) > maxAge) {
            inc.active = false;
        }
    }
}

void IncidentTracker::clearInactive() {
    incidents_.erase(
        std::remove_if(incidents_.begin(), incidents_.end(),
            [](const Incident& i) { return !i.active; }),
        incidents_.end());
}

void IncidentTracker::cleanup(float currentGameTime, float maxAge) {
    incidents_.erase(
        std::remove_if(incidents_.begin(), incidents_.end(),
            [currentGameTime, maxAge](const Incident& i) {
                return (currentGameTime - i.gameTime) > maxAge;
            }),
        incidents_.end());
}

const char* IncidentTracker::severityName(Severity sev) {
    switch (sev) {
        case Severity::LIGHT:     return "ACCIDENT_LEVE";
        case Severity::MODERATE:  return "ACCIDENT_MEDIO";
        case Severity::SEVERE:    return "ACCIDENT_FUERTE";
        case Severity::CRITICAL:  return "ACCIDENT_MUY_FUERTE";
        default:                  return "ACCIDENT";
    }
}

const char* IncidentTracker::incidentTypeName(IncidentType type) {
    switch (type) {
        case IncidentType::ACCIDENT:    return "Accident";
        case IncidentType::DNF:         return "DNF";
        case IncidentType::DSQ:         return "DSQ";
        case IncidentType::PENALTY:     return "Penalty";
        case IncidentType::PIT_STOP:    return "Pit Stop";
        case IncidentType::FLAG:        return "Flag";
        case IncidentType::MECHANICAL:  return "Mechanical";
        case IncidentType::OFF_TRACK:   return "Off Track";
        case IncidentType::IMPACT:      return "Impact";
        case IncidentType::SPIN:        return "Spin";
        case IncidentType::WHEEL_LOCK:  return "Wheel Lock";
        case IncidentType::LOSS_CONTROL: return "Loss of Control";
        case IncidentType::SLOW_CAR:    return "Slow Car";
        case IncidentType::YELLOW_FLAG: return "Yellow Flag";
        case IncidentType::MULTI_CAR:   return "Multi-Car";
        case IncidentType::DAMAGE:      return "Damage";
        case IncidentType::STOPPED:     return "Stopped";
        default:                        return "Unknown";
    }
}
