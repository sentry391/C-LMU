#pragma once
#include "data/types.h"
#include <vector>

class CameraAutopilot {
public:
    CameraAutopilot();

    void setEnabled(bool e) { enabled_ = e; }
    bool isEnabled() const { return enabled_; }

    void setSwitchInterval(float s) { switchInterval_ = (s > 1.0f ? s : 1.0f); }
    float getSwitchInterval() const { return switchInterval_; }

    void onAccidentDetected();
    void onImpactDetected() { impactHoldTimer_ = 4.0f; }
    void onFlagChanged(bool fcy) { isFullCourseYellow_ = fcy; }

    void tick(float deltaTime);
    CameraDef getActiveCamera(int targetDriverId, const DriverInfo* driver = nullptr) const;
    void advanceToNext();
    void setMinSwitchCooldown(float s) { minSwitchCooldown_ = s; }
    float getMinSwitchCooldown() const { return minSwitchCooldown_; }
    void reset();

    static const std::vector<CameraDef>& getDefaultCameras();
    static CameraDef getCameraByName(const std::string& name);
    static int cameraNameToId(const std::string& name);

private:
    bool enabled_ = true;
    float switchInterval_ = 6.0f;
    float timer_ = 0.0f;
    int currentIndex_ = 0;
    bool isFullCourseYellow_ = false;
    float accidentHoldTimer_ = 0.0f;
    float impactHoldTimer_ = 0.0f;
    float minSwitchCooldown_ = 15.0f;
    float lastSwitchTime_ = 0.0f;
    std::vector<CameraDef> sequence_;
};
