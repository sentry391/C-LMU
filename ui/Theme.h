#pragma once
#include <imgui.h>

namespace Theme {
    inline void apply() {
        auto& style = ImGui::GetStyle();
        style.WindowRounding = 6.0f;
        style.FrameRounding = 4.0f;
        style.PopupRounding = 4.0f;
        style.ScrollbarRounding = 4.0f;
        style.GrabRounding = 4.0f;
        style.TabRounding = 4.0f;
        style.WindowBorderSize = 1.0f;
        style.FrameBorderSize = 0.0f;
        style.PopupBorderSize = 1.0f;

        ImVec4* colors = style.Colors;
        colors[ImGuiCol_Text]               = ImVec4(0.95f, 0.95f, 0.95f, 1.00f);
        colors[ImGuiCol_WindowBg]           = ImVec4(0.08f, 0.08f, 0.10f, 1.00f);
        colors[ImGuiCol_TitleBg]            = ImVec4(0.12f, 0.12f, 0.14f, 1.00f);
        colors[ImGuiCol_TitleBgActive]      = ImVec4(0.16f, 0.16f, 0.20f, 1.00f);
        colors[ImGuiCol_MenuBarBg]          = ImVec4(0.10f, 0.10f, 0.12f, 1.00f);
        colors[ImGuiCol_Header]             = ImVec4(0.20f, 0.20f, 0.30f, 1.00f);
        colors[ImGuiCol_HeaderHovered]      = ImVec4(0.30f, 0.30f, 0.40f, 1.00f);
        colors[ImGuiCol_Button]             = ImVec4(0.20f, 0.20f, 0.28f, 1.00f);
        colors[ImGuiCol_ButtonHovered]      = ImVec4(0.30f, 0.30f, 0.40f, 1.00f);
        colors[ImGuiCol_Tab]                = ImVec4(0.12f, 0.12f, 0.16f, 1.00f);
        colors[ImGuiCol_TabHovered]         = ImVec4(0.22f, 0.22f, 0.30f, 1.00f);
        colors[ImGuiCol_TabActive]          = ImVec4(0.28f, 0.28f, 0.38f, 1.00f);
        colors[ImGuiCol_TabUnfocusedActive] = ImVec4(0.16f, 0.16f, 0.22f, 1.00f);
        colors[ImGuiCol_ScrollbarBg]        = ImVec4(0.06f, 0.06f, 0.08f, 1.00f);
        colors[ImGuiCol_Border]             = ImVec4(0.25f, 0.25f, 0.30f, 1.00f);
    }

    inline ImU32 colorForStatus(DriverStatus status) {
        switch (status) {
            case DriverStatus::RUNNING: return IM_COL32(80, 200, 80, 255);
            case DriverStatus::PIT:     return IM_COL32(240, 200, 40, 255);
            case DriverStatus::DNF:     return IM_COL32(220, 50, 50, 255);
            case DriverStatus::DSQ:     return IM_COL32(120, 120, 120, 255);
            default:                    return IM_COL32(200, 200, 200, 255);
        }
    }

    inline ImU32 colorForCategory(Category cat) {
        switch (cat) {
            case Category::HYPERCAR: return IM_COL32(255, 180, 0, 255);
            case Category::LMP2:     return IM_COL32(0, 180, 255, 255);
            case Category::LMP3:     return IM_COL32(100, 200, 255, 255);
            case Category::LMGT3:    return IM_COL32(0, 220, 100, 255);
            case Category::IC:       return IM_COL32(168, 176, 186, 255);
            case Category::LMGTE:    return IM_COL32(200, 100, 255, 255);
            default:                 return IM_COL32(200, 200, 200, 255);
        }
    }

    inline const char* categoryName(Category cat) {
        switch (cat) {
            case Category::HYPERCAR: return "Hypercar";
            case Category::LMP2:     return "LMP2";
            case Category::LMP3:     return "LMP3";
            case Category::LMGT3:    return "LMGT3";
            case Category::IC:       return "IC";
            case Category::LMGTE:    return "LMGTE";
            default:                 return "Unknown";
        }
    }
}
