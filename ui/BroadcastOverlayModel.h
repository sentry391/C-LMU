#pragma once
#include "core/Standings.h"
#include <algorithm>
#include <cstdio>

namespace broadcast_overlay {
// Logical pixels before monitor DPI scaling; the bar uses a fixed aspect
// ratio, independent of the legacy saved window dimensions.
inline float cameraScale(int percent) {
    return static_cast<float>(std::clamp(percent,70,150))/100.0f;
}
inline int cameraOpacity(int own,int global) {
    return std::clamp(own<0?global:own,0,100);
}
inline constexpr float CameraBarWidth=1100.0f;
inline constexpr float CameraBarHeight=120.0f;

// Only the managed replay state machine is authoritative here. SEEKING
// starts after confirmed activation; COOLDOWN follows confirmed return.
enum class AirStatus { Hidden, Live, Replay, Transition, Preview };
inline AirStatus airStatus(bool enabled, ReplayState replayState, bool fresh, bool editing) {
    if (!enabled) return AirStatus::Hidden;
    switch (replayState) {
        case ReplayState::SEEKING:
        case ReplayState::FOCUSING:
        case ReplayState::FOCUSING_CAMERA:
        case ReplayState::PLAYING:
            return AirStatus::Replay;
        case ReplayState::ENTERING_REPLAY:
        case ReplayState::RETURNING_TO_LIVE:
            return AirStatus::Transition;
        case ReplayState::IDLE:
        case ReplayState::COOLDOWN:
            if (fresh) return AirStatus::Live;
            return editing ? AirStatus::Preview : AirStatus::Hidden;
    }
    return AirStatus::Hidden;
}

inline bool visible(bool enabled, bool autonomousOnly, bool autonomous,
                    bool replay, bool fresh) {
    return enabled && fresh && !replay && (!autonomousOnly || autonomous);
}

// Layout mode permits positioning enabled panels without a live session.
// Replay remains an absolute gate; stale data is never rendered as live.
inline bool showPanel(bool enabled, bool autonomousOnly, bool autonomous,
                      bool replay, bool fresh, bool editing) {
    return enabled && !replay && (editing || visible(enabled, autonomousOnly, autonomous, replay, fresh));
}

inline std::vector<DriverInfo> leaders(std::vector<DriverInfo> rows, std::size_t limit = 5) {
    rows.erase(std::remove_if(rows.begin(), rows.end(), [](const DriverInfo& d) {
        return d.position <= 0 || d.name.empty();
    }), rows.end());
    standings::sort(rows, standings::Column::Position, true, false);
    if (rows.size() > limit) rows.resize(limit);
    return rows;
}
inline std::string leaderGap(const DriverInfo& d) {
    if (d.position == 1) return "LEADER";
    const auto gap = standings::gapKey(d, true);
    if (!gap) return {};
    char buf[32];
    if (gap->first > 0) std::snprintf(buf, sizeof(buf), "+%dL", gap->first);
    else std::snprintf(buf, sizeof(buf), "+%.1fs", gap->second);
    return buf;
}
// This presentation layer does not change the underlying classification.
enum class TowerMode { Classes, Overall, Rotate, FocusedClass };
inline TowerMode towerMode(int value) {
    return value >= 0 && value <= 3 ? static_cast<TowerMode>(value) : TowerMode::Classes;
}
struct TowerGroup {
    Category category = Category::UNKNOWN; // UNKNOWN means overall, not a fabricated class
    std::vector<DriverInfo> rows;
};
inline std::vector<TowerGroup> classLeaders(const std::vector<DriverInfo>& all,
                                           std::size_t limit = 5) {
    auto ranked = all;
    standings::assignClassPositions(ranked);
    std::vector<TowerGroup> groups;
    for (Category cat : {Category::HYPERCAR, Category::LMP2, Category::LMP3,
                         Category::LMGT3, Category::LMGTE, Category::IC}) {
        std::vector<DriverInfo> rows;
        for (const auto& d : ranked)
            if (d.category == cat && d.positionClass > 0) rows.push_back(d);
        rows = leaders(std::move(rows), limit);
        if (!rows.empty()) groups.push_back({cat, std::move(rows)});
    }
    return groups;
}
inline std::vector<TowerGroup> towerGroups(const std::vector<DriverInfo>& all,
                                          TowerMode mode, Category focused, std::size_t rotation) {
    auto overall = [&]() -> std::vector<TowerGroup> {
        auto rows = leaders(all);
        if (rows.empty()) return {};
        return {{Category::UNKNOWN, std::move(rows)}};
    };
    if (mode == TowerMode::Overall) return overall();
    auto groups = classLeaders(all);
    if (groups.empty()) return overall();
    if (mode == TowerMode::Rotate) return {groups[rotation % groups.size()]};
    if (mode == TowerMode::FocusedClass) {
        for (const auto& group : groups)
            if (group.category == focused) return {group};
        return {}; // never silently substitute a different class for a focused car
    }
    return groups;
}
inline std::optional<int> overallLapDeficit(const DriverInfo& d) {
    if (d.position == 1) return 0;
    if (d.lapsBehindLeader && *d.lapsBehindLeader >= 0) return d.lapsBehindLeader;
    return std::nullopt;
}
inline std::optional<float> overallSeconds(const DriverInfo& d) {
    if (d.position == 1) return 0.0f;
    if (d.hasGapLeader && std::isfinite(d.gapLeader) && d.gapLeader >= 0) return d.gapLeader;
    return std::nullopt;
}
inline const DriverInfo* classLeader(const std::vector<DriverInfo>& rows, Category cat) {
    if (cat == Category::UNKNOWN) return nullptr;
    const DriverInfo* result = nullptr;
    for (const auto& d : rows)
        if (d.category == cat && d.position > 0 && (!result || d.position < result->position))
            result = &d;
    return result;
}
inline std::string classGap(const DriverInfo& d, const DriverInfo* leader) {
    if (!leader || d.category == Category::UNKNOWN || d.category != leader->category ||
        d.position <= 0 || leader->position <= 0 || d.position < leader->position) return {};
    if (d.id == leader->id && d.position == leader->position) return "LEADER";
    const auto a = overallLapDeficit(d), b = overallLapDeficit(*leader);
    if (!a || !b || *a < *b) return {};
    char buf[32];
    if (*a > *b) {
        std::snprintf(buf, sizeof(buf), "+%dL", *a - *b);
        return buf;
    }
    // Only subtract global gaps when both cars are on the overall leader's
    // lap. Lapped cars can have seconds expressed on a different basis.
    if (*a != 0) return {};
    const auto x = overallSeconds(d), y = overallSeconds(*leader);
    if (!x || !y || *x < *y) return {};
    std::snprintf(buf, sizeof(buf), "+%.1fs", *x - *y);
    return buf;
}
// Estimate the minimum tower height from actual row, title and table
// padding instead of assuming a fixed number of pixels per car.
inline float towerMinimumHeight(std::size_t groups, std::size_t rows, float line,
                                float itemSpacing, float cellPadding,
                                float windowPadding, float titleHeight) {
    const float bandHeight = line + 8.0f;
    const float rowHeight = bandHeight + 2.0f*cellPadding;
    return 2.0f*windowPadding + titleHeight + bandHeight + itemSpacing +
        static_cast<float>(groups)*(bandHeight+2.0f*itemSpacing+4.0f) +
        static_cast<float>(rows)*rowHeight + 12.0f;
}
inline bool sessionChanged(const std::string& oldTrack, const std::string& oldSession,
                           float oldTime, const GameState& state) {
    return oldTrack != state.trackName || oldSession != state.session ||
        !std::isfinite(state.gameTime) || state.gameTime < 0 ||
        state.gameTime + 1.0f < oldTime;
}
inline std::string remaining(float seconds) {
    if (!std::isfinite(seconds) || seconds <= 0 || seconds > 604800.0f) return {};
    const int total = static_cast<int>(seconds);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d", total / 3600, total / 60 % 60, total % 60);
    return buf;
}
}
