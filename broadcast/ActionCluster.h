#pragma once
#include "data/types.h"
#include <vector>

struct ActionCluster {
    std::vector<int> driverIds;
    float intensity = 0.0f;
    float avgPosition = 0.0f;
    float gapRange = 0.0f;

    int carCount() const { return static_cast<int>(driverIds.size()); }
    bool isSignificant() const { return carCount() >= 3 && intensity > 0.5f; }
    bool isBattleZone() const { return carCount() >= 2 && gapRange < 2.0f; }
};

class ActionClusterDetector {
public:
    static constexpr float BASE_CLUSTER_GAP_THRESHOLD_SLOW = 1.8f;
    static constexpr float BASE_CLUSTER_GAP_THRESHOLD_FAST = 2.5f;

    std::vector<ActionCluster> detectClusters(const std::vector<DriverInfo>& drivers, float avgBestLap = 0.0f);
    float getClusterBonus(int driverId, const std::vector<ActionCluster>& clusters) const;

private:
    ActionCluster buildCluster(const std::vector<size_t>& indices, const std::vector<DriverInfo>& drivers);
};
