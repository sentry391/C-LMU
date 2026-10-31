#pragma once
#include "data/types.h"
#include <unordered_map>
#include <deque>
#include <string>

struct BattleStoryline {
    int car1Id = 0;   // leader
    int car2Id = 0;   // chaser
    int lapsBattling = 0;
    float avgGap = 0.0f;
    float lastGap = 0.0f;
    float lastUpdateTime = 0.0f;
    std::deque<float> gapHistory;

    bool isActive(float currentTime, float timeout = 15.0f) const;
    bool isIntense() const;
    void updateGap(float gap, float gameTime);
    std::string getKey() const;
};

class BattleTracker {
public:
    void updateBattles(const std::vector<DriverInfo>& drivers, float gameTime);
    void incrementLapCounter();
    const BattleStoryline* getBattleForCar(int driverId) const;
    const std::unordered_map<std::string, BattleStoryline>& getAllBattles() const { return battles_; }
    void reset();

private:
    std::unordered_map<std::string, BattleStoryline> battles_;
    static constexpr float BATTLE_GAP_THRESHOLD = 2.0f;
    static constexpr float BATTLE_TIMEOUT = 15.0f;

    std::string makeKey(int a, int b) const;
};
