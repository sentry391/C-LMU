#include "CameraSystem.h"

CameraSystem::CameraSystem() = default;

void CameraSystem::setReader(IGameDataReader* reader) {
    reader_ = reader;
    // A new connection has no confirmed camera selection.
    currentDriver_ = -1;
}

bool CameraSystem::applyCamera(const CameraDef& camera, int driverId, bool force) {
    if (!force && reader_ && currentDriver_ >= 0 && current_.id == camera.id && currentDriver_ == driverId) {
        current_ = camera;
        return true;
    }
    if (!reader_ || !reader_->sendCameraCommand(camera.id, driverId)) {
        // A partially failed command may have changed focus: invalidate the cache.
        currentDriver_ = -1;
        return false;
    }
    current_ = camera;
    currentDriver_ = driverId;
    return true;
}
