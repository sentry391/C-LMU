#pragma once
#include "data/types.h"
#include "PressureHistory.h"
#include "ActionCluster.h"
#include "OvertakePredictor.h"
#include <set>
#include <unordered_map>
#include <vector>
#include <memory>

class IncidentTracker;
class FavoritesManager;
class ActionClusterDetector;
class OvertakePredictor;
class BattleTracker;
class ClassFocusTracker;

class DriverAutopilot {
public:
    DriverAutopilot();
    ~DriverAutopilot();

    void setEnabled(bool e) { enabled_ = e; }
    bool isEnabled() const { return enabled_; }

    void setSwitchInterval(float s) { switchInterval_ = (s > 1.0f ? s : 1.0f); }
    float getSwitchInterval() const { return switchInterval_; }

    void setAccidentFocusEnabled(bool e) { accidentFocusEnabled_ = e; }
    bool isAccidentFocusEnabled() const { return accidentFocusEnabled_; }

    void setMode(AutopilotMode m);
    AutopilotMode getMode() const { return mode_; }

    void setCustomWeights(const AutopilotWeights& w) { customWeights_ = w; }
    const AutopilotWeights& getCustomWeights() const { return customWeights_; }

    void setPreferredCarRotationSeconds(float s) { preferredCarRotationSeconds_ = s; }
    float getPreferredCarRotationSeconds() const { return preferredCarRotationSeconds_; }

    void addPreferredCar(int id);
    void removePreferredCar(int id);
    void clearPreferredCars();
    const std::set<int>& getPreferredCars() const { return preferredCarIds_; }
    bool isPreferredCar(int id) const { return preferredCarIds_.count(id) > 0; }
    bool isPreferredCarModeActive() const { return !preferredCarIds_.empty(); }

    void setEnabledClasses(const std::set<Category>& classes) { enabledClasses_ = classes; }
    const std::set<Category>& getEnabledClasses() const { return enabledClasses_; }

    void tick(float deltaTime, const GameState& state,
              const IncidentTracker& incidents,
              const FavoritesManager& favorites);

    int getCurrentDriverId() const { return currentDriverId_; }
    float getHoldTimeRemaining() const { return holdTimeRemaining_; }
    void forceReselect() { timer_ = switchInterval_; }

    void reset();
    const char* getModeName() const;

    // Access to sub-systems for UI
    ActionClusterDetector* getClusterDetector() { return clusterDetector_.get(); }
    OvertakePredictor* getOvertakePredictor() { return overtakePredictor_.get(); }
    BattleTracker* getBattleTracker() { return battleTracker_.get(); }
    ClassFocusTracker* getClassFocusTracker() { return classFocusTracker_.get(); }

private:
    bool enabled_ = true;
    float switchInterval_ = 8.0f;
    bool accidentFocusEnabled_ = true;
    float accidentHoldDuration_ = 4.0f;
    AutopilotMode mode_ = AutopilotMode::BALANCED;
    AutopilotWeights customWeights_;
    AutopilotWeights effectiveWeights_;
    std::set<Category> enabledClasses_ = {
        Category::HYPERCAR, Category::LMP2, Category::LMP3, Category::LMGT3, Category::LMGTE, Category::IC
    };

    int currentDriverId_ = -1;
    float timer_ = 0.0f;
    float holdTimeRemaining_ = 0.0f;
    bool onAccidentHold_ = false;
    float accidentCooldown_ = 0.0f;
    RacePhase currentPhase_ = RacePhase::UNKNOWN;

    std::unordered_map<int, float> cooldowns_;
    std::unordered_map<int, PressureHistory> pressureHistories_;

    std::set<int> preferredCarIds_;
    int preferredCarRotationIndex_ = 0;
    float preferredCarRotationSeconds_ = 20.0f;
    float preferredCarHoldTimer_ = 0.0f;

    // Sub-systems
    std::unique_ptr<ActionClusterDetector> clusterDetector_;
    std::unique_ptr<OvertakePredictor> overtakePredictor_;
    std::unique_ptr<BattleTracker> battleTracker_;
    std::unique_ptr<ClassFocusTracker> classFocusTracker_;

    // Stopped car tracking (exclude from selection after >10s)
    std::unordered_map<int, float> stoppedSince_;
    std::unordered_map<int, float> movingSince_; // time when car started moving >15km/h

    // Cached calculations per tick
    std::vector<ActionCluster> lastClusters_;
    std::vector<OvertakePrediction> lastPredictions_;

    int selectNextDriver(const GameState& state,
                         const IncidentTracker& incidents,
                         const FavoritesManager& favorites);
    int pickRandomDriver(const std::vector<DriverInfo>& drivers, float favWeight, float gameTime);
    int pickBestDriver(const GameState& state, const FavoritesManager& favorites);
    bool isEffectivelyStopped(int driverId, float gameTime) const;

    void computeEffectiveWeights();
    float calculateScore(const GameState& state, const DriverInfo& car,
                         const FavoritesManager& favorites);
    float calculatePositionScore(const DriverInfo& car, int totalCars) const;
    float calculateProximityScore(const DriverInfo& car,
                                  const std::vector<DriverInfo>& drivers) const;
    float calculatePaceScore(const DriverInfo& car) const;
    float calculateBattleScore(const DriverInfo& car) const;
    float calculateOvertakeScore(const DriverInfo& car) const;
    float calculateFuelScore(const DriverInfo& car) const;
    float calculateConsistencyScore(const DriverInfo& car) const;
    float calculateClusterBonus(const DriverInfo& car) const;
    float calculatePredictionScore(const DriverInfo& car) const;
    float calculateUrgencyScore(const DriverInfo& car, const GameState& state) const;
    float calculateTrendingScore(int driverId) const;
    float calculateVolatilityScore(int driverId) const;
    float calculateStorylineScore(const DriverInfo& car) const;
    float calculateClosingLapsScore(const DriverInfo& car, const GameState& state) const;

    float getMinStayTime() const;
    float getChangeThreshold() const;
    void pruneCooldowns(float gameTime);
    std::vector<int> getValidPreferredCars(const GameState& state) const;
};
