#pragma once
#include "data/types.h"
#include <unordered_map>
#include <deque>
#include <vector>

struct OvertakePrediction {
    int chaserId = 0;
    int leaderId = 0;
    float likelihood = 0.0f;
    int estimatedLaps = 0;
    float confidence = 0.0f;
    std::string hint;

    bool isImminent() const { return likelihood > 0.7f && estimatedLaps <= 2; }
    bool isLikely() const { return likelihood > 0.5f; }
};

class OvertakePredictor {
public:
    static constexpr size_t MAX_LAP_HISTORY = 5;
    static constexpr size_t MIN_LAPS_FOR_PACE = 3;

    void updateLapTime(int driverId, float lapTime);
    OvertakePrediction predictOvertake(int chaserId, int leaderId,
                                       const std::vector<DriverInfo>& drivers) const;
    std::vector<OvertakePrediction> getAllPredictions(const std::vector<DriverInfo>& drivers) const;
    void reset();

private:
    std::unordered_map<int, std::deque<float>> lapHistory_;

    float getAveragePace(int driverId) const;
    float getPaceConsistency(int driverId) const;
    float getGapBetween(int chaserId, int leaderId,
                        const std::vector<DriverInfo>& drivers) const;
};
