#pragma once
#include "data/types.h"
#include <set>

class ConfigManager;

class FavoritesManager {
public:
    explicit FavoritesManager(ConfigManager* config = nullptr);

    void setConfigManager(ConfigManager* config) { config_ = config; }
    void loadFromConfig();

    bool isFavorite(int driverId) const;
    bool isAnyFavorite() const { return !favoriteIds_.empty(); }
    int getFavoriteCount() const { return static_cast<int>(favoriteIds_.size()); }

    void toggle(int driverId);
    const std::set<int>& getAll() const { return favoriteIds_; }

    std::vector<DriverInfo> getFavoritesDrivers(const std::vector<DriverInfo>& allDrivers) const;

private:
    ConfigManager* config_ = nullptr;
    std::set<int> favoriteIds_;
};
