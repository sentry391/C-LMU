#include "ActionCluster.h"
#include <algorithm>
#include <cmath>
#include <limits>

std::vector<ActionCluster> ActionClusterDetector::detectClusters(
    const std::vector<DriverInfo>& drivers, float avgBestLap)
{
    std::vector<size_t> onTrack;
    for (size_t i = 0; i < drivers.size(); ++i) {
        if (drivers[i].status == DriverStatus::RUNNING && !drivers[i].isPitting) {
            onTrack.push_back(i);
        }
    }

    std::sort(onTrack.begin(), onTrack.end(),
        [&](size_t a, size_t b) {
            return drivers[a].gapLeader < drivers[b].gapLeader;
        });

    float threshold = (avgBestLap > 110.0f)
        ? BASE_CLUSTER_GAP_THRESHOLD_SLOW
        : BASE_CLUSTER_GAP_THRESHOLD_FAST;

    std::vector<ActionCluster> clusters;
    std::vector<size_t> current;

    for (size_t i = 0; i < onTrack.size(); ++i) {
        size_t idx = onTrack[i];
        if (current.empty()) {
            current.push_back(idx);
            continue;
        }

        float gap = std::abs(drivers[idx].gapLeader - drivers[current.back()].gapLeader);

        if (gap <= threshold && current.size() < 8) {
            current.push_back(idx);
        } else {
            if (current.size() >= 2) {
                clusters.push_back(buildCluster(current, drivers));
            }
            current.clear();
            current.push_back(idx);
        }
    }

    if (current.size() >= 2) {
        clusters.push_back(buildCluster(current, drivers));
    }

    return clusters;
}

ActionCluster ActionClusterDetector::buildCluster(
    const std::vector<size_t>& indices, const std::vector<DriverInfo>& drivers)
{
    ActionCluster cluster;

    float sumPos = 0.0f;
    float minGap = std::numeric_limits<float>::max();
    float maxGap = 0.0f;

    for (auto idx : indices) {
        const auto& d = drivers[idx];
        cluster.driverIds.push_back(d.id);
        sumPos += static_cast<float>(d.position);
        float g = d.gapLeader;
        if (g < minGap) minGap = g;
        if (g > maxGap) maxGap = g;
    }

    cluster.avgPosition = sumPos / static_cast<float>(indices.size());
    cluster.gapRange = maxGap - minGap;

    // Intensity: weighted combination of car count, proximity, dispersion
    float carCountScore = 0.0f;
    if (indices.size() >= 6) carCountScore = 1.0f;
    else if (indices.size() == 5) carCountScore = 0.9f;
    else if (indices.size() == 4) carCountScore = 0.8f;
    else if (indices.size() == 3) carCountScore = 0.7f;
    else if (indices.size() == 2) carCountScore = 0.5f;

    float avgGap = (indices.size() > 1) ? cluster.gapRange / (indices.size() - 1) : 0.0f;
    float proximityScore = (avgGap < 0.5f) ? 1.0f :
                           (avgGap < 1.0f) ? 0.9f :
                           (avgGap < 2.0f) ? 0.7f :
                           (avgGap < 3.0f) ? 0.5f : 0.3f;

    float dispersionPenalty = (cluster.gapRange < 5.0f)  ? 1.0f :
                              (cluster.gapRange < 8.0f)  ? 0.8f :
                              (cluster.gapRange < 12.0f) ? 0.6f : 0.4f;

    cluster.intensity = carCountScore * proximityScore * dispersionPenalty;
    return cluster;
}

float ActionClusterDetector::getClusterBonus(
    int driverId, const std::vector<ActionCluster>& clusters) const
{
    for (const auto& c : clusters) {
        for (auto id : c.driverIds) {
            if (id == driverId) {
                float sizeBonus = 0.0f;
                if (c.carCount() >= 5) sizeBonus = 0.15f;
                else if (c.carCount() == 4) sizeBonus = 0.12f;
                else if (c.carCount() == 3) sizeBonus = 0.08f;
                else if (c.carCount() == 2) sizeBonus = 0.04f;

                float intensityBonus = (c.intensity > 0.8f) ? 0.1f :
                                       (c.intensity > 0.6f) ? 0.05f : 0.0f;
                float battleBonus = c.isBattleZone() ? 0.1f : 0.0f;
                return sizeBonus + intensityBonus + battleBonus;
            }
        }
    }
    return 0.0f;
}
