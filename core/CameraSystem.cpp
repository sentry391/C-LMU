#include "CameraSystem.h"

CameraSystem::CameraSystem() = default;

void CameraSystem::setReader(IGameDataReader* reader) {
    reader_ = reader;
}

bool CameraSystem::applyCamera(const CameraDef& camera, int driverId) {
    if (current_.id == camera.id && currentDriver_ == driverId) {
        current_ = camera;
        return true;
    }
    current_ = camera;
    currentDriver_ = driverId;
    if (reader_) {
        return reader_->sendCameraCommand(camera.id, driverId);
    }
    return false;
}
