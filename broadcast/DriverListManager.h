#pragma once
#include "data/types.h"
#include <vector>
#include <string>
#include <unordered_map>
#include <optional>
#include <shared_mutex>

class DriverListManager {
public:
    void update(const GameState& state);
    void sortByCategoryAndPosition();

    std::vector<DriverInfo> getAll() const;
    std::vector<DriverInfo> getByCategory(Category cat) const;
    std::optional<DriverInfo> getById(int id) const;
    std::vector<DriverInfo> getByStatus(DriverStatus status) const;

    std::optional<std::string> getNameById(int id) const;
    std::unordered_map<int, std::string> getNameCache() const;

    std::vector<Category> getActiveCategories() const;

    void clear();

private:
    mutable std::shared_mutex mutex_;
    std::vector<DriverInfo> drivers_;
    std::unordered_map<int, std::string> nameCache_;
};
