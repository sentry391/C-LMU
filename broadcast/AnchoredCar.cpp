#include "AnchoredCar.h"

AnchoredCar::AnchoredCar() {
    availableCameras_ = defaultOnboardCams();
}

void AnchoredCar::release() {
    anchoredDriverId_ = -1;
    currentCamIndex_ = 0;
}

void AnchoredCar::cycleCamera() {
    if (!availableCameras_.empty())
        currentCamIndex_ = (currentCamIndex_ + 1) % availableCameras_.size();
}

CameraDef AnchoredCar::getActiveCamera() const {
    if (availableCameras_.empty()) return {};
    CameraDef cam = availableCameras_[currentCamIndex_ % availableCameras_.size()];
    cam.targetDriverId = anchoredDriverId_;
    return cam;
}

void AnchoredCar::setAvailableCameras(std::vector<CameraDef> cams) {
    availableCameras_ = std::move(cams);
    if (currentCamIndex_ >= static_cast<int>(availableCameras_.size()))
        currentCamIndex_ = 0;
}

std::vector<CameraDef> AnchoredCar::defaultOnboardCams() {
    return {
        {4, "Onboard", CameraType::ONBOARD},
        {5, "Bumper",  CameraType::BUMPER},
    };
}
