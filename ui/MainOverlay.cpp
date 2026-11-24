#include "MainOverlay.h"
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

ImFont* MainOverlay::overlayFont_ = nullptr;
ImFont* MainOverlay::overlaySmallFont_ = nullptr;
ImFont* MainOverlay::overlayBadgeFont_ = nullptr;
ImFont* MainOverlay::overlayTelemetryFont_ = nullptr;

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
                          bool& showReplay, bool& showOverlay,
                          int& highlightedDriverId, int& targetDriverId,
                          float /*deltaTime*/,
                          const GameState* gameState)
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

    if (showOverlay) {
        ImGui::Begin("Overlay", &showOverlay);
        renderOverlayWindow();
        ImGui::End();
    }

    ImGui::End();

    renderStatusOverlay();
    renderTelemetryOverlay();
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
    const char* catTabs[] = { "All Classes", "Hypercar", "LMP2", "LMP3", "LMGT3", "GTE" };
    int catCount = static_cast<int>(IM_ARRAYSIZE(catTabs)) - 1;
    ImGui::PushStyleColor(ImGuiCol_Tab, ImVec4(0.12f, 0.12f, 0.16f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_TabActive, ImVec4(0.25f, 0.25f, 0.35f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_TabHovered, ImVec4(0.30f, 0.30f, 0.42f, 1.0f));
    if (ImGui::BeginTabBar("##driverCatFilter")) {
        ImGui::TabItemButton("##timing", ImGuiTabItemFlags_Leading | ImGuiTabItemFlags_NoTooltip);
        for (int i = -1; i < catCount; ++i) {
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

    // Sort. The comparator must be a strict weak ordering: any equal pair MUST
    // report equivalent (0), not 1/-1 in both directions, or std::sort is UB.
    std::sort(display.begin(), display.end(), [this](const DriverInfo& a, const DriverInfo& b) {
        int cmp = 0;
        switch (timingSortCol_) {
            case TimingSortColumn::POSITION: {
                if (a.position > 0 && b.position > 0) cmp = (a.position < b.position) ? -1 : (a.position > b.position ? 1 : 0);
                else if (a.position > 0) cmp = -1;
                else if (b.position > 0) cmp = 1;
                break;
            }
            case TimingSortColumn::CLASS_POS:  cmp = (a.positionClass < b.positionClass) ? -1 : (a.positionClass > b.positionClass ? 1 : 0); break;
            case TimingSortColumn::NUMBER:     cmp = (a.id < b.id) ? -1 : (a.id > b.id ? 1 : 0); break;
            case TimingSortColumn::DRIVER: {
                int r = strcmp(a.name.c_str(), b.name.c_str());
                cmp = (r < 0) ? -1 : (r > 0 ? 1 : 0);
                break;
            }
            case TimingSortColumn::BEST_LAP:
                if (a.bestLapTime > 0 && b.bestLapTime > 0)
                    cmp = (a.bestLapTime < b.bestLapTime) ? -1 : (a.bestLapTime > b.bestLapTime ? 1 : 0);
                break;
            case TimingSortColumn::LAST_LAP:
                if (a.lastLapTime > 0 && b.lastLapTime > 0)
                    cmp = (a.lastLapTime < b.lastLapTime) ? -1 : (a.lastLapTime > b.lastLapTime ? 1 : 0);
                break;
            case TimingSortColumn::GAP_LEADER:  cmp = (a.gapLeader < b.gapLeader) ? -1 : (a.gapLeader > b.gapLeader ? 1 : 0); break;
            case TimingSortColumn::GAP_NEXT:    cmp = (a.gapNext < b.gapNext) ? -1 : (a.gapNext > b.gapNext ? 1 : 0); break;
            case TimingSortColumn::LAPS:        cmp = (b.lapsCompleted < a.lapsCompleted) ? -1 : (b.lapsCompleted > a.lapsCompleted ? 1 : 0); break;
        }
        return timingSortAsc_ ? (cmp < 0) : (cmp > 0);
    });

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

void MainOverlay::renderTimingGrid(const std::vector<DriverInfo>& drivers, int& highlightedDriverId) {
    const float T = ImGui::CalcTextSize("A").x;

    ImGuiTableFlags flags = ImGuiTableFlags_Resizable |
                            ImGuiTableFlags_BordersOuter |
                            ImGuiTableFlags_BordersV |
                            ImGuiTableFlags_RowBg |
                            ImGuiTableFlags_ScrollY |
                            ImGuiTableFlags_Sortable;

    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.22f, 0.22f, 0.32f, 1.0f));

    if (ImGui::BeginTable("##timingGrid", 18, flags, ImVec2(0, 0))) {
        // Column setup
        ImGui::TableSetupColumn("Pos",  ImGuiTableColumnFlags_WidthFixed, T * 4);
        ImGui::TableSetupColumn("Cls",  ImGuiTableColumnFlags_WidthFixed, T * 4);
        ImGui::TableSetupColumn("#",    ImGuiTableColumnFlags_WidthFixed, T * 4);
        ImGui::TableSetupColumn("T",    ImGuiTableColumnFlags_WidthFixed, T * 3);
        ImGui::TableSetupColumn("A",    ImGuiTableColumnFlags_WidthFixed, T * 3);
        ImGui::TableSetupColumn("Driver", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Car",    ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Best",   ImGuiTableColumnFlags_WidthFixed, T * 9);
        ImGui::TableSetupColumn("Last",   ImGuiTableColumnFlags_WidthFixed, T * 9);
        ImGui::TableSetupColumn("Gap",    ImGuiTableColumnFlags_WidthFixed, T * 8);
        ImGui::TableSetupColumn("Int",    ImGuiTableColumnFlags_WidthFixed, T * 8);
        ImGui::TableSetupColumn("Laps",   ImGuiTableColumnFlags_WidthFixed, T * 5);
        ImGui::TableSetupColumn("Pts",    ImGuiTableColumnFlags_WidthFixed, T * 3);
        ImGui::TableSetupColumn("Spd",    ImGuiTableColumnFlags_WidthFixed, T * 6);
        ImGui::TableSetupColumn("G",      ImGuiTableColumnFlags_WidthFixed, T * 3);
        ImGui::TableSetupColumn("Fuel",   ImGuiTableColumnFlags_WidthFixed, T * 5);
        ImGui::TableSetupColumn("Batt",   ImGuiTableColumnFlags_WidthFixed, T * 5);
        ImGui::TableSetupColumn("Tyre",   ImGuiTableColumnFlags_WidthFixed, T * 8);
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableHeadersRow();

        ImDrawList* dl = ImGui::GetWindowDrawList();
        float x0 = ImGui::GetCursorScreenPos().x;

        for (int idx = 0; idx < static_cast<int>(drivers.size()); ++idx) {
            const auto& d = drivers[idx];
            ImGui::TableNextRow();

            bool inBattle = (d.gapNext > 0 && d.gapNext < 1.0f && d.status == DriverStatus::RUNNING);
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
            }
            ImGui::TextColored(catColorVec(d.category), "%s", clsLabel);

            ImGui::TableNextColumn();
            // Number
            if (d.isFavorite)
                ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.0f, 1.0f), "%d", d.id);
            else
                ImGui::Text("%d", d.id);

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

            ImGui::TableNextColumn();
            // Car / team (truncated)
            std::string carStr = d.team.substr(0, 24);
            ImGui::TextUnformatted(carStr.c_str());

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
            if (d.gapLeader > 0)
                ImGui::Text("+%s", formatTime(d.gapLeader).c_str());
            else if (d.position == 1)
                ImGui::TextUnformatted("Leader");
            else
                ImGui::TextUnformatted("--");

            ImGui::TableNextColumn();
            // Interval to next (gap ahead)
            if (d.gapNext > 0 && d.status == DriverStatus::RUNNING) {
                if (d.gapNext < 1.0f)
                    ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.0f, 1.0f), "%s", formatTime(d.gapNext).c_str());
                else
                    ImGui::Text("%s", formatTime(d.gapNext).c_str());
            } else {
                ImGui::TextUnformatted("--");
            }

            ImGui::TableNextColumn();
            // Laps completed
            ImGui::Text("%d", d.lapsCompleted);

            ImGui::TableNextColumn();
            // Pit stops
            ImGui::Text("%d", d.pitStops);

            ImGui::TableNextColumn();
            // Speed
            if (d.speed > 0)
                ImGui::Text("%.0f", d.speed);
            else
                ImGui::TextUnformatted("-");

            ImGui::TableNextColumn();
            // Gear
            if (d.gear < 0)
                ImGui::Text("R");
            else if (d.gear == 0)
                ImGui::Text("N");
            else
                ImGui::Text("%ld", d.gear);

            ImGui::TableNextColumn();
            // Fuel %
            if (d.fuelPercent > 0)
                ImGui::Text("%.0f%%", d.fuelPercent);
            else
                ImGui::TextUnformatted("-");

            ImGui::TableNextColumn();
            // Battery %
            if (d.batteryPercent > 0)
                ImGui::Text("%.0f%%", d.batteryPercent);
            else
                ImGui::TextUnformatted("-");

            ImGui::TableNextColumn();
            // Tyre compound (short), with live per-wheel detail on hover.
            {
                const std::string& comp = d.frontTireCompound;
                if (comp.empty())
                    ImGui::TextUnformatted("-");
                else if (comp.size() <= 4)
                    ImGui::TextUnformatted(comp.c_str());
                else
                    ImGui::Text("%.4s", comp.c_str());
            }
            {
                const float p0 = d.wheels[0].pressure;
                if (ImGui::IsItemHovered() && (p0 > 0.0f || d.wheels[1].pressure > 0.0f ||
                    d.wheels[2].pressure > 0.0f || d.wheels[3].pressure > 0.0f)) {
                    const char* corners[4] = { "FL", "FR", "RL", "RR" };
                    ImGui::BeginTooltip();
                    ImGui::Text("%s / %s",
                                d.frontTireCompound.empty() ? "-" : d.frontTireCompound.c_str(),
                                d.rearTireCompound.empty() ? "-" : d.rearTireCompound.c_str());
                    ImGui::Separator();
                    for (int i = 0; i < 4; ++i) {
                        const auto& w = d.wheels[i];
                        if (w.pressure <= 0.0f) {
                            ImGui::Text("%s: -", corners[i]);
                            continue;
                        }
                        float degC = (w.temperature[1] > 0.0f) ? (w.temperature[1] - 273.15f) : 0.0f;
                        ImGui::Text("%s: %.1f kPa  %.1f\xC2\xB0" "C  wear %d%%",
                                    corners[i], w.pressure, degC,
                                    static_cast<int>(w.wear * 100.0f));
                    }
                    ImGui::EndTooltip();
                }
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
                    onTriggerReplay_(inc.driverId, inc.gameTime);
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

MainOverlay::OverlayPanel MainOverlay::beginOverlayPanel(float winW, float winH, bool isReplay,
                                                         const char* windowId,
                                                         float posX, float posY) {
    OverlayPanel p;
    p.accent = isReplay ? IM_COL32(214, 40, 56, 255)
                        : IM_COL32(46, 204, 113, 255);
    p.accentDim = isReplay ? IM_COL32(140, 30, 44, 255)
                           : IM_COL32(30, 150, 85, 255);

    ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));

    ImGui::SetNextWindowSize(ImVec2(winW, winH), ImGuiCond_Once);
    ImGui::SetNextWindowPos(ImVec2(posX, posY), ImGuiCond_Once);
    ImGui::SetNextWindowBgAlpha(0.0f);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                             ImGuiWindowFlags_NoNav;

    ImGui::Begin(windowId, nullptr, flags);

    p.pos = ImGui::GetWindowPos();
    p.size = ImGui::GetWindowSize();
    p.dl = ImGui::GetWindowDrawList();

    // Translucent dark panel with rounded corners.
    p.dl->AddRectFilled(p.pos, ImVec2(p.pos.x + p.size.x, p.pos.y + p.size.y),
                        isReplay ? IM_COL32(30, 12, 16, (int)(overlayCfg_.bgAlpha * 255))
                                 : IM_COL32(18, 20, 24, (int)(overlayCfg_.bgAlpha * 255)),
                        6.0f);

    // Left accent bar + thin highlight line on top.
    p.dl->AddRectFilled(ImVec2(p.pos.x + 3, p.pos.y + 4),
                        ImVec2(p.pos.x + 7, p.pos.y + p.size.y - 4),
                        p.accent, 2.0f);
    p.dl->AddRectFilled(ImVec2(p.pos.x + 3, p.pos.y + 4),
                        ImVec2(p.pos.x + p.size.x - 3, p.pos.y + 6),
                        p.accentDim, 1.5f);
    return p;
}

void MainOverlay::endOverlayPanel() {
    ImGui::End();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(1);
}

void MainOverlay::drawDriverBadge(const OverlayPanel& p, int driverId) {
    float badgeSize = 52.0f;
    float badgeX = p.pos.x + 18;
    float badgeY = p.pos.y + (p.size.y - badgeSize) * 0.5f;
    p.dl->AddRectFilled(ImVec2(badgeX, badgeY),
                        ImVec2(badgeX + badgeSize, badgeY + badgeSize),
                        p.accent, 5.0f);

    ImFont* badgeFont = overlayBadgeFont_ ? overlayBadgeFont_ : overlayFont_;
    if (badgeFont) ImGui::PushFont(badgeFont);
    std::string numStr = std::to_string(driverId);
    ImVec2 numSize = ImGui::CalcTextSize(numStr.c_str());
    ImGui::SetCursorPos(ImVec2(18 + (badgeSize - numSize.x) * 0.5f,
                               (p.size.y - numSize.y) * 0.5f));
    ImGui::TextColored(ImVec4(1, 1, 1, 1), "%s", numStr.c_str());
    if (badgeFont) ImGui::PopFont();
}

std::optional<DriverInfo> MainOverlay::getFocusedDriver() const {
    if (!camSystem_) return std::nullopt;
    int focusedId = camSystem_->getCurrent().targetDriverId;
    if (focusedId > 0) return driverList_->getById(focusedId);
    return std::nullopt;
}

const char* MainOverlay::categoryLabel(Category cat) {
    switch (cat) {
        case Category::HYPERCAR: return "HYPERCAR";
        case Category::LMP2:     return "LMP2";
        case Category::LMP3:     return "LMP3";
        case Category::LMGT3:    return "LMGT3";
        case Category::LMGTE:    return "GTE";
        default:                 return "";
    }
}

void MainOverlay::renderStatusOverlay() {
    bool isReplay = replayManager_ && replayManager_->isReplayActive();
    std::optional<DriverInfo> focusedDriver = getFocusedDriver();
    bool hasDriver = focusedDriver.has_value();

    float winW = hasDriver ? 340.0f : 210.0f;
    float winH = hasDriver ? 64.0f : 40.0f;

    OverlayPanel p = beginOverlayPanel(winW, winH, isReplay, "##statusOverlay",
                                       overlayCfg_.posX, overlayCfg_.posY);

    if (hasDriver) {
        drawDriverBadge(p, focusedDriver->id);

        // Text block: status tag then driver name.
        float textX = 18 + 40.0f + 14;
        if (overlaySmallFont_) ImGui::PushFont(overlaySmallFont_);
        const char* tag = isReplay ? "REPETICION" : "DIRECTO";
        ImGui::SetCursorPos(ImVec2(textX, 8));
        ImGui::TextColored(isReplay ? ImVec4(1.0f, 0.45f, 0.45f, 1.0f)
                                    : ImVec4(0.35f, 0.9f, 0.55f, 1.0f),
                           "%s", tag);
        float tagH = ImGui::GetTextLineHeight();
        if (overlaySmallFont_) ImGui::PopFont();

        if (overlayFont_) ImGui::PushFont(overlayFont_);
        ImGui::SetCursorPos(ImVec2(textX, 10 + tagH));
        ImGui::TextColored(ImVec4(0.92f, 0.92f, 0.95f, 1.0f), "%s",
                           focusedDriver->name.c_str());
        if (overlayFont_) ImGui::PopFont();
    } else {
        std::string fallback = isReplay ? "REPETICION" : "DIRECTO";
        if (overlayFont_) ImGui::PushFont(overlayFont_);
        float textW = ImGui::CalcTextSize(fallback.c_str()).x;
        float textH = ImGui::GetTextLineHeight();
        ImVec2 avail = ImGui::GetContentRegionAvail();
        ImGui::SetCursorPosX((avail.x - textW) * 0.5f);
        ImGui::SetCursorPosY((avail.y - textH) * 0.5f);
        ImGui::TextColored(ImVec4(0.9f, 0.9f, 0.92f, 1.0f), "%s", fallback.c_str());
        if (overlayFont_) ImGui::PopFont();
    }

    endOverlayPanel();
}

void MainOverlay::renderTelemetryOverlay() {
    if (!overlayCfg_.showTelemetry) return;
    bool isReplay = replayManager_ && replayManager_->isReplayActive();
    std::optional<DriverInfo> d = getFocusedDriver();
    if (!d) return;

    const float winW = 760.0f;
    const float winH = 96.0f;
    OverlayPanel p = beginOverlayPanel(winW, winH, isReplay, "##telemetryOverlay",
                                       overlayCfg_.posX, overlayCfg_.posY + 96);

    drawDriverBadge(p, d->id);

    const float textX = 18 + 52.0f + 14;

    // Row 1: driver name (bold) + category tag (right).
    if (overlayFont_) ImGui::PushFont(overlayFont_);
    ImGui::SetCursorPos(ImVec2(textX, 6));
    ImGui::TextColored(ImVec4(0.92f, 0.92f, 0.95f, 1.0f), "%s", d->name.c_str());
    if (overlayFont_) ImGui::PopFont();

    if (overlayTelemetryFont_) ImGui::PushFont(overlayTelemetryFont_);
    {
        const char* cat = categoryLabel(d->category);
        if (cat && cat[0]) {
            float catW = ImGui::CalcTextSize(cat).x;
            ImGui::SetCursorPos(ImVec2(winW - catW - 14, 8));
            ImGui::TextColored(isReplay ? ImVec4(1.0f, 0.55f, 0.55f, 1.0f)
                                        : ImVec4(0.4f, 0.85f, 0.6f, 1.0f),
                               "%s", cat);
        }
    }
    if (overlayTelemetryFont_) ImGui::PopFont();

    // Row 2: lap / best / gap / fuel / battery / speed / tyres.
    float rowY = 52.0f;
    ImFont* telFont = overlayTelemetryFont_ ? overlayTelemetryFont_ : overlaySmallFont_;
    if (telFont) ImGui::PushFont(telFont);
    ImGui::SetCursorPos(ImVec2(textX, rowY));

    auto metric = [&](const char* label, const std::string& value,
                      const ImVec4& labelCol, const ImVec4& valCol) {
        ImGui::TextColored(labelCol, "%s", label);
        ImGui::SameLine(0, 4);
        ImGui::TextColored(valCol, "%s", value.c_str());
        ImGui::SameLine(0, 18);
    };

    std::string lapStr = d->lastLapTime > 0 ? formatTime(d->lastLapTime) : "--";
    std::string bestStr = d->bestLapTime > 0 ? formatTime(d->bestLapTime) : "--";
    std::string gapStr;
    if (d->position == 1) {
        gapStr = "LEADER";
    } else if (d->gapLeader > 0) {
        gapStr = "+" + formatTime(d->gapLeader);
    } else {
        gapStr = "--";
    }
    std::string fuelStr = d->fuelPercent > 0
        ? (std::to_string((int)(d->fuelPercent + 0.5f)) + "%") : "--";
    std::string battStr = d->batteryPercent > 0
        ? (std::to_string((int)(d->batteryPercent + 0.5f)) + "%") : "--";
    std::string velStr = d->speed > 0
        ? std::to_string((int)(d->speed + 0.5f)) : "--";
    std::string compStr = !d->frontTireCompound.empty()
        ? d->frontTireCompound : d->rearTireCompound;

    ImVec4 labelCol(0.55f, 0.57f, 0.62f, 1.0f);
    ImVec4 valCol(0.92f, 0.92f, 0.95f, 1.0f);

    metric("VUELTA", lapStr, labelCol, valCol);
    metric("MEJOR", bestStr, labelCol, valCol);
    metric("GAP", gapStr, labelCol, valCol);
    metric("FUEL", fuelStr, labelCol, valCol);
    metric("BATT", battStr, labelCol, valCol);
    metric("VEL", velStr, labelCol, valCol);

    // Tyre compound + per-corner temperature dots (blue cold / green ok / red hot).
    ImGui::TextColored(labelCol, "RUEDAS");
    ImGui::SameLine(0, 4);
    ImGui::TextColored(valCol, "%s", compStr.empty() ? "-" : compStr.c_str());
    ImGui::SameLine(0, 10);

    ImVec2 dot = ImGui::GetCursorScreenPos();
    dot.x += 2; dot.y += 5;
    const char* corner[4] = { "FL", "FR", "RL", "RR" };
    for (int i = 0; i < 4; ++i) {
        float degC = (d->wheels[i].temperature[1] > 0.0f)
            ? (d->wheels[i].temperature[1] - 273.15f) : 0.0f;
        // Racing tyres run ~70-115C; grey = no telemetry yet.
        ImU32 col = IM_COL32(90, 90, 95, 255);          // no data
        if (degC >= 70.0f && degC < 90.0f)  col = IM_COL32(80, 150, 255, 255);  // cold
        else if (degC >= 90.0f && degC < 100.0f) col = IM_COL32(90, 200, 120, 255); // ok
        else if (degC >= 100.0f && degC < 110.0f) col = IM_COL32(240, 190, 60, 255); // warm
        else if (degC >= 110.0f) col = IM_COL32(255, 110, 60, 255);            // hot
        ImGui::SetCursorScreenPos(dot);
        ImGui::InvisibleButton((std::string("##tire") + corner[i]).c_str(), ImVec2(13, 13));
        if (ImGui::IsItemHovered()) {
            ImGui::BeginTooltip();
            ImGui::Text("%s: %.0f\xC2\xB0" "C  %.1f kPa  wear %d%%",
                        corner[i], degC, d->wheels[i].pressure,
                        static_cast<int>(d->wheels[i].wear * 100.0f));
            ImGui::EndTooltip();
        }
        p.dl->AddCircleFilled(dot, 5.0f, col, 16);
        dot.x += 13.0f;
    }
    if (telFont) ImGui::PopFont();

    endOverlayPanel();
}

void MainOverlay::renderOverlayWindow() {
    ImGui::Text("Status Overlay Settings");
    ImGui::Separator();

    ImGui::SetNextItemWidth(120);
    ImGui::SliderFloat("Opacity", &overlayCfg_.bgAlpha, 0.2f, 1.0f, "%.2f");
    ImGui::Checkbox("Show Telemetry", &overlayCfg_.showTelemetry);

    ImGui::SetNextItemWidth(100);
    ImGui::DragFloat("Pos X", &overlayCfg_.posX, 1.0f, 0.0f, 3000.0f, "%.0f");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(100);
    ImGui::DragFloat("Pos Y", &overlayCfg_.posY, 1.0f, 0.0f, 3000.0f, "%.0f");
}
