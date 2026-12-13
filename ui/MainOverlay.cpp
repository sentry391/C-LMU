#include "MainOverlay.h"
#include "BroadcastOverlayModel.h"
#include "BroadcastTheme.h"
#include "BroadcastCompositionFlag.h"
#include "imgui_impl_dx11.h"
#include "core/Standings.h"
#include "core/ConfigManager.h"
#include "core/CameraSystem.h"
#include "broadcast/DriverListManager.h"
#include "broadcast/IncidentTracker.h"
#include "broadcast/DriverAutopilot.h"
#include "broadcast/ClassFocusTracker.h"
#include "broadcast/CameraAutopilot.h"
#include "broadcast/AnchoredCar.h"
#include "broadcast/FavoritesManager.h"
#include "broadcast/ActionCluster.h"
#include "broadcast/BattleTracker.h"
#include "broadcast/OvertakePredictor.h"
#include "broadcast/ReplayManager.h"
#include "CameraControlPanel.h"
#include "Theme.h"
#include <imgui.h>
#include <algorithm>
#include <iterator>
#include <cmath>
#include <sstream>


MainOverlay::MainOverlay(ConfigManager* config,
                          DriverListManager* driverList,
                          IncidentTracker* incidents,
                          DriverAutopilot* driverAutopilot,
                          CameraAutopilot* cameraAutopilot,
                          AnchoredCar* anchoredCar,
                          FavoritesManager* favorites,
                          CameraControlPanel* camPanel,
                           CameraSystem* camSystem,
                           ReplayManager* replayManager)
    : config_(config), driverList_(driverList), incidents_(incidents),
      driverAutopilot_(driverAutopilot), cameraAutopilot_(cameraAutopilot),
      anchoredCar_(anchoredCar), favorites_(favorites),
      camPanel_(camPanel), camSystem_(camSystem),
      replayManager_(replayManager) {
}

void MainOverlay::render(bool& showDrivers, bool& showIncidents,
                          bool& showCamera, bool& showAutopilot,
                          bool& showReplay,
                          int& highlightedDriverId, int& targetDriverId,
                          float /*deltaTime*/,
                          const GameState* gameState,
                          bool broadcastSnapshotEligible)
{
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    float menuBarH = ImGui::GetFrameHeight();
    ImVec2 dockPos = ImVec2(vp->Pos.x, vp->Pos.y + menuBarH);
    ImVec2 dockSize = ImVec2(vp->Size.x, vp->Size.y - menuBarH);
    ImGui::SetNextWindowPos(dockPos);
    ImGui::SetNextWindowSize(dockSize);
    ImGui::SetNextWindowViewport(vp->ID);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDocking |
                             ImGuiWindowFlags_NoTitleBar |
                             ImGuiWindowFlags_NoCollapse |
                             ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoBringToFrontOnFocus |
                             ImGuiWindowFlags_NoNavFocus;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::Begin("DockSpace", nullptr, flags);
    ImGui::PopStyleVar(2);

    ImGuiID dockspace_id = ImGui::GetID("MainDockSpace");
    ImGui::DockSpace(dockspace_id, ImVec2(0.0f, 0.0f));

    if (gameState) {
        updateCachedSession(*gameState);
    }

    if (showDrivers) {
        ImGui::Begin("Drivers", &showDrivers);
        renderDriversWindow(highlightedDriverId, gameState);
        ImGui::End();
    }

    if (showIncidents) {
        ImGui::Begin("Incidents", &showIncidents);
        renderIncidentsWindow();
        ImGui::End();
    }

    if (showCamera) {
        ImGui::Begin("Camera Control", &showCamera);
        renderCameraWindow(targetDriverId);
        ImGui::End();
    }

    if (showAutopilot) {
        ImGui::Begin("Autopilot", &showAutopilot);
        renderAutopilotWindow();
        ImGui::End();
    }

    if (showReplay) {
        ImGui::Begin("Replay", &showReplay);
        renderReplayWindow();
        ImGui::End();
    }

    ImGui::End();
    if (!broadcastSnapshotEligible) resetBroadcastData();
    renderBroadcastOverlays(targetDriverId, broadcastSnapshotEligible ? gameState : nullptr);
}

void MainOverlay::renderDriversWindow(int& highlightedDriverId, const GameState* gameState) {
    auto all = driverList_->getAll();
    if (all.empty()) {
        ImGui::TextColored(ImVec4(0.5f, 0.5f, 0.5f, 1.0f),
                           "No drivers data. Connect to game...");
        return;
    }

    // Session header bar
    renderSessionHeader(gameState);

    ImGui::Separator();

    // Category filter tabs
    const char* catTabs[] = { "All Classes", "Hypercar", "LMP2", "LMP3", "LMGT3", "GTE", "Unknown", "IC" };
    int catCount = static_cast<int>(IM_ARRAYSIZE(catTabs)) - 1;
    ImGui::PushStyleColor(ImGuiCol_Tab, ImVec4(0.12f, 0.12f, 0.16f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_TabActive, ImVec4(0.25f, 0.25f, 0.35f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_TabHovered, ImVec4(0.30f, 0.30f, 0.42f, 1.0f));
    if (ImGui::BeginTabBar("##driverCatFilter")) {
        ImGui::TabItemButton("##timing", ImGuiTabItemFlags_Leading | ImGuiTabItemFlags_NoTooltip);
        for (int i = -1; i < catCount; ++i) {
            if (i == static_cast<int>(Category::UNKNOWN)) continue;
            bool selected = (timingCategoryFilter_ == i);
            const char* label = catTabs[i + 1];
            if (i == -1) label = catTabs[0];

            ImU32 catColor = (i >= 0) ? Theme::colorForCategory(static_cast<Category>(i)) : IM_COL32(200, 200, 200, 255);
            ImGui::PushStyleColor(ImGuiCol_Text, catColor);
            if (selected) {
                ImGui::PushStyleColor(ImGuiCol_Tab, ImVec4(0.28f, 0.28f, 0.38f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
            }
            if (ImGui::TabItemButton(label, ImGuiTabItemFlags_Trailing | ImGuiTabItemFlags_NoTooltip)) {
                timingCategoryFilter_ = i;
            }
            ImGui::PopStyleColor(selected ? 3 : 1);
            if (i < catCount - 1) ImGui::SameLine();
        }
        ImGui::EndTabBar();
    }
    ImGui::PopStyleColor(3);

    ImGui::Separator();

    // Get filtered drivers
    std::vector<DriverInfo> display;
    if (timingCategoryFilter_ < 0) {
        display = std::move(all); // avoid a second full copy of the driver list (L36)
    } else {
        display = driverList_->getByCategory(static_cast<Category>(timingCategoryFilter_));
    }

    renderTimingGrid(display, highlightedDriverId);
}

void MainOverlay::updateCachedSession(const GameState& state) {
    cachedSession_.trackName = state.trackName;
    cachedSession_.session = state.session;
    cachedSession_.sessionTimeRemaining = state.sessionTimeRemaining;
    cachedSession_.gamePhase = state.gamePhase;
    cachedSession_.isYellowFlag = state.isYellowFlag;
    cachedSession_.isFullCourseYellow = state.isFullCourseYellow;
    cachedSession_.isSafetyCar = state.isSafetyCar;
    cachedSession_.weather = state.weather;
    cachedSession_.ambientTemp = state.ambientTemp;
    cachedSession_.trackTemp = state.trackTemp;
    cachedSession_.hasData = true;
}

void MainOverlay::renderSessionHeader(const GameState* gameState) {
    auto all = driverList_->getAll();
    if (all.empty()) return;

    // Use cached session when gameState is null
    auto getGP = [&](int def) { return gameState ? gameState->gamePhase : cachedSession_.gamePhase; };
    auto getYF = [&](bool def) { return gameState ? gameState->isYellowFlag : cachedSession_.isYellowFlag; };
    auto getFCY = [&]() { return gameState ? gameState->isFullCourseYellow : cachedSession_.isFullCourseYellow; };
    auto getSC = [&]() { return gameState ? gameState->isSafetyCar : cachedSession_.isSafetyCar; };
    auto getTime = [&](float def) { return gameState ? gameState->sessionTimeRemaining : cachedSession_.sessionTimeRemaining; };
    auto getTrack = [&]() -> const std::string& { return gameState ? gameState->trackName : cachedSession_.trackName; };
    auto getSession = [&]() -> const std::string& { return gameState ? gameState->session : cachedSession_.session; };

    // Determine flag color and label
    const char* flagLabel = "LIVE";
    ImVec4 flagColor = ImVec4(0.3f, 0.8f, 0.3f, 1.0f); // green

    if (getGP(0) == 11) {
        flagLabel = "CHECKERED";
        flagColor = ImVec4(1.0f, 1.0f, 1.0f, 1.0f);
    } else if (getFCY() || getSC()) {
        flagLabel = getSC() ? "SAFETY CAR" : "FULL COURSE YELLOW";
        flagColor = ImVec4(1.0f, 0.8f, 0.0f, 1.0f);
    } else if (getYF(false)) {
        flagLabel = "YELLOW";
        flagColor = ImVec4(1.0f, 0.8f, 0.0f, 1.0f);
    } else if (getGP(0) == 0) {
        flagLabel = "COUNTDOWN";
        flagColor = ImVec4(1.0f, 0.3f, 0.3f, 1.0f);
    }

    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.10f, 0.10f, 0.14f, 1.0f));
    ImGui::BeginChild("##sessionHeader", ImVec2(0, 36), false);
    ImGui::SetCursorPosY(8);

    // Track name / session (use cache as fallback)
    const auto& trackName = getTrack();
    const auto& session = getSession();
    if (cachedSession_.hasData) {
        ImGui::TextColored(ImVec4(0.8f, 0.8f, 0.9f, 1.0f), "%s - %s",
            trackName.c_str(), session.c_str());
    } else {
        ImGui::TextColored(ImVec4(0.8f, 0.8f, 0.9f, 1.0f), "LIVE TIMING");
    }

    ImGui::SameLine();

    // Flag indicator
    ImGui::TextColored(flagColor, "  [%s]  ", flagLabel);

    // Session timer
    float timer = getTime(0.0f);
    if (timer > 0.0f) {
        int totalSec = static_cast<int>(timer);
        int mins = totalSec / 60;
        int secs = totalSec % 60;
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.6f, 0.6f, 0.8f, 1.0f), "%02d:%02d", mins, secs);
    }

    ImGui::SameLine();

    int total = static_cast<int>(all.size());
    int running = 0, pits = 0, dnf = 0;
    for (const auto& d : all) {
        if (d.status == DriverStatus::RUNNING) running++;
        else if (d.status == DriverStatus::PIT) pits++;
        else if (d.status == DriverStatus::DNF || d.status == DriverStatus::DSQ) dnf++;
    }

    ImGui::SameLine(ImGui::GetWindowWidth() - 460);
    if (!cachedSession_.weather.empty())
        ImGui::TextColored(ImVec4(0.5f, 0.7f, 0.9f, 1.0f), "%s", cachedSession_.weather.c_str());
    if (cachedSession_.ambientTemp > 0) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.5f, 0.7f, 0.9f, 1.0f), "A:%.0f\xC2\xB0" "C T:%.0f\xC2\xB0" "C",
            cachedSession_.ambientTemp, cachedSession_.trackTemp);
    }
    ImGui::SameLine();
    ImGui::TextColored(ImVec4(0.5f, 0.8f, 0.5f, 1.0f), "%d on track", running);
    ImGui::SameLine();
    ImGui::TextColored(ImVec4(0.9f, 0.7f, 0.2f, 1.0f), "%d pits", pits);
    ImGui::SameLine();
    if (dnf > 0)
        ImGui::TextColored(ImVec4(0.9f, 0.3f, 0.3f, 1.0f), "%d out", dnf);

    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void MainOverlay::renderTimingGrid(std::vector<DriverInfo>& drivers, int& highlightedDriverId) {
    const float T = ImGui::CalcTextSize("A").x;

    ImGuiTableFlags flags = ImGuiTableFlags_Resizable |
                            ImGuiTableFlags_BordersOuter |
                            ImGuiTableFlags_BordersV |
                            ImGuiTableFlags_RowBg |
                            ImGuiTableFlags_ScrollY |
                            ImGuiTableFlags_Sortable;

    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.22f, 0.22f, 0.32f, 1.0f));

    const auto any = [&](auto predicate) {
        return std::any_of(drivers.begin(), drivers.end(), predicate);
    };
    const bool showFuel = any([](const DriverInfo& d) { return d.hasFuelPercent || d.fuelPercent > 0; });
    const bool showVE = any([](const DriverInfo& d) { return d.virtualEnergyPercent.has_value(); });
    const bool showSpeed = any([](const DriverInfo& d) { return d.hasSpeed || d.speed > 0; });
    const bool showPits = any([](const DriverInfo& d) { return d.hasPitStops || d.pitStops > 0; });
    const bool showCar = any([](const DriverInfo& d) { return !d.carName.empty() || !d.team.empty(); });
    const bool showNumber = any([](const DriverInfo& d) { return !d.carNumber.empty(); });
    const int layout = (showFuel ? 1 : 0) | (showVE ? 2 : 0) |
        (showSpeed ? 4 : 0) | (showPits ? 8 : 0) | (showCar ? 16 : 0) | (showNumber ? 32 : 0);
    const std::string tableId = "##timingGridV3_" + std::to_string(layout);
    const int columns = 11 + showCar + showPits + showSpeed + showFuel + showVE;
    if (ImGui::BeginTable(tableId.c_str(), columns, flags, ImVec2(0, 0))) {
        // Column setup
        ImGui::TableSetupColumn("Pos",  ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_DefaultSort, T * 4, static_cast<ImGuiID>(standings::Column::Position));
        ImGui::TableSetupColumn("Cls",  ImGuiTableColumnFlags_WidthFixed, T * 8, static_cast<ImGuiID>(standings::Column::Class));
        ImGui::TableSetupColumn(showNumber ? "#" : "ID", ImGuiTableColumnFlags_WidthFixed, T * 5, static_cast<ImGuiID>(standings::Column::Number));
        ImGui::TableSetupColumn("T",    ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoSort, T * 3);
        ImGui::TableSetupColumn("A",    ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoSort, T * 3);
        ImGui::TableSetupColumn("Driver", ImGuiTableColumnFlags_WidthStretch, 0.0f, static_cast<ImGuiID>(standings::Column::Driver));
        if (showCar) ImGui::TableSetupColumn("Car", ImGuiTableColumnFlags_WidthStretch, 0.0f, static_cast<ImGuiID>(standings::Column::Car));
        ImGui::TableSetupColumn("Best",   ImGuiTableColumnFlags_WidthFixed, T * 9, static_cast<ImGuiID>(standings::Column::Best));
        ImGui::TableSetupColumn("Last",   ImGuiTableColumnFlags_WidthFixed, T * 9, static_cast<ImGuiID>(standings::Column::Last));
        ImGui::TableSetupColumn("Gap",    ImGuiTableColumnFlags_WidthFixed, T * 8, static_cast<ImGuiID>(standings::Column::Gap));
        ImGui::TableSetupColumn("Int",    ImGuiTableColumnFlags_WidthFixed, T * 8, static_cast<ImGuiID>(standings::Column::Interval));
        ImGui::TableSetupColumn("Laps",   ImGuiTableColumnFlags_WidthFixed, T * 5, static_cast<ImGuiID>(standings::Column::Laps));
        if (showPits) ImGui::TableSetupColumn("Pits", ImGuiTableColumnFlags_WidthFixed, T * 5, static_cast<ImGuiID>(standings::Column::Pits));
        if (showSpeed) ImGui::TableSetupColumn("Spd", ImGuiTableColumnFlags_WidthFixed, T * 6, static_cast<ImGuiID>(standings::Column::Speed));
        if (showFuel) ImGui::TableSetupColumn("Fuel", ImGuiTableColumnFlags_WidthFixed, T * 6, static_cast<ImGuiID>(standings::Column::Fuel));
        if (showVE) ImGui::TableSetupColumn("VE", ImGuiTableColumnFlags_WidthFixed, T * 6, static_cast<ImGuiID>(standings::Column::Energy));
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableHeadersRow();

        auto sortColumn = standings::Column::Position;
        bool ascending = true;
        if (auto* specs = ImGui::TableGetSortSpecs(); specs && specs->SpecsCount > 0) {
            sortColumn = static_cast<standings::Column>(specs->Specs[0].ColumnUserID);
            ascending = specs->Specs[0].SortDirection != ImGuiSortDirection_Descending;
            specs->SpecsDirty = false;
        }
        standings::sort(drivers, sortColumn, ascending, showNumber);

        for (int idx = 0; idx < static_cast<int>(drivers.size()); ++idx) {
            const auto& d = drivers[idx];
            ImGui::TableNextRow();

            bool inBattle = (d.gapNext > 0 && d.gapNext < 1.0f &&
                d.lapsBehindNext.value_or(0) == 0 && d.status == DriverStatus::RUNNING);
            bool isHighlighted = (d.id == highlightedDriverId);
            bool isPreferred = driverAutopilot_ && driverAutopilot_->isPreferredCar(d.id);
            bool isAnchored = (anchoredCar_ && d.id == anchoredCar_->getDriverId());

            ImGui::TableNextColumn();

            // Row highlight via selectable in first column only
            ImGui::PushID(d.id);
            if (ImGui::Selectable("##row", isHighlighted, ImGuiSelectableFlags_AllowDoubleClick)) {
                highlightedDriverId = d.id;
                if (ImGui::IsMouseDoubleClicked(0) && onFocusDriver_) {
                    onFocusDriver_(d.id);
                }
            }
            ImGui::PopID();

            if (isHighlighted) {
                ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1,
                    IM_COL32(60, 80, 140, 80));
            } else if (inBattle) {
                ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1,
                    IM_COL32(120, 80, 20, 60));
            }

            ImGui::SameLine();

            // Position
            ImGui::Text("%d", d.position);

            ImGui::TableNextColumn();
            // Car class (Hyp, LMP2, GT3, GTE)
            const char* clsLabel = "?";
            switch (d.category) {
                case Category::HYPERCAR: clsLabel = "Hyp"; break;
                case Category::LMP2:     clsLabel = "LMP2"; break;
                case Category::LMP3:     clsLabel = "LMP3"; break;
                case Category::LMGT3:    clsLabel = "GT3"; break;
                case Category::LMGTE:    clsLabel = "GTE"; break;
                case Category::IC:       clsLabel = "IC"; break;
            }
            if (d.positionClass > 0)
                ImGui::TextColored(catColorVec(d.category), "%s P%d", clsLabel, d.positionClass);
            else ImGui::TextColored(catColorVec(d.category), "%s", clsLabel);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Category and position within category");

            ImGui::TableNextColumn();
            // Dorsal is distinct from the internal camera/driver slot.
            const std::string number = showNumber ?
                (d.carNumber.empty() ? "N/A" : d.carNumber) : std::to_string(d.id);
            if (d.isFavorite)
                ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.0f, 1.0f), "%s", number.c_str());
            else
                ImGui::TextUnformatted(number.c_str());
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Driver slot ID: %d", d.id);

            ImGui::TableNextColumn();
            // Target checkbox (T) — multi-select preferred cars for autopilot
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, 0));
            ImGui::PushID(d.id);
            ImGui::PushID("t");
            bool prefChecked = isPreferred;
            if (ImGui::Checkbox("##t", &prefChecked)) {
                if (driverAutopilot_) {
                    if (prefChecked) driverAutopilot_->addPreferredCar(d.id);
                    else driverAutopilot_->removePreferredCar(d.id);
                }
            }
            ImGui::PopID();
            ImGui::PopID();
            ImGui::PopStyleVar();

            ImGui::TableNextColumn();
            // Anchor checkbox (A)
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, 0));
            ImGui::PushID(d.id);
            ImGui::PushID("a");
            bool anchorChecked = isAnchored;
            if (ImGui::Checkbox("##a", &anchorChecked)) {
                if (onSetAnchored_) onSetAnchored_(anchorChecked ? d.id : -1);
            }
            ImGui::PopID();
            ImGui::PopID();
            ImGui::PopStyleVar();

            ImGui::TableNextColumn();
            // Driver name (also clickable for row highlight)
            ImGui::PushID(d.id);
            ImGui::PushID("name");
            if (ImGui::Selectable("##name", isHighlighted, ImGuiSelectableFlags_AllowDoubleClick)) {
                highlightedDriverId = d.id;
                if (ImGui::IsMouseDoubleClicked(0) && onFocusDriver_) {
                    onFocusDriver_(d.id);
                }
            }
            ImGui::PopID();
            ImGui::PopID();
            ImGui::SameLine();
            ImGui::TextUnformatted(d.name.c_str());
            if (d.isPitting) {
                ImGui::SameLine(0, 4);
                ImGui::TextColored(ImVec4(1.0f, 0.2f, 0.2f, 1.0f), "[PIT]");
            }

            if (showCar) {
                ImGui::TableNextColumn();
                const auto& car = d.carName.empty() ? d.team : d.carName;
                ImGui::TextUnformatted(car.empty() ? "N/A" : car.c_str());
            }

            ImGui::TableNextColumn();
            // Best lap
            if (d.bestLapTime > 0)
                ImGui::TextColored(ImVec4(0.7f, 0.3f, 1.0f, 1.0f), "%s", formatTime(d.bestLapTime).c_str());
            else
                ImGui::TextUnformatted("--");

            ImGui::TableNextColumn();
            // Last lap
            if (d.lastLapTime > 0) {
                bool isPB = (d.lapDelta <= 0 && d.lastLapTime > 0);
                ImU32 col = isPB ? IM_COL32(80, 220, 80, 255) : IM_COL32(200, 200, 200, 255);
                ImGui::TextColored(ImVec4(((col>>16)&0xFF)/255.0f, ((col>>8)&0xFF)/255.0f, (col&0xFF)/255.0f, 1.0f),
                    "%s", formatTime(d.lastLapTime).c_str());
            } else {
                ImGui::TextUnformatted("--");
            }

            ImGui::TableNextColumn();
            // Gap to leader
            if (d.position == 1) ImGui::TextUnformatted("Leader");
            else if (d.lapsBehindLeader && *d.lapsBehindLeader > 0)
                ImGui::Text("+%dL", *d.lapsBehindLeader);
            else if (d.hasGapLeader || d.gapLeader > 0)
                ImGui::Text("+%s", d.gapLeader == 0 ? "0.000" : formatTime(d.gapLeader).c_str());
            else ImGui::TextUnformatted("N/A");
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Gap to overall leader");

            ImGui::TableNextColumn();
            // Interval to next (gap ahead)
            if (d.position == 1) ImGui::TextUnformatted("Leader");
            else if (d.lapsBehindNext && *d.lapsBehindNext > 0)
                ImGui::Text("+%dL", *d.lapsBehindNext);
            else if (d.hasGapNext || d.gapNext > 0) {
                if (d.gapNext > 0 && d.gapNext < 1.0f && d.status == DriverStatus::RUNNING)
                    ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.0f, 1.0f), "%s", formatTime(d.gapNext).c_str());
                else ImGui::Text("%s", d.gapNext == 0 ? "0.000" : formatTime(d.gapNext).c_str());
            } else ImGui::TextUnformatted("N/A");
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Interval to preceding car in overall classification");

            ImGui::TableNextColumn();
            // Laps completed
            ImGui::Text("%d", d.lapsCompleted);

            if (showPits) {
                ImGui::TableNextColumn();
                if (d.hasPitStops || d.pitStops > 0) ImGui::Text("%d", d.pitStops);
                else ImGui::TextUnformatted("N/A");
            }
            if (showSpeed) {
                ImGui::TableNextColumn();
                if (d.hasSpeed || d.speed > 0) ImGui::Text("%.0f", d.speed);
                else ImGui::TextUnformatted("N/A");
            }
            if (showFuel) {
                ImGui::TableNextColumn();
                if (d.hasFuelPercent || d.fuelPercent > 0) ImGui::Text("%.0f%%", d.fuelPercent);
                else ImGui::TextUnformatted("N/A");
            }
            if (showVE) {
                ImGui::TableNextColumn();
                if (d.virtualEnergyPercent) ImGui::Text("%.0f%%", *d.virtualEnergyPercent);
                else ImGui::TextUnformatted("N/A");
            }
        }
        ImGui::EndTable();

        // Compact live-tyre detail for the highlighted driver (broadcast view):
        // 4 cells, FL/FR/RL/RR with pressure / temperature / wear. Rendered only
        // when the SHM feed has tyre data for that car, so the grid stays small.
        for (const auto& d : drivers) {
            if (d.id != highlightedDriverId) continue;
            if (d.wheels[0].pressure <= 0.0f && d.wheels[1].pressure <= 0.0f &&
                d.wheels[2].pressure <= 0.0f && d.wheels[3].pressure <= 0.0f) break;
            ImGui::Separator();
            ImGui::TextUnformatted("Tyres");
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(0.7f, 0.7f, 0.7f, 1.0f), "%s (%s)",
                d.frontTireCompound.empty() ? "-" : d.frontTireCompound.c_str(),
                d.rearTireCompound.empty() ? "-" : d.rearTireCompound.c_str());
            if (ImGui::BeginTable("##tyreDetail", 4, ImGuiTableFlags_BordersV | ImGuiTableFlags_RowBg)) {
                const char* corners[4] = { "FL", "FR", "RL", "RR" };
                for (int i = 0; i < 4; ++i) {
                    const auto& w = d.wheels[i];
                    ImGui::TableNextColumn();
                    if (w.pressure <= 0.0f) {
                        ImGui::TextColored(ImVec4(0.5f, 0.5f, 0.5f, 1.0f), "%s\n-", corners[i]);
                        continue;
                    }
                    float degC = (w.temperature[1] > 0.0f) ? (w.temperature[1] - 273.15f) : 0.0f;
                    ImGui::TextColored(ImVec4(0.9f, 0.7f, 0.2f, 1.0f), "%s", corners[i]);
                    ImGui::Text("%.1f kPa", w.pressure);
                    ImGui::Text("%.1f\xC2\xB0" "C", degC);
                    ImGui::Text("wear %d%%", static_cast<int>(w.wear * 100.0f));
                }
                ImGui::EndTable();
            }
            break;
        }
    }
    ImGui::PopStyleColor();
}

void MainOverlay::renderIncidentsWindow() {
    // Clear + session change detection
    if (ImGui::Button("Clear")) {
        incidents_->clearAll();
    }
    ImGui::SameLine();
    if (cachedSession_.hasData && cachedSession_.session != lastSession_) {
        incidents_->clearAll();
        lastSession_ = cachedSession_.session;
    }

    // Severity filter (broadcast model: only ACCIDENT is surfaced, with four
    // severities LEVE/MEDIO/FUERTE/MUY_FUERTE).
    ImGui::TextUnformatted("Severity");
    ImGui::SameLine();
    bool l = (incidentSeverityMask_ & 1) != 0;
    bool m = (incidentSeverityMask_ & 2) != 0;
    bool s = (incidentSeverityMask_ & 4) != 0;
    bool v = (incidentSeverityMask_ & 8) != 0;
    ImGui::Checkbox("LEVE", &l);        ImGui::SameLine();
    ImGui::Checkbox("MEDIO", &m);       ImGui::SameLine();
    ImGui::Checkbox("FUERTE", &s);      ImGui::SameLine();
    ImGui::Checkbox("MUY FUERTE", &v);
    incidentSeverityMask_ = (l?1:0) | (m?2:0) | (s?4:0) | (v?8:0);

    // Status filter combo
    ImGui::SameLine(ImGui::GetWindowWidth() - 140);
    const char* filters[] = { "All", "Active", "Recent (30s)" };
    ImGui::SetNextItemWidth(130);
    if (ImGui::Combo("##incFilter", &incidentFilter_, filters, IM_ARRAYSIZE(filters))) {
        // update filter
    }

    ImGui::Separator();

    // Get filtered incidents
    std::vector<Incident> toShow;
    switch (incidentFilter_) {
        case 1: toShow = incidents_->getActive(); break;
        case 2: toShow = incidents_->getRecent(30.0f); break;
        default: toShow = incidents_->getAll(); break;
    }

    // The pipeline only surfaces ACCIDENT; drop anything else (legacy events
    // still stored by the tracker) and apply the severity mask.
    toShow.erase(std::remove_if(toShow.begin(), toShow.end(),
        [mask = incidentSeverityMask_](const Incident& i) {
            if (i.type != IncidentType::ACCIDENT) return true;
            int bit = 1 << static_cast<int>(i.severity);
            return (mask & bit) == 0;
        }), toShow.end());

    if (toShow.empty()) {
        ImGui::TextColored(ImVec4(0.5f, 0.5f, 0.5f, 1.0f), "No incidents match filter");
        return;
    }

    // Reverse so newest is at top
    std::reverse(toShow.begin(), toShow.end());
    renderIncidentTable(toShow);
}

void MainOverlay::renderIncidentTable(const std::vector<Incident>& incidents) {
    const float T = ImGui::CalcTextSize("A").x;

    ImGuiTableFlags flags = ImGuiTableFlags_Resizable |
                            ImGuiTableFlags_BordersOuter |
                            ImGuiTableFlags_BordersV |
                            ImGuiTableFlags_RowBg |
                            ImGuiTableFlags_ScrollY;

    if (ImGui::BeginTable("##incidentTable", 6, flags, ImVec2(0, 0))) {
        ImGui::TableSetupColumn("Time",   ImGuiTableColumnFlags_WidthFixed, T * 8);
        ImGui::TableSetupColumn("Type",   ImGuiTableColumnFlags_WidthFixed, T * 7);
        ImGui::TableSetupColumn("#",      ImGuiTableColumnFlags_WidthFixed, T * 4);
        ImGui::TableSetupColumn("Driver", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Description", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthFixed, T * 5);
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableHeadersRow();

        for (const auto& inc : incidents) {
            ImGui::PushID(inc.id);
            ImGui::TableNextRow();

            // Row background by type
            ImU32 typeColor = (inc.type == IncidentType::ACCIDENT)
                ? colorForSeverity(inc.severity) : colorForIncidentType(inc.type);
            ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1,
                IM_COL32(typeColor&0xFF, (typeColor>>8)&0xFF, (typeColor>>16)&0xFF, 25));

            ImGui::TableNextColumn();
            ImGui::Text("%s", formatTime(inc.gameTime).c_str());

            ImGui::TableNextColumn();
            std::string typeName = (inc.type == IncidentType::ACCIDENT)
                ? std::string("Accident ") + IncidentTracker::severityName(inc.severity)
                : IncidentTracker::incidentTypeName(inc.type);
            ImGui::TextColored(ImVec4((typeColor&0xFF)/255.0f, ((typeColor>>8)&0xFF)/255.0f,
                                      ((typeColor>>16)&0xFF)/255.0f, 1.0f),
                               "%s", typeName.c_str());

            ImGui::TableNextColumn();
            if (inc.driverId > 0) {
                std::string ids = std::to_string(inc.driverId);
                for (int otherId : inc.involvedDrivers) {
                    ids += "," + std::to_string(otherId);
                }
                ImGui::Text("%s", ids.c_str());
            } else {
                ImGui::TextUnformatted("-");
            }

            ImGui::TableNextColumn();
            // Driver name lookup with cache fallback
            auto name = driverList_->getNameById(inc.driverId);
            if (name) {
                std::string names = *name;
                for (int otherId : inc.involvedDrivers) {
                    auto otherName = driverList_->getNameById(otherId);
                    if (otherName) {
                        names += " + " + *otherName;
                    }
                }
                ImGui::TextUnformatted(names.c_str());
            } else if (inc.driverId > 0) {
                ImGui::Text("#%d", inc.driverId);
            } else {
                ImGui::TextUnformatted("-");
            }

            ImGui::TableNextColumn();
            ImGui::TextUnformatted(inc.description.c_str());

            ImGui::TableNextColumn();
            // Always show REPLAY button (active=green, seen=gray)
            ImVec4 btnColor = inc.active ? ImVec4(0.2f, 0.5f, 0.2f, 1.0f) : ImVec4(0.3f, 0.3f, 0.3f, 1.0f);
            ImGui::PushStyleColor(ImGuiCol_Button, btnColor);
            if (ImGui::SmallButton("REPLAY")) {
                if (onTriggerReplay_)
                    onTriggerReplay_(inc.driverId, inc.gameTime, inc.driverName);
            }
            ImGui::PopStyleColor();

            ImGui::PopID();
        }
        ImGui::EndTable();
    }
}

// -- Helper implementations --

ImU32 MainOverlay::colorForIncidentType(IncidentType type) {
    switch (type) {
        case IncidentType::ACCIDENT:   return IM_COL32(220, 60, 60, 255);
        case IncidentType::FLAG:      return IM_COL32(240, 220, 40, 255);
        case IncidentType::MULTI_CAR:  return IM_COL32(120, 60, 220, 255);
        default:                       return IM_COL32(200, 200, 200, 255);
    }
}

ImU32 MainOverlay::colorForSeverity(Severity sev) {
    switch (sev) {
        case Severity::CRITICAL: return IM_COL32(220, 40, 40, 255);  // MUY_FUERTE
        case Severity::SEVERE:   return IM_COL32(240, 120, 40, 255); // FUERTE
        case Severity::MODERATE: return IM_COL32(240, 200, 40, 255); // MEDIO
        case Severity::LIGHT:    return IM_COL32(120, 200, 120, 255);// LEVE
        default:                 return IM_COL32(200, 200, 200, 255);
    }
}

std::string MainOverlay::formatTime(float seconds) {
    if (seconds <= 0) return "--";
    bool negative = seconds < 0;
    if (negative) seconds = -seconds;
    int mins = static_cast<int>(seconds) / 60;
    int secs = static_cast<int>(seconds) % 60;
    int millis = static_cast<int>((seconds - static_cast<int>(seconds)) * 1000.0f + 0.5f);
    if (millis >= 1000) { millis -= 1000; secs++; }
    if (secs >= 60) { secs -= 60; mins++; }
    char buf[16];
    if (mins > 0)
        snprintf(buf, sizeof(buf), "%s%d:%02d.%03d", negative ? "-" : "", mins, secs, millis);
    else
        snprintf(buf, sizeof(buf), "%s%d.%03d", negative ? "-" : "", secs, millis);
    return std::string(buf);
}

ImVec4 MainOverlay::catColorVec(Category cat) const {
    ImU32 c = Theme::colorForCategory(cat);
    return ImVec4((c&0xFF)/255.0f, ((c>>8)&0xFF)/255.0f, ((c>>16)&0xFF)/255.0f, 1.0f);
}

void MainOverlay::renderCameraWindow(int& /*targetDriverId*/) {
    auto drivers = driverList_->getAll();
    CameraDef activeCam = camSystem_->getCurrent();

    camPanel_->render(activeCam);
}

void MainOverlay::renderAutopilotWindow() {
    auto& config = config_->get();

    // Driver Autopilot
    ImGui::Text("Driver Autopilot");
    ImGui::Checkbox("Enabled##da", &config.driverAutopilotEnabled);
    if (config.driverAutopilotEnabled) {
        ImGui::Indent();

        // Mode selector
        const char* modes[] = {"Balanced", "Leader Only", "Max Action", "Whole Grid", "Custom"};
        int currentMode = static_cast<int>(config.autopilotMode);
        if (ImGui::Combo("Mode", &currentMode, modes, IM_ARRAYSIZE(modes))) {
            config.autopilotMode = static_cast<AutopilotMode>(currentMode);
            driverAutopilot_->setMode(config.autopilotMode);
        }

        ImGui::Checkbox("Accident Focus", &config.accidentFocusEnabled);
        ImGui::SliderFloat("Interval (s)##da", &config.driverAutopilotInterval, 2.0f, 30.0f, "%.1f");

        if (driverAutopilot_->getCurrentDriverId() >= 0) {
            auto d = driverList_->getById(driverAutopilot_->getCurrentDriverId());
            if (d)
                ImGui::Text("Current: #%d %s", d->id, d->name.c_str());
        }

        // Custom weights
        if (config.autopilotMode == AutopilotMode::CUSTOM) {
            auto customW = driverAutopilot_->getCustomWeights();
            renderCustomWeights(customW);
            driverAutopilot_->setCustomWeights(customW);
        }

        // Class filters
        renderClassFilters();

        ImGui::Unindent();
    }

    ImGui::Separator();
    ImGui::Text("Camera Autopilot");
    ImGui::Checkbox("Enabled##ca", &config.cameraAutopilotEnabled);
    if (config.cameraAutopilotEnabled) {
        ImGui::Indent();
        ImGui::SliderFloat("Interval (s)##ca", &config.cameraAutopilotInterval, 2.0f, 30.0f, "%.1f");
        ImGui::SliderFloat("Min Cooldown (s)", &config.cameraMinSwitchCooldown, 5.0f, 30.0f, "%.1f");
        ImGui::Text("Active: %s", cameraAutopilot_->getActiveCamera(0).name.c_str());
        ImGui::Unindent();
    }


    ImGui::Separator();
    ImGui::Text("Favorites");
    ImGui::Text("%d favorite(s)", favorites_->getFavoriteCount());
    auto favs = favorites_->getAll();
    for (int id : favs) {
        auto d = driverList_->getById(id);
        if (d)
            ImGui::BulletText("#%d %s", d->id, d->name.c_str());
    }

    if (auto* cft = driverAutopilot_->getClassFocusTracker()) {
        ImGui::SeparatorText("Class Focus Adjustments");
        auto classes = cft->getEnabledClasses();
        for (const auto& cls : classes) {
            float adj = cft->getAdjustment(cls);
            ImGui::Text("  %s: %+.1f%%", cls.c_str(), adj * 100.0f);
            ImGui::SameLine();
            if (adj < -0.01f)
                ImGui::TextColored(ImVec4(0.8f, 0.3f, 0.3f, 1), "  (penalized)");
            else if (adj > 0.01f)
                ImGui::TextColored(ImVec4(0.3f, 0.8f, 0.3f, 1), "  (boosted)");
            else
                ImGui::Text("  (neutral)");
        }
    }
    ImGui::Separator();
    renderAutopilotStats();
}

void MainOverlay::renderCustomWeights(AutopilotWeights& w) {
    if (ImGui::CollapsingHeader("Custom Weights", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Indent();
        ImGui::SliderFloat("Proximity", &w.proximity, 0.0f, 2.0f, "%.2f");
        ImGui::SliderFloat("Position", &w.position, 0.0f, 2.0f, "%.2f");
        ImGui::SliderFloat("Pace", &w.pace, 0.0f, 2.0f, "%.2f");
        ImGui::SliderFloat("Battle", &w.battle, 0.0f, 2.0f, "%.2f");
        ImGui::SliderFloat("Overtake", &w.overtake, 0.0f, 2.0f, "%.2f");
        ImGui::SliderFloat("Fuel", &w.fuel, 0.0f, 2.0f, "%.2f");
        ImGui::SliderFloat("Consistency", &w.consistency, 0.0f, 2.0f, "%.2f");
        ImGui::SliderFloat("Storyline", &w.storyline, 0.0f, 2.0f, "%.2f");
        ImGui::SliderFloat("Prediction", &w.prediction, 0.0f, 2.0f, "%.2f");
        ImGui::SliderFloat("Urgency", &w.urgency, 0.0f, 2.0f, "%.2f");
        ImGui::SliderFloat("Cluster", &w.cluster, 0.0f, 2.0f, "%.2f");
        ImGui::SliderFloat("Trending", &w.trending, 0.0f, 2.0f, "%.2f");
        ImGui::SliderFloat("Volatility", &w.volatility, 0.0f, 2.0f, "%.2f");
        ImGui::SliderFloat("Closing Laps", &w.closingLaps, 0.0f, 2.0f, "%.2f");
        ImGui::Unindent();
    }
}

void MainOverlay::renderClassFilters() {
    if (ImGui::CollapsingHeader("Class Filters", ImGuiTreeNodeFlags_DefaultOpen)) {
        auto enabled = driverAutopilot_->getEnabledClasses();

        bool hc  = enabled.find(Category::HYPERCAR) != enabled.end();
        bool l2  = enabled.find(Category::LMP2) != enabled.end();
        bool l3  = enabled.find(Category::LMP3) != enabled.end();
        bool gt  = enabled.find(Category::LMGT3) != enabled.end();
        bool gte = enabled.find(Category::LMGTE) != enabled.end();
        bool ic = enabled.find(Category::IC) != enabled.end();

        auto toggle = [&](Category cat, bool& state) {
            if (state) enabled.insert(cat);
            else enabled.erase(cat);
            driverAutopilot_->setEnabledClasses(enabled);
        };

        if (ImGui::Checkbox("Hypercar", &hc))  { toggle(Category::HYPERCAR, hc);  }
        ImGui::SameLine();
        if (ImGui::Checkbox("LMP2", &l2))      { toggle(Category::LMP2, l2);      }
        ImGui::SameLine();
        if (ImGui::Checkbox("LMP3", &l3))      { toggle(Category::LMP3, l3);      }
        ImGui::SameLine();
        if (ImGui::Checkbox("LMGT3", &gt))     { toggle(Category::LMGT3, gt);     }
        ImGui::SameLine();
        if (ImGui::Checkbox("LMGTE", &gte))    { toggle(Category::LMGTE, gte);    }
        ImGui::SameLine();
        if (ImGui::Checkbox("IC", &ic)) { toggle(Category::IC, ic); }
    }
}

void MainOverlay::renderReplayWindow() {
    if (!replayManager_) return;
    auto& cfg = config_->get().replay;

    ImGui::Checkbox("Auto Replay", &cfg.autoReplayEnabled);
    ImGui::TextUnformatted("Accidents:");
    ImGui::SameLine();
    ImGui::Checkbox("LEVE",       &cfg.showAccidentLight);
    ImGui::SameLine();
    ImGui::Checkbox("MEDIO",      &cfg.showAccidentMedium);
    ImGui::SameLine();
    ImGui::Checkbox("FUERTE",     &cfg.showAccidentStrong);
    ImGui::SameLine();
    ImGui::Checkbox("MUY FUERTE", &cfg.showAccidentVeryStrong);

    ImGui::Separator();
    ImGui::Text("State: %s", replayManager_->getStateName().c_str());
    if (ImGui::CollapsingHeader("Replay Diagnostics")) {
        if (replayManager_->diagnosticsActive()) {
            if (ImGui::Button("Stop and save diagnostics")) replayManager_->stopDiagnostics();
            if (replayManager_->diagnosticsActive()) {
                if (ImGui::Button("Mark visual OK")) replayManager_->markDiagnostic(true);
                ImGui::SameLine();
                if (ImGui::Button("Mark visual problem")) replayManager_->markDiagnostic(false);
            }
        } else {
            if (ImGui::Button("Start diagnostics")) replayManager_->startDiagnostics();
        }
        ImGui::TextWrapped("%s", replayManager_->diagnosticsStatus().c_str());
        ImGui::TextWrapped("Local TSV only. No driver names or response bodies. Record before triggering replay.");
    }
    {
        float remaining = (std::max)(replayManager_->getCooldownRemaining(), 0.0f);
        float total = (std::max)(replayManager_->getCooldownSeconds(), 0.01f);
        float frac = (total > 0.0f) ? (remaining / total) : 0.0f;
        ImGui::Text("Cooldown: %.1f / %.1f", remaining, total);
        ImGui::ProgressBar(frac, ImVec2(-1, 0));
    }

    if (ImGui::CollapsingHeader("Settings", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::SliderFloat("Cooldown (s)", &cfg.cooldownSeconds, 2.0f, 30.0f, "%.1f");
        ImGui::SliderFloat("Delay (s)", &cfg.delaySeconds, 0.0f, 10.0f, "%.1f");
        ImGui::SliderFloat("Duration (s)", &cfg.durationSeconds, 3.0f, 30.0f, "%.1f");
        ImGui::SliderFloat("Offset (s)", &cfg.offsetSeconds, 0.0f, 60.0f, "%.1f");
        ImGui::SliderInt("Max Queue", &cfg.maxQueueSize, 1, 20);
        float depthMin = cfg.maxReplayDepth / 60.0f;
        if (ImGui::SliderFloat("Max Replay Depth (min)", &depthMin, 1.0f, 180.0f, "%.0f"))
            cfg.maxReplayDepth = depthMin * 60.0f;
    }

    // Queue
    if (ImGui::CollapsingHeader("Replay Queue", ImGuiTreeNodeFlags_DefaultOpen)) {
        const auto& queue = replayManager_->getQueue();
        ImGui::Text("%zu event(s) queued", queue.size());
        for (const auto& ev : queue) {
            ImGui::BulletText("#%d t=%.1f %s",
                ev.driverId, ev.gameTime, ev.driverName.c_str());
        }
    }

    // Manual trigger
    ImGui::Separator();
    ImGui::Text("Manual Replay");
    static float manualSeconds = 10.0f;
    static int manualDriverId = -1;
    ImGui::SliderFloat("Go back (s)", &manualSeconds, 1.0f, 60.0f, "%.1f");
    ImGui::InputInt("Driver ID (optional)", &manualDriverId);
    if (ImGui::Button("Trigger Replay")) {
        replayManager_->triggerManualReplay(manualSeconds, manualDriverId);
    }
    ImGui::SameLine();
    if (replayManager_->hasLastManualReplay()) {
        if (ImGui::Button("Repeat")) {
            replayManager_->repeatLastManualReplay();
        }
        ImGui::SameLine();
    }
    if (ImGui::Button("Abort")) {
        replayManager_->abortReplay();
    }
}

void MainOverlay::renderAutopilotStats() {
    if (ImGui::CollapsingHeader("Stats", ImGuiTreeNodeFlags_DefaultOpen)) {
        auto* bt = driverAutopilot_->getBattleTracker();
        auto* cd = driverAutopilot_->getClusterDetector();
        auto* op = driverAutopilot_->getOvertakePredictor();
        auto* cf = driverAutopilot_->getClassFocusTracker();

        if (bt) {
            const auto& battles = bt->getAllBattles();
            ImGui::Text("Active Battles: %zu", battles.size());
            int intense = 0;
            for (const auto& b : battles) {
                if (b.second.isIntense()) intense++;
            }
            if (intense > 0) ImGui::TextColored(ImVec4(1,0.5f,0,1), "  Intense: %d", intense);
        }

        if (op) {
            auto preds = op->getAllPredictions({});
            ImGui::Text("Overtake Preds: %zu", preds.size());
        }

        if (cd) {
            ImGui::Text("Phase: %s", driverAutopilot_->getModeName());
        }

        if (cf) {
            ImGui::Text("Mode: %s", driverAutopilot_->getModeName());
        }
    }
}


// Broadcast panels never issue camera or replay commands. Stable titles
// keep ImGui layout keys and window-capture targets consistent.
namespace {
void endBroadcastPanel() {
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(3);
}
const auto& accent = BroadcastTheme::accent;
void layoutPlaceholder(const char* title) {
    BroadcastTheme::band(title, BroadcastTheme::header);
    ImGui::Separator();
    ImGui::TextDisabled("LAYOUT PREVIEW");
    ImGui::TextWrapped("Waiting for live data. Move or resize this window.");
}
}

float MainOverlay::broadcastBackgroundAlpha(unsigned bit) const {
    if (config_->get().broadcastOverlays.editLayout) return 1.0f;
    const auto& o=config_->get().broadcastOverlays;
    const int opacity=bit==4 ? broadcast_overlay::cameraOpacity(o.onCameraOpacity,o.backgroundOpacity) : o.backgroundOpacity;
    return static_cast<float>(std::clamp(opacity,0,100))/100.0f;
}

bool MainOverlay::beginBroadcastPanel(const char* title, bool& enabled, unsigned bit,
                                      ImVec2 offset, ImVec2 size) {
    const auto& overlays = config_->get().broadcastOverlays;
    const bool editing = overlays.editLayout;
    const auto* vp = ImGui::GetMainViewport();
    const bool reset = (broadcastResetMask_ & bit) != 0;
    const auto cond = reset ? ImGuiCond_Always : ImGuiCond_FirstUseEver;
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + offset.x, vp->WorkPos.y + offset.y), cond);
    // On Camera has a fixed aspect ratio controlled by its live scale;
    // override old portrait dimensions without changing the saved position.
    ImGui::SetNextWindowSize(size, bit==4 ? ImGuiCond_Always : cond);
    broadcastResetMask_ &= ~bit;
    ImGui::SetNextWindowSizeConstraints(size, bit==4 ? size : ImVec2((std::max)(1800.0f,size.x),(std::max)(1400.0f,size.y)));
    ImGuiWindowClass wc;
    wc.ViewportFlagsOverrideSet = ImGuiViewportFlags_NoAutoMerge |
        ImGuiViewportFlags_NoFocusOnAppearing;
    // Create a composition-capable surface even at 100% opacity. Changes
    // to background alpha never require a new HWND or a swap-chain rebuild.
    wc.ViewportFlagsOverrideSet |= CLMU_ViewportFlags_AlphaComposition;
    // Apply native Win32 topmost state only to these detached
    // viewports, not to the main application or other tool windows.
    if (overlays.alwaysOnTop)
        wc.ViewportFlagsOverrideSet |= ImGuiViewportFlags_TopMost;
    else
        wc.ViewportFlagsOverrideClear |= ImGuiViewportFlags_TopMost;
    if (!editing) wc.ViewportFlagsOverrideSet |= ImGuiViewportFlags_NoDecoration |
        ImGuiViewportFlags_NoFocusOnClick;
    ImGui::SetNextWindowClass(&wc);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, BroadcastTheme::panel);
    ImGui::PushStyleColor(ImGuiCol_TitleBg, BroadcastTheme::header);
    ImGui::PushStyleColor(ImGuiCol_TitleBgActive, BroadcastTheme::header);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14,12));
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDocking |
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoFocusOnAppearing;
    if (bit==4) flags |= ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    if (!editing) flags |= ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus;
    // ImGui 1.91.8 forces its built-in background to alpha=255 for
    // ViewportOwned windows, even with SetNextWindowBgAlpha. Bypass that
    // background in broadcast mode and paint the panel ourselves, before
    // any content. Edit mode retains the original opaque decoration.
    if (!editing) flags |= ImGuiWindowFlags_NoBackground;
    const bool visible=ImGui::Begin(title, editing ? &enabled : nullptr, flags);
    if (visible && !editing) {
        auto bg=BroadcastTheme::panel;
        const bool fallback=ImGui_ImplDX11_GetCompositionStatus(ImGui::GetWindowViewport()) < 0;
        bg.w=fallback ? 1.0f : broadcastBackgroundAlpha(bit);
        const auto p=ImGui::GetWindowPos();
        const auto size=ImGui::GetWindowSize();
        const ImVec2 end(p.x+size.x,p.y+size.y);
        auto* draw=ImGui::GetWindowDrawList();
        // The normal content clip excludes window padding; cover the
        // entire client rectangle, without drawing outside the viewport.
        draw->PushClipRect(p,end,false);
        draw->AddRectFilled(p,end,ImGui::GetColorU32(bg));
        draw->PopClipRect();
    }
    return visible;
}

void MainOverlay::renderBroadcastOverlays(int targetDriverId, const GameState* gameState) {
    auto& o = config_->get().broadcastOverlays;
    const bool replay = replayManager_ && replayManager_->isReplayActive();
    const auto now = std::chrono::steady_clock::now();
    // Do not carry a cached replay snapshot into the live graphics.
    if (replay) resetBroadcastData();
    else if (gameState) {
        if (broadcast_overlay::sessionChanged(broadcastTrack_,broadcastSession_,broadcastGameTime_,*gameState)) {
            resetBroadcastData();
        }
        if (std::isfinite(gameState->gameTime) && gameState->gameTime >= 0 && !gameState->drivers.empty()) {
            broadcastSnapshotAt_ = now;
            broadcastTrack_ = gameState->trackName;
            broadcastSession_ = gameState->session;
            broadcastGameTime_ = gameState->gameTime;
        } else resetBroadcastData();
    }
    const bool fresh = broadcastSnapshotAt_ != std::chrono::steady_clock::time_point{} &&
        now - broadcastSnapshotAt_ <= std::chrono::seconds(2);
    const bool autonomous = config_->get().driverAutopilotEnabled &&
        driverAutopilot_ && driverAutopilot_->isEnabled() && targetDriverId < 0 &&
        (!anchoredCar_ || !anchoredCar_->isAnchored());
    auto allowed = [&](bool enabled) {
        return broadcast_overlay::showPanel(enabled, o.autonomousOnly, autonomous, replay, fresh, o.editLayout);
    };
    if (allowed(o.session)) renderBroadcastSession(o.session, fresh);
    if (allowed(o.standings)) renderBroadcastStandings(o.standings, fresh);
    if (allowed(o.focusedDriver)) renderBroadcastDriver(o.focusedDriver, autonomous, fresh);
    // The air-status graphic is independent of the autonomous-only filter:
    // manual replays and the temporary autopilot suspension must be labelled too.
    const auto state = replayManager_ ? replayManager_->getState() : ReplayState::IDLE;
    const auto air = broadcast_overlay::airStatus(o.airStatus, state, fresh, o.editLayout);
    if (air != broadcast_overlay::AirStatus::Hidden) renderAirStatus(o.airStatus, air);

    // Event graphics are passive consumers of live snapshots only.
    // Never trigger cameras/replays or accumulate fastest laps during replay.
    if (!fresh) { fastestTracker_.reset(); fastestGraphic_.reset(); }
    if (!replay && fresh && gameState && o.fastestGraphic) {
        if (auto event = fastestTracker_.update(*gameState)) {
            if (allowed(o.fastestGraphic) && (autonomous || !o.autonomousOnly)) {
                fastestGraphic_ = std::move(event);
                fastestUntil_ = now + std::chrono::seconds(8);
            }
        }
    }
    if (!o.fastestGraphic || now >= fastestUntil_ || !fresh || replay ||
        (o.autonomousOnly && !autonomous)) fastestGraphic_.reset();
    if (!o.fastestGraphic) fastestTracker_.reset();
    const bool eventLive = fresh && !replay && (!o.autonomousOnly || autonomous);
    if (allowed(o.battleGraphic) || allowed(o.pitGraphic)) {
        const auto all = eventLive ? driverList_->getAll() : std::vector<DriverInfo>{};
        const int focused = camSystem_ ? camSystem_->getCurrentDriverId() : -1;
        if (allowed(o.battleGraphic)) {
            const auto event = broadcast_overlay::battleForCamera(all, focused);
            if (event || o.editLayout) renderBattleGraphic(o.battleGraphic,event);
        }
        if (allowed(o.pitGraphic)) {
            const auto event = broadcast_overlay::pitForCamera(all, focused);
            if (event || o.editLayout) renderPitGraphic(o.pitGraphic,event);
        }
    }
    if (allowed(o.fastestGraphic) && (fastestGraphic_ || o.editLayout))
        renderFastestGraphic(o.fastestGraphic);
}

void MainOverlay::renderBroadcastSession(bool& enabled, bool liveData) {
    const auto& s = cachedSession_;
    if (beginBroadcastPanel("C-LMU | Race status", enabled, 1, ImVec2(25,65), ImVec2(320,170))) {
        if (!liveData) {
            layoutPlaceholder("RACE STATUS");
            endBroadcastPanel();
            return;
        }
        BroadcastTheme::band("C-LMU   /   RACE STATUS", BroadcastTheme::header);
        if (!s.trackName.empty()) ImGui::TextWrapped("%s", s.trackName.c_str());
        if (!s.session.empty()) ImGui::TextUnformatted(s.session.c_str());
        const char* flag = nullptr;
        ImVec4 flagColor = BroadcastTheme::green;
        if (s.gamePhase == 8) { flag = "SESSION FINISHED"; flagColor = ImVec4(1,1,1,1); }
        else if (s.gamePhase == 6 || s.isFullCourseYellow || s.isSafetyCar) {
            flag = "FCY / SAFETY CAR"; flagColor = ImVec4(1,0.78f,0.22f,1);
        } else if (s.isYellowFlag) {
            flag = "YELLOW FLAG"; flagColor = ImVec4(1,0.78f,0.22f,1);
        } else if (s.gamePhase == 5) flag = "GREEN FLAG";
        else if (s.gamePhase == 9) flag = "PAUSED";
        else if (s.gamePhase == 7) flag = "SESSION STOPPED";
        if (flag) ImGui::TextColored(flagColor, "%s", flag);
        const auto timer = broadcast_overlay::remaining(s.sessionTimeRemaining);
        if (!timer.empty()) ImGui::Text("TIME LEFT  %s", timer.c_str());
    }
    endBroadcastPanel();
}

void MainOverlay::renderBroadcastStandings(bool& enabled, bool liveData) {
    using namespace broadcast_overlay;
    const auto all = liveData ? driverList_->getAll() : std::vector<DriverInfo>{};
    const auto focused = camSystem_ ? driverList_->getById(camSystem_->getCurrentDriverId()) : std::optional<DriverInfo>{};
    const auto mode = towerMode(config_->get().broadcastOverlays.towerMode);
    const auto rotation = static_cast<std::size_t>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count() / 12);
    const auto groups = towerGroups(all, mode, focused ? focused->category : Category::UNKNOWN, rotation);
    if (groups.empty() && !config_->get().broadcastOverlays.editLayout) return;
    // Dynamic minimum height keeps all active class rows visible; retain the
    // old native window title so existing OBS capture and position keys survive.
    std::size_t rows = 0;
    for (const auto& group : groups) rows += group.rows.size();
    const auto& style = ImGui::GetStyle();
    const float height = towerMinimumHeight(groups.size(),rows,ImGui::GetTextLineHeight(),
        style.ItemSpacing.y,style.CellPadding.y,12.0f,
        config_->get().broadcastOverlays.editLayout ? ImGui::GetFrameHeight() : 0.0f);
    if (beginBroadcastPanel("C-LMU | Top five", enabled, 2, ImVec2(25,255),
                            ImVec2(430,(std::max)(240.0f,height)))) {
        if (groups.empty()) {
            layoutPlaceholder("TIMING TOWER");
            endBroadcastPanel();
            return;
        }
        BroadcastTheme::band("C-LMU   /   TIMING TOWER", BroadcastTheme::header);
        for (const auto& group : groups) {
            const bool overall = group.category == Category::UNKNOWN;
            const auto* leader = overall ? nullptr : classLeader(all, group.category);
            BroadcastTheme::band(overall ? "OVERALL" : Theme::categoryName(group.category),
                                 BroadcastTheme::category(group.category));
            ImGui::PushID(static_cast<int>(group.category));
            ImGui::PushStyleColor(ImGuiCol_TableRowBg, ImVec4(0.07f,0.11f,0.18f,broadcastBackgroundAlpha() == 1.0f ? 1.0f : 0.0f));
            ImGui::PushStyleColor(ImGuiCol_TableRowBgAlt, ImVec4(0.10f,0.15f,0.23f,broadcastBackgroundAlpha() == 1.0f ? 1.0f : 0.0f));
            if (ImGui::BeginTable("##tower", 4, ImGuiTableFlags_RowBg |
                                  ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings)) {
                ImGui::TableSetupColumn("P", ImGuiTableColumnFlags_WidthFixed, 26);
                ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 42);
                ImGui::TableSetupColumn("DRIVER", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("GAP", ImGuiTableColumnFlags_WidthFixed, 76);
                for (const auto& d : group.rows) {
                    ImGui::TableNextRow(ImGuiTableRowFlags_None, ImGui::GetTextLineHeight()+7);
                    ImGui::TableSetColumnIndex(0);
                    ImGui::Text("%02d", overall ? d.position : d.positionClass);
                    ImGui::TableSetColumnIndex(1);
                    if (!d.carNumber.empty())
                        BroadcastTheme::band(d.carNumber.c_str(), BroadcastTheme::category(d.category), true);
                    ImGui::TableSetColumnIndex(2);
                    BroadcastTheme::singleLine(d.name);
                    if (ImGui::IsItemHovered() && config_->get().broadcastOverlays.editLayout)
                        ImGui::SetTooltip("%s%s%s",d.name.c_str(),d.team.empty()?"":" / ",d.team.c_str());
                    ImGui::TableSetColumnIndex(3);
                    const auto gap = overall ? leaderGap(d) : classGap(d, leader);
                    if (d.status == DriverStatus::DNF) ImGui::TextColored(BroadcastTheme::muted,"DNF");
                    else if (d.status == DriverStatus::DSQ) ImGui::TextColored(BroadcastTheme::muted,"DSQ");
                    else if (d.isPitting || d.status == DriverStatus::PIT) ImGui::TextColored(BroadcastTheme::yellow,"PIT");
                    else if (!gap.empty()) ImGui::TextUnformatted(gap.c_str());
                }
                ImGui::EndTable();
            }
            ImGui::PopStyleColor(2);
            ImGui::PopID();
        }
    }
    endBroadcastPanel();
}

void MainOverlay::renderBroadcastDriver(bool& enabled, bool autonomous, bool liveData) {
    using namespace broadcast_overlay;
    // The last accepted camera identity remains authoritative.
    const int id = camSystem_ ? camSystem_->getCurrentDriverId() : -1;
    const bool validTarget = liveData && id >= 0 &&
        (!autonomous || id == driverAutopilot_->getCurrentDriverId());
    const auto driver = validTarget ? driverList_->getById(id) : std::optional<DriverInfo>{};
    const bool available = driver && !driver->name.empty();
    const auto& o=config_->get().broadcastOverlays;
    if (!available && !o.editLayout) return;

    const float scale=cameraScale(o.onCameraScale);
    const auto* vp=ImGui::GetMainViewport();
    const ImVec2 size(CameraBarWidth*scale,CameraBarHeight*scale+
        (o.editLayout ? ImGui::GetFrameHeight() : 0.0f));
    // Default to the lower center of the monitor containing the main window.
    // The user can move the detached bar anywhere, and its old position is
    // preserved by retaining the exact window title.
    ImVec2 workPos=vp->WorkPos,workSize=vp->WorkSize;
    const ImVec2 center(vp->Pos.x+vp->Size.x*0.5f,vp->Pos.y+vp->Size.y*0.5f);
    for (const auto& m:ImGui::GetPlatformIO().Monitors) {
        if (center.x>=m.MainPos.x && center.x<m.MainPos.x+m.MainSize.x &&
            center.y>=m.MainPos.y && center.y<m.MainPos.y+m.MainSize.y) {
            workPos=m.WorkPos;workSize=m.WorkSize;break;
        }
    }
    const ImVec2 offset(workPos.x-vp->WorkPos.x+(std::max)(0.0f,(workSize.x-size.x)*0.5f),
                        workPos.y-vp->WorkPos.y+(std::max)(0.0f,workSize.y-size.y-48.0f));
    if (beginBroadcastPanel("C-LMU | Focused driver",enabled,4,offset,size)) {
        // Coordinate system of the content is 1072 x 96 at 100%.
        // Fixed window padding is accounted for separately, so scaling
        // never clips the outermost metric on smaller settings.
        const auto origin=ImGui::GetCursorScreenPos();
        const auto avail=ImGui::GetContentRegionAvail();
        const float k=(std::min)(avail.x/1072.0f,avail.y/96.0f);
        if (k>0.0f) {
            auto* draw=ImGui::GetWindowDrawList();
            ImFont* font=broadcastDisplayFont_ ? broadcastDisplayFont_ : ImGui::GetFont();
            const auto point=[&](float x,float y) { return ImVec2(origin.x+x*k,origin.y+y*k); };
            const auto fill=[&](float x,float y,float w,float h,ImVec4 color) {
                draw->AddRectFilled(point(x,y),point(x+w,y+h),ImGui::GetColorU32(color),2.0f*k);
            };
            // Pixel-aware clipping with ellipsis; never slice UTF-8 bytes.
            const auto txt=[&](float x,float y,float width,float px,const std::string& value,
                               ImVec4 color=BroadcastTheme::white,bool centered=false) {
                if (value.empty() || width<=0) return;
                const float fs=px*k;
                const float maxWidth=width*k;
                const float measured=font->CalcTextSizeA(fs,100000.0f,0,value.c_str()).x;
                const bool truncated=measured>maxWidth;
                const float dots=truncated?font->CalcTextSizeA(fs,100000.0f,0,"...").x:0;
                const auto p=point(x,y);
                const float dx=centered && !truncated ? (maxWidth-measured)*0.5f : 0;
                const float clipRight=p.x+(std::max)(0.0f,maxWidth-dots);
                const ImVec4 clip(p.x,p.y,clipRight,p.y+fs+2*k);
                if (clipRight>p.x)
                    draw->AddText(font,fs,ImVec2(p.x+dx,p.y),ImGui::GetColorU32(color),value.c_str(),nullptr,0,&clip);
                if (truncated && maxWidth>=dots)
                    draw->AddText(font,fs,ImVec2(p.x+maxWidth-dots,p.y),ImGui::GetColorU32(color),"...");
            };
            const auto divider=[&](float x) {
                draw->AddLine(point(x,6),point(x,90),ImGui::GetColorU32(ImVec4(0.55f,0.63f,0.74f,0.35f)),k);
            };
            const auto metric=[&](float x,float y,const char* label,const std::string& value) {
                txt(x,y,159,14,label,BroadcastTheme::muted);
                txt(x,y+15,159,24,value.empty()?"--":value);
            };
            const DriverInfo blank{};
            const auto& d=available?*driver:blank;
            const ImVec4 categoryColor=BroadcastTheme::category(d.category);
            fill(0,0,96,96,categoryColor);
            txt(4,9,88,42,d.carNumber.empty()?"--":d.carNumber,BroadcastTheme::white,true);
            txt(4,60,88,17,available?Theme::categoryName(d.category):"PREVIEW",BroadcastTheme::white,true);
            const char* status=d.status==DriverStatus::DNF?"DNF":
                d.status==DriverStatus::DSQ?"DSQ":(d.isPitting || d.status==DriverStatus::PIT)?"PIT":"";
            std::string header=available?"ON CAMERA":"LAYOUT PREVIEW";
            if (*status) header+="  /  "+std::string(status);
            txt(108,1,264,14,header,*status?BroadcastTheme::yellow:BroadcastTheme::muted);
            txt(108,19,264,28,available?d.name:"ON CAMERA");
            txt(108,52,264,17,available?d.team:"Move with Edit layout",BroadcastTheme::muted);
            if (d.carName!=d.team) txt(108,74,264,16,d.carName,BroadcastTheme::muted);
            divider(380);
            const auto all=available?driverList_->getAll():std::vector<DriverInfo>{};
            const auto gap=classGap(d,classLeader(all,d.category));
            const auto lap=[&](float t) {return validLap(t)?formatTime(t):std::string{};};
            const auto position=[](int p) {return p>0?"P"+std::to_string(p):std::string{};};
            const bool speed=(d.hasSpeed || d.speed>0) && std::isfinite(d.speed) && d.speed>=0 && d.speed<=540;
            const bool pits=(d.hasPitStops || d.pitStops>0) && d.pitStops>=0;
            std::string lapsPits=available && d.lapsCompleted>=0?std::to_string(d.lapsCompleted):"--";
            lapsPits+=" / "+(pits?std::to_string(d.pitStops):"--");
            metric(390,0,"CLASS",position(d.positionClass));
            metric(390,49,"OVERALL",position(d.position));
            divider(558);
            metric(568,0,"CLASS GAP",gap);
            metric(568,49,"LAPS / PITS",lapsPits);
            divider(736);
            metric(746,0,"LAST LAP",lap(d.lastLapTime));
            metric(746,49,"BEST LAP",lap(d.bestLapTime));
            divider(914);
            // Final column is slightly narrower than the other three.
            txt(924,0,148,14,"SPEED",BroadcastTheme::muted);
            txt(924,15,148,24,speed?std::to_string(static_cast<int>(d.speed+0.5f))+" km/h":"--");
            const auto validPercent=[](float p) {return std::isfinite(p)&&p>=0&&p<=100;};
            std::optional<float> energy;
            const char* energyLabel="ENERGY / FUEL";
            if (d.virtualEnergyPercent && validPercent(*d.virtualEnergyPercent)) {
                energy=d.virtualEnergyPercent;energyLabel="VIRTUAL ENERGY";
            } else if (d.hasFuelPercent && validPercent(d.fuelPercent)) {
                energy=d.fuelPercent;energyLabel="FUEL";
            }
            txt(924,49,148,14,energyLabel,BroadcastTheme::muted);
            txt(924,63,148,21,energy?std::to_string(static_cast<int>(*energy+0.5f))+"%":"--");
            if (energy) {
                fill(924,88,148,6,ImVec4(0.12f,0.18f,0.25f,1));
                if (*energy>0) fill(924,88,148*(*energy/100.0f),6,BroadcastTheme::accent);
            }
            ImGui::Dummy(ImVec2(1072*k,96*k));
        }
    }
    endBroadcastPanel();
}

void MainOverlay::renderAirStatus(bool& enabled, broadcast_overlay::AirStatus status) {
    using broadcast_overlay::AirStatus;
    if (beginBroadcastPanel("C-LMU | Live-Replay", enabled, 8, ImVec2(410,270), ImVec2(210,80))) {
        const char* label = "";
        ImVec4 background;
        switch (status) {
            case AirStatus::Live:
                label = "DIRECTO"; background = BroadcastTheme::live; break;
            case AirStatus::Replay:
                label = "REPETICI\xC3\x93N"; background = BroadcastTheme::replay; break;
            case AirStatus::Transition:
                label = "TRANSICI\xC3\x93N"; background = BroadcastTheme::neutral; break;
            case AirStatus::Preview:
                label = "VISTA PREVIA"; background = BroadcastTheme::neutral; break;
            case AirStatus::Hidden: break;
        }
        if (status != AirStatus::Hidden) {
            const auto pos = ImGui::GetCursorScreenPos();
            const float width = ImGui::GetContentRegionAvail().x;
            const float height = ImGui::GetTextLineHeight() + 16;
            auto* draw = ImGui::GetWindowDrawList();
            draw->AddRectFilled(pos, ImVec2(pos.x + width, pos.y + height),
                ImGui::GetColorU32(background), 3.0f);
            const auto text = ImGui::CalcTextSize(label);
            draw->AddText(ImVec2(pos.x + (width-text.x)*0.5f, pos.y + (height-text.y)*0.5f),
                IM_COL32(255,255,255,255), label);
            ImGui::Dummy(ImVec2(width,height));
        }
    }
    endBroadcastPanel();
}


namespace {
void eventDriver(const DriverInfo& d) {
    if (!d.carNumber.empty()) {
        ImGui::TextColored(BroadcastTheme::accent,"#%s",d.carNumber.c_str());
        ImGui::SameLine();
    }
    BroadcastTheme::singleLine(d.name);
    if (!d.team.empty()) BroadcastTheme::singleLine(d.team,BroadcastTheme::muted);
}
}

void MainOverlay::renderBattleGraphic(bool& enabled, const std::optional<broadcast_overlay::BattleGraphic>& event) {
    if (beginBroadcastPanel("C-LMU | Battle for position", enabled, 16, ImVec2(480,410), ImVec2(460,190))) {
        if (!event) layoutPlaceholder("BATTLE FOR POSITION");
        else {
            const auto& b=*event;
            BroadcastTheme::band("C-LMU   /   BATTLE FOR POSITION",BroadcastTheme::header);
            std::string title=std::string(Theme::categoryName(b.ahead.category))+"   /   P"+std::to_string(b.ahead.positionClass);
            BroadcastTheme::band(title.c_str(),BroadcastTheme::category(b.ahead.category));
            if (ImGui::BeginTable("##battleDrivers",2,ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoSavedSettings)) {
                ImGui::TableNextColumn();
                ImGui::Text("P%d",b.ahead.positionClass); eventDriver(b.ahead);
                ImGui::TableNextColumn();
                ImGui::Text("P%d",b.behind.positionClass); eventDriver(b.behind);
                ImGui::EndTable();
            }
            ImGui::TextColored(BroadcastTheme::accent,"INTERVAL   +%.3f s",b.gap);
        }
    }
    endBroadcastPanel();
}

void MainOverlay::renderFastestGraphic(bool& enabled) {
    if (beginBroadcastPanel("C-LMU | Fastest lap", enabled, 32, ImVec2(970,410), ImVec2(350,160))) {
        if (!fastestGraphic_) layoutPlaceholder("FASTEST LAP");
        else {
            const auto& f=*fastestGraphic_;
            BroadcastTheme::band("C-LMU   /   FASTEST LAP",ImVec4(0.39f,0.22f,0.63f,1));
            BroadcastTheme::band(Theme::categoryName(f.driver.category),BroadcastTheme::category(f.driver.category));
            eventDriver(f.driver);
            ImGui::TextColored(ImVec4(0.83f,0.62f,1,1),"%s",formatTime(f.driver.bestLapTime).c_str());
            ImGui::SameLine();
            ImGui::TextColored(BroadcastTheme::muted,"-%.3f s",f.improvement);
        }
    }
    endBroadcastPanel();
}

void MainOverlay::renderPitGraphic(bool& enabled,const std::optional<DriverInfo>& event) {
    if (beginBroadcastPanel("C-LMU | Pit stop", enabled, 64, ImVec2(970,65), ImVec2(350,165))) {
        if (!event) layoutPlaceholder("PIT STOP");
        else {
            const auto& d=*event;
            BroadcastTheme::band("C-LMU   /   IN PIT LANE",BroadcastTheme::header);
            BroadcastTheme::band(Theme::categoryName(d.category),BroadcastTheme::category(d.category));
            eventDriver(d);
            if (d.positionClass>0) ImGui::Text("CLASS P%d",d.positionClass);
            if ((d.hasPitStops || d.pitStops>0) && d.pitStops>=0)
                ImGui::TextColored(BroadcastTheme::yellow,"PIT STOPS   %d",d.pitStops);
        }
    }
    endBroadcastPanel();
}
