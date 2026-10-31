#include "FavoritesManager.h"
#include "core/ConfigManager.h"
#include <algorithm>
#include <iterator>

FavoritesManager::FavoritesManager(ConfigManager* config)
    : config_(config) {
    loadFromConfig();
}

void FavoritesManager::loadFromConfig() {
    if (config_)
        favoriteIds_ = config_->get().favoriteDrivers;
}

bool FavoritesManager::isFavorite(int driverId) const {
    return favoriteIds_.contains(driverId);
}

void FavoritesManager::toggle(int driverId) {
    if (isFavorite(driverId))
        favoriteIds_.erase(driverId);
    else
        favoriteIds_.insert(driverId);
    if (config_) {
        config_->setFavoriteDrivers(favoriteIds_);
    }
}

std::vector<DriverInfo> FavoritesManager::getFavoritesDrivers(
    const std::vector<DriverInfo>& allDrivers) const
{
    std::vector<DriverInfo> favs;
    std::copy_if(allDrivers.begin(), allDrivers.end(), std::back_inserter(favs),
        [this](const DriverInfo& d) { return favoriteIds_.contains(d.id); });
    return favs;
}
