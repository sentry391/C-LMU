#include "DriverListManager.h"
#include <algorithm>
#include <iterator>

void DriverListManager::update(const GameState& state) {
    std::unique_lock lock(mutex_);
    drivers_ = state.drivers;
    nameCache_.clear();
    for (const auto& d : drivers_) {
        nameCache_[d.id] = d.name;
    }
    sortByCategoryAndPosition();
}

void DriverListManager::sortByCategoryAndPosition() {
    std::sort(drivers_.begin(), drivers_.end(),
        [](const DriverInfo& a, const DriverInfo& b) {
            if (a.category != b.category)
                return static_cast<uint8_t>(a.category) < static_cast<uint8_t>(b.category);
            return a.positionClass < b.positionClass;
        });
}

std::vector<DriverInfo> DriverListManager::getAll() const {
    std::shared_lock lock(mutex_);
    return drivers_;
}

std::vector<DriverInfo> DriverListManager::getByCategory(Category cat) const {
    std::shared_lock lock(mutex_);
    std::vector<DriverInfo> result;
    std::copy_if(drivers_.begin(), drivers_.end(), std::back_inserter(result),
        [cat](const DriverInfo& d) { return d.category == cat; });
    return result;
}

std::optional<DriverInfo> DriverListManager::getById(int id) const {
    std::shared_lock lock(mutex_);
    for (const auto& d : drivers_)
        if (d.id == id) return d;
    return std::nullopt;
}

std::optional<std::string> DriverListManager::getNameById(int id) const {
    std::shared_lock lock(mutex_);
    for (const auto& d : drivers_)
        if (d.id == id) return d.name;
    auto it = nameCache_.find(id);
    if (it != nameCache_.end()) return it->second;
    return std::nullopt;
}

std::unordered_map<int, std::string> DriverListManager::getNameCache() const {
    std::shared_lock lock(mutex_);
    return nameCache_;
}

std::vector<DriverInfo> DriverListManager::getByStatus(DriverStatus status) const {
    std::shared_lock lock(mutex_);
    std::vector<DriverInfo> result;
    std::copy_if(drivers_.begin(), drivers_.end(), std::back_inserter(result),
        [status](const DriverInfo& d) { return d.status == status; });
    return result;
}

std::vector<Category> DriverListManager::getActiveCategories() const {
    std::shared_lock lock(mutex_);
    std::vector<Category> cats;
    for (const auto& d : drivers_) {
        if (std::find(cats.begin(), cats.end(), d.category) == cats.end())
            cats.push_back(d.category);
    }
    return cats;
}

void DriverListManager::clear() {
    std::unique_lock lock(mutex_);
    drivers_.clear();
    nameCache_.clear();
}
