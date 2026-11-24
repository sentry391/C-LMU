#pragma once
#include "core/Standings.h"
#include <algorithm>
#include <cstdio>

namespace broadcast_overlay {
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
inline std::string remaining(float seconds) {
    if (!std::isfinite(seconds) || seconds <= 0 || seconds > 604800.0f) return {};
    const int total = static_cast<int>(seconds);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d", total / 3600, total / 60 % 60, total % 60);
    return buf;
}
}
