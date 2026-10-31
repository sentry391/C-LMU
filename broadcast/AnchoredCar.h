#pragma once
#include "data/types.h"
#include <vector>

class AnchoredCar {
public:
    AnchoredCar();

    void setEnabled(bool e) { enabled_ = e; }
    bool isEnabled() const { return enabled_; }

    void anchorToDriver(int driverId) { anchoredDriverId_ = driverId; }
    int getDriverId() const { return anchoredDriverId_; }
    bool isAnchored() const { return enabled_ && anchoredDriverId_ >= 0; }

    void release();
    void cycleCamera();

    CameraDef getActiveCamera() const;
    void setAvailableCameras(std::vector<CameraDef> cams);

    void tick(float /*deltaTime*/) {}

private:
    bool enabled_ = false;
    int anchoredDriverId_ = -1;
    std::vector<CameraDef> availableCameras_;
    int currentCamIndex_ = 0;

    static std::vector<CameraDef> defaultOnboardCams();
};
