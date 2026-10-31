#pragma once
#include "data/types.h"
#include <unordered_map>
#include <string>
#include <set>

class ClassFocusTracker {
public:
    static constexpr float PENALTY_PER_8S = -0.01f;
    static constexpr float COMPENSATION_PER_10S = 0.01f;
    static constexpr float MAX_PENALTY = -0.15f;
    static constexpr float MAX_COMPENSATION = 0.10f;
    static constexpr float RESET_ON_CHANGE = 0.30f;
    static constexpr int PENALTY_INTERVAL = 8;
    static constexpr int COMPENSATION_INTERVAL = 10;

    void update(float deltaTime, const std::string& focusedClass,
                const std::set<Category>& activeCategories);
    void freeze() { frozen_ = true; }
    void unfreeze() { frozen_ = false; }
    void onClassChanged();
    void reset();

    float getAdjustment(const std::string& carClass) const;
    std::string normalizeClass(const std::string& carClass) const;
    std::set<std::string> getEnabledClasses() const { return enabledClasses_; }
    void setEnabledClasses(const std::set<std::string>& classes) { enabledClasses_ = classes; }

private:
    struct ClassState {
        float accumulatedFocusTime = 0.0f;
        float accumulatedUnfocusTime = 0.0f;
        float adjustment = 0.0f;
    };

    std::unordered_map<std::string, ClassState> classStates_;
    std::set<std::string> enabledClasses_ = {"HYPERCAR", "LMP2", "LMP3", "LMGT3", "LMGTE"};
    bool frozen_ = false;
    std::string lastFocusedClass_;

    void ensureClass(const std::string& normalized);
};
