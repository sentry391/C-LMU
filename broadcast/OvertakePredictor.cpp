#include "OvertakePredictor.h"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <limits>

void OvertakePredictor::updateLapTime(int driverId, float lapTime) {
    auto& history = lapHistory_[driverId];
    history.push_back(lapTime);
    if (history.size() > MAX_LAP_HISTORY) {
        history.pop_front();
    }
}

float OvertakePredictor::getAveragePace(int driverId) const {
    auto it = lapHistory_.find(driverId);
    if (it == lapHistory_.end() || it->second.size() < MIN_LAPS_FOR_PACE) {
        return -1.0f;
    }

    // Median-based filter: compute median, cap outliers at 1.05x median
    auto sorted = it->second;
    std::sort(sorted.begin(), sorted.end());
    float median = sorted[sorted.size() / 2];

    float sum = 0.0f;
    int count = 0;
    for (float lap : it->second) {
        float capped = (std::min)(lap, median * 1.05f);
        sum += capped;
        count++;
    }
    return sum / static_cast<float>(count);
}

float OvertakePredictor::getPaceConsistency(int driverId) const {
    auto it = lapHistory_.find(driverId);
    if (it == lapHistory_.end() || it->second.size() < 2) return 0.0f;

    float mean = std::accumulate(it->second.begin(), it->second.end(), 0.0f) / static_cast<float>(it->second.size());
    if (mean <= 0.0f) return 0.0f;
    float var = 0.0f;
    for (float lap : it->second) {
        float diff = lap - mean;
        var += diff * diff;
    }
    var /= static_cast<float>(it->second.size());
    float stdDev = std::sqrt(var);
    return (std::max)(0.0f, 1.0f - (stdDev / mean));
}

float OvertakePredictor::getGapBetween(int chaserId, int leaderId,
                                        const std::vector<DriverInfo>& drivers) const
{
    for (const auto& d : drivers) {
        if (d.id == chaserId) {
            for (const auto& ld : drivers) {
                if (ld.id == leaderId) {
                    return std::abs(d.gapLeader - ld.gapLeader);
                }
            }
        }
    }
    return -1.0f;
}

OvertakePrediction OvertakePredictor::predictOvertake(
    int chaserId, int leaderId, const std::vector<DriverInfo>& drivers) const
{
    OvertakePrediction pred;
    pred.chaserId = chaserId;
    pred.leaderId = leaderId;

    float chaserPace = getAveragePace(chaserId);
    float leaderPace = getAveragePace(leaderId);

    if (chaserPace < 0 || leaderPace < 0) {
        pred.likelihood = 0.0f;
        return pred;
    }

    float paceAdvantage = chaserPace - leaderPace; // negative = chaser faster
    float currentGap = getGapBetween(chaserId, leaderId, drivers);

    if (paceAdvantage >= 0) {
        pred.likelihood = 0.1f;
        pred.hint = "Slower pace";
        return pred;
    }

    float secondsPerLapAdvantage = -paceAdvantage;
    float lapsToCatch = (currentGap > 0.0f) ? currentGap / secondsPerLapAdvantage : 0.0f;

    if (secondsPerLapAdvantage > 1.0f && lapsToCatch <= 1.0f) {
        pred.likelihood = 0.9f;
        pred.estimatedLaps = 1;
        pred.hint = "Very close - this lap!";
    } else if (secondsPerLapAdvantage > 1.0f && lapsToCatch <= 3.0f) {
        pred.likelihood = 0.75f;
        pred.estimatedLaps = static_cast<int>(std::ceil(lapsToCatch));
        pred.hint = "Catching fast";
    } else if (secondsPerLapAdvantage > 1.0f && lapsToCatch <= 5.0f) {
        pred.likelihood = 0.5f;
        pred.estimatedLaps = static_cast<int>(std::ceil(lapsToCatch));
        pred.hint = "Catching";
    } else if (secondsPerLapAdvantage > 1.0f) {
        pred.likelihood = 0.3f;
        pred.estimatedLaps = static_cast<int>(std::ceil(lapsToCatch));
        pred.hint = "Slow catch";
    } else if (secondsPerLapAdvantage > 0.3f && lapsToCatch <= 3.0f && currentGap < 2.0f) {
        pred.likelihood = 0.6f;
        pred.estimatedLaps = static_cast<int>(std::ceil(lapsToCatch));
        pred.hint = "Closing in";
    } else if (secondsPerLapAdvantage > 0.3f) {
        pred.likelihood = 0.3f;
        pred.hint = "Slow progress";
    } else {
        pred.likelihood = 0.15f;
        pred.hint = "Minimal advantage";
    }

    // Consistency modifier
    float chaserCons = getPaceConsistency(chaserId);
    float leaderCons = getPaceConsistency(leaderId);
    if (chaserCons > leaderCons) {
        pred.likelihood *= 1.2f;
    } else if (leaderCons > chaserCons + 0.5f) {
        pred.likelihood *= 0.8f;
    }

    // Gap multiplier (under 1s)
    if (currentGap < 1.0f) {
        pred.likelihood = (std::min)(pred.likelihood * 1.3f, 1.0f);
    }

    pred.likelihood = (std::clamp)(pred.likelihood, 0.0f, 1.0f);

    // Confidence based on data points
    auto itC = lapHistory_.find(chaserId);
    auto itL = lapHistory_.find(leaderId);
    int dataPoints = (itC != lapHistory_.end() ? static_cast<int>(itC->second.size()) : 0) +
                     (itL != lapHistory_.end() ? static_cast<int>(itL->second.size()) : 0);
    pred.confidence = (std::min)(dataPoints / 10.0f, 1.0f);

    return pred;
}

std::vector<OvertakePrediction> OvertakePredictor::getAllPredictions(
    const std::vector<DriverInfo>& drivers) const
{
    std::vector<OvertakePrediction> predictions;

    std::vector<size_t> onTrack;
    for (size_t i = 0; i < drivers.size(); ++i) {
        if (drivers[i].status == DriverStatus::RUNNING && !drivers[i].isPitting) {
            onTrack.push_back(i);
        }
    }

    std::sort(onTrack.begin(), onTrack.end(),
        [&](size_t a, size_t b) { return drivers[a].gapLeader < drivers[b].gapLeader; });

    for (size_t i = 0; i + 1 < onTrack.size(); ++i) {
        float gap = std::abs(drivers[onTrack[i + 1]].gapLeader - drivers[onTrack[i]].gapLeader);
        if (gap < 5.0f && gap > 0.0f) {
            auto pred = predictOvertake(drivers[onTrack[i + 1]].id, drivers[onTrack[i]].id, drivers);
            if (pred.likelihood > 0.2f) {
                predictions.push_back(pred);
            }
        }
    }

    return predictions;
}

void OvertakePredictor::reset() {
    lapHistory_.clear();
}
