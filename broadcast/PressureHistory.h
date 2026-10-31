#pragma once
#include <deque>
#include <vector>

class PressureHistory {
public:
    void addPressure(float value);
    float getSmoothed(float current) const;
    float getTrend() const;         // slope over last N samples
    float getVolatility() const;    // std dev over last N samples
    float getAcceleration() const;  // change in trend
    bool isInClimax() const;        // rising fast and high
    float getEWMA() const;
    void reset();

private:
    std::deque<float> history_;
    static constexpr size_t maxSamples_ = 30;
    float ewma_ = 0.5f;
    float alpha_ = 0.3f;
};
