#pragma once
#include "data/types.h"
#include <vector>
#include <set>

class IncidentTracker {
public:
    void update(const GameState& state);

    const std::vector<Incident>& getAll() const { return incidents_; }
    std::vector<Incident> getByType(IncidentType type) const;
    std::vector<Incident> getActive() const;
    std::vector<Incident> getRecent(float withinSeconds) const;
    std::vector<Incident> getForDriver(int driverId) const;

    bool hasActiveIncident() const;
    int getLatestIncidentDriverId() const;
    float getLastIncidentTime() const { return lastIncidentTime_; }

    void clearAll() { incidents_.clear(); lastIncidentTime_ = -1.0f; }
    void deactivateOld(float currentGameTime, float maxAge = 30.0f);
    void clearInactive();
    void cleanup(float currentGameTime, float maxAge = 300.0f);

    static const char* incidentTypeName(IncidentType type);
    static const char* severityName(Severity sev);

private:
    // Unbounded growth guard: hard cap applied regardless of incident ages (L17).
    static constexpr size_t MaxIncidents = 1024;

    std::vector<Incident> incidents_;
    float lastIncidentTime_ = -1.0f;
};
