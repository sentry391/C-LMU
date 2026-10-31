#include "MultiCarDetector.h"
#include "IncidentConfig.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {
// A world position of (0,0,0) is the SDK "unset" sentinel; grouping on it
// would merge two unrelated crashes that simply never reported coordinates.
inline bool hasPosition(const Vector3& p) { return lengthSq(p) > 1.0f; }
}

std::vector<Incident> MultiCarDetector::group(std::vector<Incident> incidents) const {
    std::vector<Incident> result;
    if (incidents.empty()) return result;
    result.reserve(incidents.size());

    // Sort by time so we can scan for nearby events. stable_sort keeps the
    // detectors' arrival order for equal timestamps, so the car chosen as the
    // "first impact" of a cluster is reproducible.
    std::stable_sort(incidents.begin(), incidents.end(),
        [](const Incident& a, const Incident& b) { return a.gameTime < b.gameTime; });

    std::vector<bool> used(incidents.size(), false);

    for (size_t i = 0; i < incidents.size(); ++i) {
        if (used[i]) continue;

        // Gather incidents in the same time+space cluster.
        std::vector<const Incident*> cluster;
        cluster.push_back(&incidents[i]);
        used[i] = true;

        for (size_t j = i + 1; j < incidents.size(); ++j) {
            if (used[j]) continue;
            const auto& a = incidents[i];
            const auto& b = incidents[j];

            bool sameTime = std::abs(a.gameTime - b.gameTime) < IncidentConfig::GroupingTimeWindow;
            // Incidents are sorted by gameTime: once the window is passed, every
            // later element is further away, so this is an early-exit, not a
            // continue (O(n²) -> ~O(n) scan window) (L19).
            if (!sameTime) break;

            // Spatial check: only group when positions are available and close.
            // (0,0,0) = unset -> a missing coordinate must never fake proximity.
            if (!hasPosition(a.worldPos) || !hasPosition(b.worldPos)) continue;
            bool near = length(a.worldPos - b.worldPos) < IncidentConfig::GroupingDistanceMeters;
            if (!near) continue;

            cluster.push_back(&incidents[j]);
            used[j] = true;
        }

        if (cluster.size() >= IncidentConfig::MultiCarMinCars) {
            // No dedicated MULTI_CAR type: keep only the car that had the FIRST
            // impact (the earliest by time). Retain the other involved drivers
            // so the multi-car info is still available. If any member of the
            // crash cluster is an ACCIDENT, keep it as an ACCIDENT so a real
            // crash is never lost just because the first-contact car was only
            // flagged as a plain impact.
            const Incident* primary = cluster.front();
            Incident kept = *primary;
            for (const auto* c : cluster) {
                if (c->type == IncidentType::ACCIDENT) {
                    kept.type = IncidentType::ACCIDENT;
                    if (kept.description.find("Accident:") == std::string::npos)
                        kept.description = "Accident: " + kept.description;
                    break;
                }
            }
            kept.involvedDrivers.clear();
            for (size_t k = 0; k < cluster.size(); ++k) {
                if (cluster[k]->driverId != primary->driverId)
                    kept.involvedDrivers.push_back(cluster[k]->driverId);
            }
            char buf[96];
            snprintf(buf, sizeof(buf), "%s (%zu cars involved)",
                     kept.description.c_str(), cluster.size());
            kept.description = buf;

            float maxMag = kept.magnitude;
            float gameTime = kept.gameTime;
            for (const auto* c : cluster) {
                if (c->magnitude > maxMag) {
                    maxMag = c->magnitude;
                    if (lengthSq(c->worldPos) > 1.0f)
                        kept.worldPos = c->worldPos;
                }
                if (c->gameTime < gameTime) gameTime = c->gameTime;
            }
            kept.magnitude = maxMag;
            kept.gameTime = gameTime;
            result.push_back(std::move(kept));
        } else {
            // Not enough cars: keep the original incidents.
            result.push_back(*cluster.front());
            for (size_t k = 1; k < cluster.size(); ++k) {
                result.push_back(*cluster[k]);
            }
        }
    }

    return result;
}
