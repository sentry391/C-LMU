#include "CameraAutopilot.h"
#include <algorithm>
#include <cstdlib>

static const std::vector<CameraDef> s_defaultCameras = {
    {4, "CIRCUITO",   CameraType::TV1},
    {4, "CIRCUITO",   CameraType::TV1},
    {4, "CIRCUITO",   CameraType::TV1},
    {4, "CIRCUITO",   CameraType::TV1},
    {1, "Piloto",     CameraType::ONBOARD},
};

CameraAutopilot::CameraAutopilot() {
    sequence_ = s_defaultCameras;
}

const std::vector<CameraDef>& CameraAutopilot::getDefaultCameras() {
    return s_defaultCameras;
}

void CameraAutopilot::onAccidentDetected() {
    accidentHoldTimer_ = 10.0f;
}

void CameraAutopilot::tick(float deltaTime) {
    if (!enabled_ || sequence_.empty()) return;

    if (accidentHoldTimer_ > 0.0f) {
        accidentHoldTimer_ -= deltaTime;
    }
    if (impactHoldTimer_ > 0.0f) {
        impactHoldTimer_ -= deltaTime;
    }

    timer_ += deltaTime;
    lastSwitchTime_ += deltaTime;

    if (timer_ >= switchInterval_ && lastSwitchTime_ >= minSwitchCooldown_) {
        timer_ = 0.0f;
        lastSwitchTime_ = 0.0f;
        advanceToNext();
    }
}

CameraDef CameraAutopilot::getActiveCamera(int targetDriverId, const DriverInfo* driver) const {
    if (sequence_.empty()) return {};

    // Impact detected -> Piloto (like C# version)
    if (impactHoldTimer_ > 0.0f) {
        return {1, "Piloto", CameraType::ONBOARD, targetDriverId};
    }

    // Accident hold -> SWINGMAN overview
    if (accidentHoldTimer_ > 5.0f) {
        return {3, "SWINGMAN", CameraType::SWINGMAN, targetDriverId};
    }

    // FCY -> CIRCUITO trackside
    if (isFullCourseYellow_) {
        return {4, "CIRCUITO", CameraType::TV1, targetDriverId};
    }

    // Pit -> CIRCUITO (like C# version)
    if (driver && driver->isPitting) {
        return {4, "CIRCUITO", CameraType::TV1, targetDriverId};
    }

    // Sequential cycling via currentIndex_
    if (driver) {
        CameraDef cam = sequence_[currentIndex_ % sequence_.size()];
        cam.targetDriverId = targetDriverId;
        return cam;
    }

    // Fallback
    CameraDef cam = sequence_[0];
    cam.targetDriverId = targetDriverId;
    return cam;
}

void CameraAutopilot::advanceToNext() {
    if (sequence_.empty()) return;
    currentIndex_ = (currentIndex_ + 1) % static_cast<int>(sequence_.size());
}

void CameraAutopilot::reset() {
    currentIndex_ = 0;
    timer_ = 0.0f;
    isFullCourseYellow_ = false;
    accidentHoldTimer_ = 0.0f;
    impactHoldTimer_ = 0.0f;
    // Match the constructor default so a reset never doubles the initial
    // switch cooldown (-minSwitchCooldown_ here made the first switch wait 2x).
    lastSwitchTime_ = 0.0f;
}

CameraDef CameraAutopilot::getCameraByName(const std::string& name) {
    for (const auto& cam : s_defaultCameras) {
        if (cam.name == name) return cam;
    }
    return {};
}

int CameraAutopilot::cameraNameToId(const std::string& name) {
    std::string n;
    for (auto c : name)
        n.push_back(static_cast<char>(::toupper(static_cast<unsigned char>(c))));
    if (n == "CIRCUITO" || n == "TRACKING") return 4;
    if (n == "PILOTO" || n == "COCKPIT") return 1;
    if (n == "PARACHOQUES" || n == "BUMPER") return 2;
    if (n == "PERSECUCION" || n == "SWINGMAN") return 3;
    if (n == "PITSTOP" || n == "PITLANE") return 5;
    // Helicopter must not alias the pitlane id (L31): it maps to the aerial
    // trackside camera (id 7 in the LMU camera list), not the pit id.
    if (n == "HELICOPTERO") return 7;
    if (n == "NARIZ" || n == "NOSECAM") return 6;
    if (n == "TRASERA") return 8;
    return 4;
}
