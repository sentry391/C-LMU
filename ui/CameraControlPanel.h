#pragma once
#include "data/types.h"
#include <vector>
#include <functional>

class CameraControlPanel {
public:
    void setOnFocusCamera(std::function<void(int cameraType, int trackSideGroup)> callback) {
        onFocusCamera_ = std::move(callback);
    }

    void render(
        CameraDef& activeCamera
    );

private:
    std::function<void(int, int)> onFocusCamera_;
    void renderCameraPresets(CameraDef& activeCamera);
    void renderStatusIndicator(const CameraDef& activeCamera);
    void renderBrowserButtons();
};
