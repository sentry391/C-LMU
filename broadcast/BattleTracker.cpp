#include "BattleTracker.h"
#include <algorithm>
#include <cmath>
#include <sstream>

// BattleStoryline
bool BattleStoryline::isActive(float currentTime, float timeout) const {
    return (currentTime - lastUpdateTime) < timeout;
}

bool BattleStoryline::isIntense() const {
    return lapsBattling >= 3 && avgGap < 1.5f;
}

void BattleStoryline::updateGap(float gap, float gameTime) {
    lastGap = gap;
    lastUpdateTime = gameTime;

    gapHistory.push_back(gap);
    if (gapHistory.size() > 20) {
        gapHistory.pop_front();
    }

    float sum = 0.0f;
    for (auto g : gapHistory) sum += g;
    avgGap = sum / static_cast<float>(gapHistory.size());
}

std::string BattleStoryline::getKey() const {
    std::ostringstream oss;
    int a = (std::min)(car1Id, car2Id);
    int b = (std::max)(car1Id, car2Id);
    oss << a << "-" << b;
    return oss.str();
}

// BattleTracker
std::string BattleTracker::makeKey(int a, int b) const {
    std::ostringstream oss;
    oss << (std::min)(a, b) << "-" << (std::max)(a, b);
    return oss.str();
}

void BattleTracker::updateBattles(const std::vector<DriverInfo>& drivers, float gameTime) {
    // Remove inactive battles
    for (auto it = battles_.begin(); it != battles_.end();) {
        if (!it->second.isActive(gameTime, BATTLE_TIMEOUT)) {
            it = battles_.erase(it);
        } else {
            ++it;
        }
    }

    // Find active battles between adjacent cars within gap threshold
    std::vector<size_t> onTrack;
    for (size_t i = 0; i < drivers.size(); ++i) {
        if (drivers[i].status == DriverStatus::RUNNING && !drivers[i].isPitting) {
            onTrack.push_back(i);
        }
    }

    std::sort(onTrack.begin(), onTrack.end(),
        [&](size_t a, size_t b) { return drivers[a].gapLeader < drivers[b].gapLeader; });

    for (size_t i = 0; i + 1 < onTrack.size(); ++i) {
        int leaderId = drivers[onTrack[i]].id;
        int chaserId = drivers[onTrack[i + 1]].id;

        float gap = std::abs(drivers[onTrack[i + 1]].gapLeader - drivers[onTrack[i]].gapLeader);
        if (gap >= BATTLE_GAP_THRESHOLD) continue;

        std::string key = makeKey(leaderId, chaserId);

        auto it = battles_.find(key);
        if (it == battles_.end()) {
            BattleStoryline battle;
            battle.car1Id = leaderId;
            battle.car2Id = chaserId;
            battle.updateGap(gap, gameTime);
            battles_[key] = battle;
        } else {
            it->second.updateGap(gap, gameTime);
        }
    }
}

void BattleTracker::incrementLapCounter() {
    for (auto& pair : battles_) {
        pair.second.lapsBattling++;
    }
}

const BattleStoryline* BattleTracker::getBattleForCar(int driverId) const {
    for (const auto& pair : battles_) {
        const auto& b = pair.second;
        if (b.car1Id == driverId || b.car2Id == driverId) {
            return &b;
        }
    }
    return nullptr;
}

void BattleTracker::reset() {
    battles_.clear();
}
