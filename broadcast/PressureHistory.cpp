#include "PressureHistory.h"
#include <cmath>
#include <algorithm>
#include <numeric>

void PressureHistory::addPressure(float value) {
    history_.push_back(value);
    if (history_.size() > maxSamples_) {
        history_.pop_front();
    }
    ewma_ = alpha_ * value + (1.0f - alpha_) * ewma_;
}

float PressureHistory::getSmoothed(float current) const {
    if (history_.empty()) return current;
    float sum = 0.0f;
    for (auto v : history_) sum += v;
    return sum / static_cast<float>(history_.size());
}

float PressureHistory::getTrend() const {
    if (history_.size() < 4) return 0.0f;
    size_t n = history_.size();
    float sumX = 0.0f, sumY = 0.0f, sumXY = 0.0f, sumX2 = 0.0f;
    for (size_t i = 0; i < n; ++i) {
        float x = static_cast<float>(i);
        float y = history_[i];
        sumX += x; sumY += y;
        sumXY += x * y; sumX2 += x * x;
    }
    float slope = (n * sumXY - sumX * sumY) / (n * sumX2 - sumX * sumX);
    return slope;
}

float PressureHistory::getVolatility() const {
    if (history_.size() < 3) return 0.0f;
    float mean = 0.0f;
    for (auto v : history_) mean += v;
    mean /= static_cast<float>(history_.size());
    float var = 0.0f;
    for (auto v : history_) var += (v - mean) * (v - mean);
    var /= static_cast<float>(history_.size());
    return std::sqrt(var);
}

float PressureHistory::getAcceleration() const {
    if (history_.size() < 8) return 0.0f;
    size_t n = history_.size();
    float sumX1 = 0.0f, sumY1 = 0.0f, sumXY1 = 0.0f, sumX2_1 = 0.0f;
    float sumX2 = 0.0f, sumY2 = 0.0f, sumXY2 = 0.0f, sumX2_2 = 0.0f;
    size_t half = n / 2;
    for (size_t i = 0; i < half; ++i) {
        float x = static_cast<float>(i);
        float y = history_[i];
        sumX1 += x; sumY1 += y; sumXY1 += x * y; sumX2_1 += x * x;
    }
    for (size_t i = half; i < n; ++i) {
        float x = static_cast<float>(i - half);
        float y = history_[i];
        sumX2 += x; sumY2 += y; sumXY2 += x * y; sumX2_2 += x * x;
    }
    float slope1 = (half * sumXY1 - sumX1 * sumY1) / (half * sumX2_1 - sumX1 * sumX1);
    float slope2 = ((n - half) * sumXY2 - sumX2 * sumY2) / ((n - half) * sumX2_2 - sumX2 * sumX2);
    return slope2 - slope1;
}

bool PressureHistory::isInClimax() const {
    if (history_.size() < 5) return false;
    return getSmoothed(0) > 0.55f && getTrend() > 0.02f;
}

float PressureHistory::getEWMA() const {
    return ewma_;
}

void PressureHistory::reset() {
    history_.clear();
    ewma_ = 0.5f;
}
