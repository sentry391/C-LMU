#pragma once
#include "GameDataReader.h"
#include "ConfigManager.h"
#include <memory>

class ReaderFactory {
public:
    static std::unique_ptr<IGameDataReader> create(const AppConfig& config);
};