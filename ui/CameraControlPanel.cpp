#include "CameraControlPanel.h"
#include <imgui.h>
#include <Windows.h>

void CameraControlPanel::render(CameraDef& activeCamera) {
    renderCameraPresets(activeCamera);
    ImGui::Separator();
    renderStatusIndicator(activeCamera);
    renderBrowserButtons();
}

void CameraControlPanel::renderCameraPresets(CameraDef& activeCamera) {
    ImGui::Text("Presets");
    if (ImGui::Button("Capó")) {
        if (onFocusCamera_) onFocusCamera_(1, 1);
        activeCamera = {1, "Capó", CameraType::ONBOARD};
    }
    ImGui::SameLine();
    if (ImGui::Button("Parachoques")) {
        if (onFocusCamera_) onFocusCamera_(2, 1);
        activeCamera = {2, "Parachoques", CameraType::SWINGMAN};
    }
    ImGui::SameLine();
    if (ImGui::Button("Persecución")) {
        if (onFocusCamera_) onFocusCamera_(3, 1);
        activeCamera = {3, "Persecución", CameraType::SWINGMAN};
    }
    ImGui::SameLine();
    if (ImGui::Button("Seguimiento lateral")) {
        if (onFocusCamera_) onFocusCamera_(4, 1);
        activeCamera = {4, "Seguimiento lateral", CameraType::TV1};
    }
}



void CameraControlPanel::renderStatusIndicator(const CameraDef& activeCamera) {
    ImGui::TextUnformatted("Status");
    std::string status = "Camera: " + activeCamera.name;
    ImGui::TextUnformatted(status.c_str());
}

static void openUrl(const char* url) {
    // Convert as UTF-8 (reliable for any codepage, not just ASCII) and check
    // the ShellExecuteW result, which is a HINSTANCE whose integral value > 32
    // means success (L38).
    std::wstring wurl;
    int len = MultiByteToWideChar(CP_UTF8, 0, url, -1, nullptr, 0);
    if (len > 0) {
        wurl.resize(static_cast<size_t>(len - 1));
        MultiByteToWideChar(CP_UTF8, 0, url, -1, wurl.data(), len);
    }
    HINSTANCE hr = wurl.empty() ? nullptr
        : ShellExecuteW(nullptr, L"open", wurl.c_str(), nullptr, nullptr, SW_SHOW);
    if (!wurl.empty() && reinterpret_cast<INT_PTR>(hr) <= 32) {
        std::fprintf(stderr, "[CameraControlPanel] failed to open URL: %s\n", url);
    }
}

void CameraControlPanel::renderBrowserButtons() {
    ImGui::Separator();
    ImGui::Text("Broadcast Overlay");
    if (ImGui::Button("Panel de Control")) {
        openUrl("http://localhost:6397/overlays/controlpanel.html#/control-panel");
    }
    ImGui::SameLine();
    if (ImGui::Button("Vista Overlays")) {
        openUrl("http://localhost:6397/overlays/overlays.html#/overlays");
    }
}
