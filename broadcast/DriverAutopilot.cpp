#include "DriverAutopilot.h"
#include "IncidentTracker.h"
#include "FavoritesManager.h"
#include "ActionCluster.h"
#include "OvertakePredictor.h"
#include "BattleTracker.h"
#include "ClassFocusTracker.h"
#include <random>
#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>

namespace {
    std::mt19937& rng() {
        static std::mt19937 engine(std::random_device{}());
        return engine;
    }
    float randomFloat(float min, float max) {
        std::uniform_real_distribution<float> dist(min, max);
        return dist(rng());
    }
}

DriverAutopilot::DriverAutopilot() {
    clusterDetector_ = std::make_unique<ActionClusterDetector>();
    overtakePredictor_ = std::make_unique<OvertakePredictor>();
    battleTracker_ = std::make_unique<BattleTracker>();
    classFocusTracker_ = std::make_unique<ClassFocusTracker>();
}

DriverAutopilot::~DriverAutopilot() = default;

void DriverAutopilot::setMode(AutopilotMode m) {
    mode_ = m;
    computeEffectiveWeights();
}

void DriverAutopilot::computeEffectiveWeights() {
    switch (mode_) {
        case AutopilotMode::BALANCED:
            effectiveWeights_ = AutopilotWeights{1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
                                                 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.5f};
            break;
        case AutopilotMode::LEADER_ONLY:
            effectiveWeights_ = AutopilotWeights{0.3f, 2.0f, 1.0f, 0.3f, 0.3f, 0.5f,
                                                 1.0f, 0.3f, 0.3f, 0.5f, 0.3f, 0.5f, 0.5f, 1.5f, 0.3f};
            break;
        case AutopilotMode::MAX_ACTION:
            effectiveWeights_ = AutopilotWeights{1.8f, 0.5f, 0.5f, 2.0f, 2.0f, 0.5f,
                                                 0.5f, 1.5f, 1.5f, 1.0f, 2.0f, 1.0f, 1.0f, 0.5f, 0.5f};
            break;
        case AutopilotMode::WHOLE_GRID:
            effectiveWeights_ = AutopilotWeights{0.5f, 0.5f, 0.5f, 0.3f, 0.3f, 0.3f,
                                                 0.3f, 0.3f, 0.3f, 0.3f, 0.3f, 0.3f, 0.3f, 0.3f, 0.3f};
            break;
        case AutopilotMode::CUSTOM:
            effectiveWeights_ = customWeights_;
            break;
    }
}

void DriverAutopilot::tick(float deltaTime, const GameState& state,
                            const IncidentTracker& incidents,
                            const FavoritesManager& favorites)
{
    if (!enabled_) return;
    timer_ += deltaTime;
    currentPhase_ = state.racePhase;

    // Initial selection: pick a driver as soon as one is available instead of
    // waiting out the full switch interval on startup / re-enable.
    if (currentDriverId_ < 0) {
        int first = selectNextDriver(state, incidents, favorites);
        if (first >= 0) {
            currentDriverId_ = first;
            timer_ = 0.0f;
            cooldowns_[first] = state.gameTime + getMinStayTime();
        }
        return;
    }

    // Accident focus (skip if accident car is stopped/pitting/retired)
    if (accidentCooldown_ > 0.0f) {
        accidentCooldown_ -= deltaTime;
    }
    if (accidentFocusEnabled_ && incidents.hasActiveIncident() && accidentCooldown_ <= 0.0f) {
        int accidentDriver = incidents.getLatestIncidentDriverId();
        if (accidentDriver >= 0 && accidentDriver != currentDriverId_) {
            auto isStoppedOrIrrelevant = [&](int id) {
                for (const auto& d : state.drivers) {
                    if (d.id != id) continue;
                    if (d.isPitting || d.status == DriverStatus::PIT) return true;
                    if (d.status == DriverStatus::DNF || d.status == DriverStatus::DSQ) return true;
                    if (isEffectivelyStopped(id, state.gameTime)) return true;
                    return false;
                }
                return true; // car not found in state → irrelevant
            };
            if (!isStoppedOrIrrelevant(accidentDriver)) {
                currentDriverId_ = accidentDriver;
                holdTimeRemaining_ = accidentHoldDuration_;
                timer_ = 0.0f;
                onAccidentHold_ = true;
                return;
            }
        }
        if (onAccidentHold_) {
            holdTimeRemaining_ -= deltaTime;
            bool carBecameIrrelevant = false;
            for (const auto& d : state.drivers) {
                if (d.id == currentDriverId_ && (d.isPitting ||
                    d.status == DriverStatus::PIT || d.status == DriverStatus::DNF ||
                    d.status == DriverStatus::DSQ || isEffectivelyStopped(d.id, state.gameTime))) {
                    carBecameIrrelevant = true;
                    break;
                }
            }
            if (carBecameIrrelevant || holdTimeRemaining_ <= 0.0f) {
                onAccidentHold_ = false;
                timer_ = 0.0f;
                // Longer cooldown after a hold so the autopilot does not keep
                // re-hijacking the same crash car while its incident stays active.
                accidentCooldown_ = std::max(switchInterval_, 20.0f);
                int next = selectNextDriver(state, incidents, favorites);
                if (next >= 0) {
                    currentDriverId_ = next;
                    cooldowns_[next] = state.gameTime + getMinStayTime();
                }
                // If selectNextDriver has no valid target (empty grid / every
                // car pitting or stopped), keep the current car instead of
                // stranding the autopilot on -1; the normal timer path below
                // will retry the selection on a later tick.
            }
            return;
        }
    }
    onAccidentHold_ = false;
    pruneCooldowns(state.gameTime);

    // Update stopped-car tracking — exclude from selection after 10s at < 10 km/h
    // Uses hysteresis: only clear stoppedSince_ after 3s continuous speed > 15 km/h
    for (const auto& d : state.drivers) {
        if (d.speed < 10.0f && !d.isPitting && d.status == DriverStatus::RUNNING) {
            if (stoppedSince_.find(d.id) == stoppedSince_.end())
                stoppedSince_[d.id] = state.gameTime;
            movingSince_.erase(d.id);
        } else if (d.speed > 15.0f) {
            if (movingSince_.find(d.id) == movingSince_.end())
                movingSince_[d.id] = state.gameTime;
            else if (state.gameTime - movingSince_[d.id] >= 3.0f)
                stoppedSince_.erase(d.id);
        } else {
            movingSince_.erase(d.id);
        }
    }

    // Update sub-systems once per tick
    lastClusters_ = clusterDetector_->detectClusters(state.drivers);
    lastPredictions_ = overtakePredictor_->getAllPredictions(state.drivers);
    battleTracker_->updateBattles(state.drivers, state.gameTime);

    // Update pressure history for each driver
    for (const auto& d : state.drivers) {
        float raw = calculatePositionScore(d, static_cast<int>(state.drivers.size()));
        pressureHistories_[d.id].addPressure(raw);
    }

    // Update class focus tracker every frame (smooth accumulation)
    if (currentDriverId_ >= 0) {
        for (const auto& d : state.drivers) {
            if (d.id == currentDriverId_) {
                std::set<Category> activeCats;
                for (const auto& dd : state.drivers) activeCats.insert(dd.category);
                classFocusTracker_->update(deltaTime, classFocusTracker_->normalizeClass(d.carClass), activeCats);
                break;
            }
        }
    }

    // Preferred car hold timer (overrides normal switching)
    if (preferredCarHoldTimer_ > 0.0f) {
        preferredCarHoldTimer_ -= deltaTime;
        if (preferredCarHoldTimer_ <= 0.0f) {
            timer_ = switchInterval_;
        }
        // If preferred car mode was disabled while timer was running, clear it
        if (!isPreferredCarModeActive()) {
            preferredCarHoldTimer_ = 0.0f;
        }
        return;
    }

    // Immediate switch if current driver is pitting or in garage
    if (currentDriverId_ >= 0) {
        for (const auto& d : state.drivers) {
            if (d.id == currentDriverId_ && (d.isPitting || d.status == DriverStatus::PIT)) {
                int switched = selectNextDriver(state, incidents, favorites);
                if (switched >= 0) {
                    currentDriverId_ = switched;
                    timer_ = 0.0f;
                    cooldowns_[switched] = state.gameTime + getMinStayTime();
                }
                break;
            }
        }
    }

    if (timer_ >= switchInterval_) {
        timer_ = 0.0f;
        int newDriver = -1;

        // Preferred car rotation
        if (isPreferredCarModeActive()) {
            auto validPreferred = getValidPreferredCars(state);
            if (!validPreferred.empty()) {
                if (preferredCarRotationIndex_ >= static_cast<int>(validPreferred.size()))
                    preferredCarRotationIndex_ = 0;
                newDriver = validPreferred[preferredCarRotationIndex_];
                preferredCarRotationIndex_ = (preferredCarRotationIndex_ + 1) % static_cast<int>(validPreferred.size());
                preferredCarHoldTimer_ = preferredCarRotationSeconds_;
            }
        }

        if (newDriver < 0) {
            newDriver = selectNextDriver(state, incidents, favorites);
        }

        if (newDriver >= 0) {
            // Notify class focus tracker if class changed
            if (currentDriverId_ >= 0) {
                std::string prevClass, newClass;
                for (const auto& d : state.drivers) {
                    if (d.id == currentDriverId_) prevClass = classFocusTracker_->normalizeClass(d.carClass);
                    if (d.id == newDriver) newClass = classFocusTracker_->normalizeClass(d.carClass);
                }
                if (!prevClass.empty() && !newClass.empty() && newClass != prevClass)
                    classFocusTracker_->onClassChanged();
            }
            currentDriverId_ = newDriver;
            cooldowns_[currentDriverId_] = state.gameTime + getMinStayTime();
        }
    }
}

int DriverAutopilot::selectNextDriver(const GameState& state,
                                       const IncidentTracker& /*incidents*/,
                                       const FavoritesManager& favorites)
{
    if (state.drivers.empty()) return -1;

    switch (mode_) {
        case AutopilotMode::LEADER_ONLY: {
            const DriverInfo* best = nullptr;
            for (const auto& d : state.drivers) {
                if (d.isPitting || d.status == DriverStatus::PIT) continue;
                if (d.status == DriverStatus::DNF || d.status == DriverStatus::DSQ) continue;
                if (isEffectivelyStopped(d.id, state.gameTime)) continue;
                if (!best || d.position < best->position) best = &d;
            }
            return best ? best->id : -1;
        }
        case AutopilotMode::WHOLE_GRID:
            return pickRandomDriver(state.drivers, favorites.isAnyFavorite() ? 0.4f : 0.0f, state.gameTime);
        case AutopilotMode::MAX_ACTION:
        case AutopilotMode::BALANCED:
        case AutopilotMode::CUSTOM:
        default:
            return pickBestDriver(state, favorites);
    }
}

int DriverAutopilot::pickBestDriver(const GameState& state, const FavoritesManager& favorites) {
    struct Scored {
        int id;
        float score;
        std::string carClass;
    };
    std::vector<Scored> scored;
    scored.reserve(state.drivers.size());

    for (const auto& d : state.drivers) {
        if (d.status == DriverStatus::DNF || d.status == DriverStatus::DSQ) continue;
        if (d.isPitting || d.status == DriverStatus::PIT) continue;
        if (enabledClasses_.find(d.category) == enabledClasses_.end()) continue;
        if (isEffectivelyStopped(d.id, state.gameTime)) continue;
        float score = calculateScore(state, d, favorites);
        scored.push_back({d.id, score, d.carClass});
    }

    if (scored.empty()) return -1;

    std::sort(scored.begin(), scored.end(),
        [](const Scored& a, const Scored& b) { return a.score > b.score; });

    if (scored.size() > 1 && scored[0].id == currentDriverId_) {
        float ratio = scored[0].score / std::max(scored[1].score, 0.001f);
        float threshold = getChangeThreshold();
        if (ratio < threshold) {
            return scored[1].id;
        }
    }

    return scored[0].id;
}

int DriverAutopilot::pickRandomDriver(const std::vector<DriverInfo>& drivers, float favWeight, float gameTime) {
    std::vector<int> favorites;
    std::vector<int> others;
    for (const auto& d : drivers) {
        if (d.status == DriverStatus::DNF || d.status == DriverStatus::DSQ) continue;
        if (d.isPitting || d.status == DriverStatus::PIT) continue;
        if (isEffectivelyStopped(d.id, gameTime)) continue;
        if (d.isFavorite) favorites.push_back(d.id);
        else others.push_back(d.id);
    }
    if (favorites.empty() && others.empty()) return -1;
    if (!favorites.empty() && randomFloat(0.0f, 1.0f) < favWeight) {
        std::uniform_int_distribution<size_t> dist(0, favorites.size() - 1);
        return favorites[dist(rng())];
    }
    auto& pool = others.empty() ? favorites : others;
    if (pool.empty()) return -1;
    std::uniform_int_distribution<size_t> dist(0, pool.size() - 1);
    return pool[dist(rng())];
}

float DriverAutopilot::calculateScore(const GameState& state, const DriverInfo& car,
                                      const FavoritesManager& favorites)
{
    int total = static_cast<int>(state.drivers.size());
    if (total == 0) return 0.0f;

    float basePressure = 0.0f;
    float weightSum = 0.0f;

    auto addCategory = [&](float value, float weight, const char* name) {
        basePressure += value * weight;
        weightSum += weight;
    };

    addCategory(calculateProximityScore(car, state.drivers), effectiveWeights_.proximity, "proximity");
    addCategory(calculatePositionScore(car, total), effectiveWeights_.position, "position");
    addCategory(calculatePaceScore(car), effectiveWeights_.pace, "pace");
    addCategory(calculateBattleScore(car), effectiveWeights_.battle, "battle");
    addCategory(calculateOvertakeScore(car), effectiveWeights_.overtake, "overtake");
    addCategory(calculateFuelScore(car), effectiveWeights_.fuel, "fuel");
    addCategory(calculateConsistencyScore(car), effectiveWeights_.consistency, "consistency");
    addCategory(calculateStorylineScore(car), effectiveWeights_.storyline, "storyline");
    addCategory(calculatePredictionScore(car), effectiveWeights_.prediction, "prediction");
    addCategory(calculateUrgencyScore(car, state), effectiveWeights_.urgency, "urgency");
    addCategory(calculateClusterBonus(car), effectiveWeights_.cluster, "cluster");
    addCategory(calculateTrendingScore(car.id), effectiveWeights_.trending, "trending");
    addCategory(calculateVolatilityScore(car.id), effectiveWeights_.volatility, "volatility");
    addCategory(calculateClosingLapsScore(car, state), effectiveWeights_.closingLaps, "closingLaps");

    if (weightSum > 0.0f) basePressure /= weightSum;

    // Class normalization (per-class range)
    float classMin = 1.0f, classMax = 0.0f;
    for (const auto& d : state.drivers) {
        if (d.category == car.category && d.status == DriverStatus::RUNNING) {
            float p = calculatePositionScore(d, total) * effectiveWeights_.position +
                      calculateProximityScore(d, state.drivers) * effectiveWeights_.proximity;
            p /= (effectiveWeights_.position + effectiveWeights_.proximity + 0.001f);
            if (p < classMin) classMin = p;
            if (p > classMax) classMax = p;
        }
    }
    float classRange = classMax - classMin;
    float classNormalized = (classRange > 0.001f) ? (basePressure - classMin) / classRange : basePressure;
    classNormalized = std::clamp(classNormalized, 0.0f, 1.0f);

    // Final blend
    float finalPressure = basePressure * 0.6f + classNormalized * 0.4f;

    // GT3/LMGT3 bonus
    std::string cls;
    for (auto ch : car.carClass)
        cls.push_back(static_cast<char>(::toupper(static_cast<unsigned char>(ch))));
    if (cls.find("GT3") != std::string::npos || cls.find("GTE") != std::string::npos) {
        finalPressure += 0.05f;
    }

    // Favorite bonus
    if (favorites.isFavorite(car.id)) {
        finalPressure += 0.10f;
    }

    // Preferred car bonus
    if (isPreferredCar(car.id)) {
        finalPressure += effectiveWeights_.preferred;
    }

    // On-track filter: exclude pitting/garage cars from selection
    if (car.isPitting || car.status == DriverStatus::PIT) return 0.0f;

    // Cooldown penalty
    auto it = cooldowns_.find(car.id);
    if (it != cooldowns_.end() && it->second > state.gameTime) {
        float remaining = it->second - state.gameTime;
        finalPressure -= remaining * 0.03f;
    }

    // Contextual modifiers
    auto pit = pressureHistories_.find(car.id);
    if (pit != pressureHistories_.end()) {
        if (pit->second.isInClimax()) finalPressure += 0.10f;
        float vol = pit->second.getVolatility();
        if (vol > 0.3f) finalPressure *= 0.85f;
        if (pit->second.getAcceleration() > 0.01f) finalPressure += 0.08f;
    }

    // Class compensation adjustment
    float classAdj = classFocusTracker_->getAdjustment(car.carClass);
    finalPressure += classAdj;

    // Random spread
    finalPressure += randomFloat(0.0f, 1.0f) * 0.02f - 0.01f;

    // Finish bonus: in FINISH phase, favor cars that have finished (max laps)
    if (currentPhase_ == RacePhase::FINISH) {
        int maxLaps = 0;
        int totalDrivers = static_cast<int>(state.drivers.size());
        for (int i = 0; i < totalDrivers; ++i) {
            if (state.drivers[i].lapsCompleted > maxLaps)
                maxLaps = state.drivers[i].lapsCompleted;
        }
        if (maxLaps > 0 && car.lapsCompleted >= maxLaps)
            finalPressure += 0.25f;
    }

    return std::clamp(finalPressure, 0.05f, 1.05f);
}

float DriverAutopilot::calculatePositionScore(const DriverInfo& car, int totalCars) const {
    if (totalCars <= 1) return 1.0f;
    float score = 1.0f - ((car.position - 1) / static_cast<float>(totalCars - 1));
    if (car.position == 1) score = std::max(score, 0.95f);
    if (car.position <= 3) score += 0.1f;
    if (car.gapLeader > 45.0f) score *= 0.3f;
    else if (car.gapLeader > 25.0f) score *= 0.5f;
    else if (car.gapLeader > 12.0f) score *= 0.75f;
    return std::clamp(score, 0.0f, 1.0f);
}

float DriverAutopilot::calculateProximityScore(const DriverInfo& car,
                                                const std::vector<DriverInfo>& drivers) const
{
    float gapFront = (car.gapNext > 0.0f) ? car.gapNext : 3.0f;
    float gapRear = 3.0f;
    for (const auto& d : drivers) {
        if (d.position == car.position + 1 && d.id != car.id) {
            gapRear = std::abs(car.gapLeader - d.gapLeader);
            break;
        }
    }
    float closest = std::min({gapFront, gapRear, 3.0f});
    return 1.0f - (closest / 3.0f);
}

float DriverAutopilot::calculatePaceScore(const DriverInfo& car) const {
    if (car.lastLapTime <= 0.0f || car.bestLapTime <= 0.0f) return 0.5f;
    float delta = car.lastLapTime - car.bestLapTime;
    if (delta <= 0.2f) return 1.0f;
    if (delta <= 0.5f) return 0.9f;
    if (delta <= 0.8f) return 0.75f;
    if (delta <= 1.2f) return 0.55f;
    if (delta <= 2.0f) return 0.35f;
    return 0.15f;
}

float DriverAutopilot::calculateBattleScore(const DriverInfo& car) const {
    if (car.gapNext > 0.0f && car.gapNext < 1.5f) {
        float intensity = 1.0f - (car.gapNext / 1.5f);
        if (car.position <= 3) intensity += 0.2f;
        return std::clamp(intensity, 0.0f, 1.0f);
    }
    // Check battle tracker
    if (battleTracker_) {
        auto* battle = battleTracker_->getBattleForCar(car.id);
        if (battle && battle->isIntense()) return 0.8f;
    }
    return 0.15f;
}

float DriverAutopilot::calculateOvertakeScore(const DriverInfo& car) const {
    if (car.positionChange > 0) return 1.0f;
    if (car.positionChange < 0) {
        // Lost position due to pit
        if (car.isPitting) return 0.95f;
        return 0.5f;
    }
    if (car.position <= 3) return 0.35f;
    return 0.15f;
}

float DriverAutopilot::calculateFuelScore(const DriverInfo& car) const {
    float fuel = car.fuelPercent;
    if (fuel < 8.0f) return 1.0f;
    if (fuel < 15.0f) return 0.88f;
    if (fuel < 25.0f) return 0.72f;
    if (fuel < 40.0f) return 0.55f;
    if (fuel < 60.0f) return 0.40f;
    return 0.25f;
}

float DriverAutopilot::calculateConsistencyScore(const DriverInfo& car) const {
    if (car.lastLapTime <= 0.0f || car.bestLapTime <= 0.0f) return 0.5f;
    float deltaPct = ((car.lastLapTime - car.bestLapTime) / car.bestLapTime) * 100.0f;
    if (deltaPct < 0.3f) return 1.0f;
    if (deltaPct < 0.7f) return 0.88f;
    if (deltaPct < 1.3f) return 0.70f;
    if (deltaPct < 2.5f) return 0.45f;
    if (deltaPct < 5.0f) return 0.25f;
    return 0.10f;
}

float DriverAutopilot::calculateClusterBonus(const DriverInfo& car) const {
    return clusterDetector_ ? clusterDetector_->getClusterBonus(car.id, lastClusters_) : 0.0f;
}

float DriverAutopilot::calculatePredictionScore(const DriverInfo& car) const {
    if (lastPredictions_.empty()) return 0.2f;
    for (const auto& p : lastPredictions_) {
        if (p.chaserId == car.id && p.isImminent()) {
            return 0.2f + p.likelihood * 0.8f;
        }
    }
    return 0.2f;
}

float DriverAutopilot::calculateUrgencyScore(const DriverInfo& car, const GameState& state) const {
    if (currentPhase_ == RacePhase::CLOSING_LAPS || currentPhase_ == RacePhase::FINISH) {
        if (car.fuelPercent < 12.0f) return 1.0f;
        if (car.position == 1) return 0.95f;
        if (car.position <= 3) return 0.75f;
    }
    return 0.2f;
}

float DriverAutopilot::calculateTrendingScore(int driverId) const {
    auto it = pressureHistories_.find(driverId);
    if (it == pressureHistories_.end()) return 0.6f;
    float trend = it->second.getTrend();
    if (trend > 0.02f) return 0.8f;
    if (trend < -0.02f) return 0.4f;
    return 0.6f;
}

float DriverAutopilot::calculateVolatilityScore(int driverId) const {
    auto it = pressureHistories_.find(driverId);
    if (it == pressureHistories_.end()) return 1.0f;
    float vol = it->second.getVolatility();
    if (vol > 0.25f) return 0.3f;
    if (vol > 0.15f) return 0.6f;
    return 1.0f;
}

float DriverAutopilot::calculateStorylineScore(const DriverInfo& car) const {
    if (!battleTracker_) return 0.3f;
    auto* battle = battleTracker_->getBattleForCar(car.id);
    if (battle) {
        return 0.3f + (battle->isIntense() ? 0.7f : 0.3f);
    }
    return 0.3f;
}

float DriverAutopilot::calculateClosingLapsScore(const DriverInfo& car, const GameState& state) const {
    if (currentPhase_ != RacePhase::CLOSING_LAPS && currentPhase_ != RacePhase::FINISH) return 0.5f;
    if (car.position == 1) return 1.0f;
    if (car.position <= 3) return 0.9f;
    if (car.position <= 5) return 0.75f;
    if (car.position <= 10) return 0.6f;
    return 0.5f;
}

float DriverAutopilot::getMinStayTime() const {
    switch (currentPhase_) {
        case RacePhase::COUNTDOWN: return 2.0f;
        case RacePhase::START: return 3.0f;
        case RacePhase::MID_RACE: return 4.0f;
        case RacePhase::CLOSING_LAPS: return 6.0f;
        case RacePhase::FINISH: return 3.0f;
        default: return 4.0f;
    }
}

float DriverAutopilot::getChangeThreshold() const {
    switch (currentPhase_) {
        case RacePhase::START: return 1.10f;
        case RacePhase::MID_RACE: return 1.25f;
        case RacePhase::CLOSING_LAPS: return 1.15f;
        case RacePhase::FINISH: return 1.10f;
        default: return 1.20f;
    }
}

bool DriverAutopilot::isEffectivelyStopped(int driverId, float gameTime) const {
    auto it = stoppedSince_.find(driverId);
    if (it == stoppedSince_.end()) return false;
    return (gameTime - it->second) >= 10.0f;
}

void DriverAutopilot::pruneCooldowns(float gameTime) {
    for (auto it = cooldowns_.begin(); it != cooldowns_.end();) {
        if (it->second < gameTime) it = cooldowns_.erase(it);
        else ++it;
    }
}

void DriverAutopilot::reset() {
    currentDriverId_ = -1;
    timer_ = 0.0f;
    holdTimeRemaining_ = 0.0f;
    onAccidentHold_ = false;
    accidentCooldown_ = 0.0f;
    cooldowns_.clear();
    stoppedSince_.clear();
    movingSince_.clear();
    pressureHistories_.clear();
    lastClusters_.clear();
    lastPredictions_.clear();
    preferredCarRotationIndex_ = 0;
    preferredCarHoldTimer_ = 0.0f;
    if (battleTracker_) battleTracker_->reset();
    if (classFocusTracker_) classFocusTracker_->reset();
}

void DriverAutopilot::addPreferredCar(int id) {
    preferredCarIds_.insert(id);
}

void DriverAutopilot::removePreferredCar(int id) {
    preferredCarIds_.erase(id);
}

void DriverAutopilot::clearPreferredCars() {
    preferredCarIds_.clear();
    preferredCarHoldTimer_ = 0.0f;
}

std::vector<int> DriverAutopilot::getValidPreferredCars(const GameState& state) const {
    std::vector<int> result;
    for (const auto& d : state.drivers) {
        if (preferredCarIds_.count(d.id) == 0) continue;
        if (d.status == DriverStatus::DNF || d.status == DriverStatus::DSQ) continue;
        if (d.speed < 5.0f && d.id != currentDriverId_) continue;
        if (d.isPitting) continue;
        result.push_back(d.id);
    }
    return result;
}

const char* DriverAutopilot::getModeName() const {
    switch (mode_) {
        case AutopilotMode::BALANCED: return "Balanced";
        case AutopilotMode::LEADER_ONLY: return "Leader Only";
        case AutopilotMode::MAX_ACTION: return "Max Action";
        case AutopilotMode::WHOLE_GRID: return "Whole Grid";
        case AutopilotMode::CUSTOM: return "Custom";
        default: return "Unknown";
    }
}
