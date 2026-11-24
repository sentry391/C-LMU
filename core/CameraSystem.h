#pragma once
#include "data/types.h"
#include "GameDataReader.h"

class CameraSystem {
public:
    CameraSystem();

    void setReader(IGameDataReader* reader);
    bool applyCamera(const CameraDef& camera, int driverId, bool force = false);
    void invalidateSelection() { currentDriver_ = -1; }

    CameraDef getCurrent() const { return current_; }
    int getCurrentDriverId() const { return currentDriver_; }

private:
    IGameDataReader* reader_ = nullptr;
    CameraDef current_;
    int currentDriver_ = -1;
};
