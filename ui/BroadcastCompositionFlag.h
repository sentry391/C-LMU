#pragma once
#include <imgui.h>
// C-LMU extension for the pinned docking backend. Reserved bit above
// the last upstream flag in this bundled version (IsFocused, bit 13).
// Only explicitly opted-in detached broadcast viewports use it.
inline constexpr ImGuiViewportFlags CLMU_ViewportFlags_AlphaComposition = 1 << 14;
