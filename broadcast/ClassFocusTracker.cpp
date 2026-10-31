#include "ClassFocusTracker.h"
#include <algorithm>
#include <cctype>

std::string ClassFocusTracker::normalizeClass(const std::string& carClass) const {
    std::string c;
    for (auto ch : carClass) {
        c.push_back(static_cast<char>(toupper(static_cast<unsigned char>(ch))));
    }
    if (c.find("HYPERCAR") != std::string::npos || c.find("HYPER") != std::string::npos ||
        c.find("LMH") != std::string::npos || c.find("LMDH") != std::string::npos)
        return "HYPERCAR";
    if (c.find("LMP2") != std::string::npos) return "LMP2";
    if (c.find("GT3") != std::string::npos || c.find("LMGT3") != std::string::npos ||
        c.find("GT") != std::string::npos)
        return "LMGT3";
    return c;
}

void ClassFocusTracker::ensureClass(const std::string& normalized) {
    if (classStates_.find(normalized) == classStates_.end()) {
        classStates_[normalized] = ClassState{};
    }
}

void ClassFocusTracker::update(float deltaTime, const std::string& focusedClass,
                                const std::set<Category>& activeCategories)
{
    if (frozen_) return;

    // Ensure all active categories exist
    for (auto cat : activeCategories) {
        std::string name;
        switch (cat) {
            case Category::HYPERCAR: name = "HYPERCAR"; break;
            case Category::LMP2: name = "LMP2"; break;
            case Category::LMGT3: name = "LMGT3"; break;
            default: continue;
        }
        ensureClass(name);
    }

    for (auto& pair : classStates_) {
        const auto& cls = pair.first;
        auto& state = pair.second;

        if (cls == focusedClass) {
            state.accumulatedFocusTime += deltaTime;
            state.accumulatedUnfocusTime = 0.0f;
        } else {
            state.accumulatedUnfocusTime += deltaTime;
            state.accumulatedFocusTime = 0.0f;
        }

        // Apply penalty for focused class
        if (cls == focusedClass && state.accumulatedFocusTime > PENALTY_INTERVAL) {
            state.accumulatedFocusTime = 0.0f;
            state.adjustment += PENALTY_PER_8S;
            state.adjustment = (std::max)(state.adjustment, MAX_PENALTY);
        }

        // Apply compensation for unfocused classes
        if (cls != focusedClass && state.accumulatedUnfocusTime > COMPENSATION_INTERVAL) {
            state.accumulatedUnfocusTime = 0.0f;
            state.adjustment += COMPENSATION_PER_10S;
            state.adjustment = (std::min)(state.adjustment, MAX_COMPENSATION);
        }
    }

    lastFocusedClass_ = focusedClass;
}

void ClassFocusTracker::onClassChanged() {
    if (!lastFocusedClass_.empty()) {
        auto it = classStates_.find(lastFocusedClass_);
        if (it != classStates_.end()) {
            it->second.accumulatedFocusTime *= RESET_ON_CHANGE;
        }
    }
}

float ClassFocusTracker::getAdjustment(const std::string& carClass) const {
    auto it = classStates_.find(normalizeClass(carClass));
    if (it != classStates_.end()) {
        return it->second.adjustment;
    }
    return 0.0f;
}

void ClassFocusTracker::reset() {
    classStates_.clear();
    lastFocusedClass_.clear();
    frozen_ = false;
}
