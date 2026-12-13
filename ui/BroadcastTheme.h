#pragma once
#include "data/types.h"
#include <imgui.h>
#include <algorithm>

// Original C-LMU broadcast palette inspired by endurance TV graphics.
// No WEC assets, logos, or changes to the control-panel theme.
namespace BroadcastTheme {
inline const ImVec4 panel(0.035f,0.055f,0.09f,1);
inline const ImVec4 header(0.09f,0.14f,0.23f,1);
inline const ImVec4 accent(0.30f,0.85f,0.85f,1);
inline const ImVec4 muted(0.70f,0.76f,0.84f,1);
inline const ImVec4 white(0.96f,0.98f,1,1);
inline const ImVec4 live(0.68f,0.10f,0.17f,1);
inline const ImVec4 replay(0.13f,0.31f,0.65f,1);
inline const ImVec4 neutral(0.27f,0.32f,0.40f,1);
inline const ImVec4 yellow(1,0.78f,0.23f,1);
inline const ImVec4 green(0.38f,0.91f,0.61f,1);
inline ImVec4 category(Category cat) {
    switch (cat) {
        case Category::HYPERCAR: return ImVec4(0.68f,0.10f,0.17f,1);
        case Category::LMP2: return ImVec4(0.13f,0.35f,0.68f,1);
        case Category::LMP3: return ImVec4(0.39f,0.28f,0.65f,1);
        case Category::LMGT3: return ImVec4(0.07f,0.45f,0.26f,1);
        case Category::IC: return ImVec4(0.35f,0.38f,0.43f,1);
        case Category::LMGTE: return ImVec4(0.56f,0.30f,0.08f,1);
        default: return header;
    }
}
inline void band(const char* label, ImVec4 color, bool centered = false) {
    const auto pos = ImGui::GetCursorScreenPos();
    const float w = (std::max)(1.0f, ImGui::GetContentRegionAvail().x);
    const float h = ImGui::GetTextLineHeight() + 8;
    auto* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pos, ImVec2(pos.x+w,pos.y+h), ImGui::GetColorU32(color), 2);
    const auto ts = ImGui::CalcTextSize(label);
    dl->PushClipRect(pos, ImVec2(pos.x+w,pos.y+h), true);
    dl->AddText(ImVec2(pos.x+(centered?(std::max)(4.0f,(w-ts.x)*0.5f):8.0f),
                      pos.y+(h-ts.y)*0.5f), ImGui::GetColorU32(white), label);
    dl->PopClipRect();
    ImGui::Dummy(ImVec2(w,h));
}
// Draw clipped single-line text without breaking UTF-8 sequences or allowing
// a long driver/team name to enlarge the table column.
inline void singleLine(const std::string& value, ImVec4 color = white) {
    const auto pos=ImGui::GetCursorScreenPos();
    const float w=(std::max)(1.0f,ImGui::GetContentRegionAvail().x);
    const float h=ImGui::GetTextLineHeight();
    auto* dl=ImGui::GetWindowDrawList();
    const bool clipped=ImGui::CalcTextSize(value.c_str()).x>w;
    const float dots=clipped?ImGui::CalcTextSize("...").x:0.0f;
    dl->PushClipRect(pos,ImVec2(pos.x+(std::max)(0.0f,w-dots),pos.y+h),true);
    dl->AddText(pos,ImGui::GetColorU32(color),value.c_str());
    dl->PopClipRect();
    if (clipped && w>=dots) dl->AddText(ImVec2(pos.x+w-dots,pos.y),ImGui::GetColorU32(color),"...");
    ImGui::Dummy(ImVec2(w,h));
}
inline void metric(const char* label, const std::string& value) {
    ImGui::TextColored(muted,"%s",label);
    ImGui::TextColored(white,"%s",value.c_str());
}
}
