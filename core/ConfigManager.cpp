#include "ConfigManager.h"
#include <fstream>
#include <iostream>
#include <stdexcept>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace {

bool writeFileAtomically(const std::string& path, const std::string& contents) {
    const std::string tempPath = path + ".tmp";
    {
        std::ofstream file(tempPath, std::ios::binary | std::ios::trunc);
        if (!file.is_open()) return false;
        file.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        file.flush();
        if (!file.good()) {
            file.close();
            DeleteFileA(tempPath.c_str());
            return false;
        }
        file.close();
        if (file.fail()) {
            DeleteFileA(tempPath.c_str());
            return false;
        }
    }

    if (!MoveFileExA(tempPath.c_str(), path.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileA(tempPath.c_str());
        return false;
    }
    return true;
}

} // namespace

ConfigManager::ConfigManager(const std::string& path) : path_(path) {}

bool ConfigManager::load() {
    std::ifstream f(path_);
    if (!f.is_open()) {
        std::cerr << "[Config] Could not find " << path_ << ", using defaults\n";
        return false;
    }
    const AppConfig previous = config_;
    try {
        nlohmann::json j;
        f >> j;
        if (f.bad())
            throw std::runtime_error("I/O error while reading configuration");
        if (!j.is_object())
            throw std::runtime_error("configuration root must be a JSON object");
        fromJson(j);
    } catch (const std::exception& e) {
        config_ = previous;
        std::cerr << "[Config] Error reading config: " << e.what() << "\n";
        return false;
    }
    markSaved();
    return true;
}

bool ConfigManager::save() {
    const std::string dump = toJson().dump(4);
    if (!writeFileAtomically(path_, dump)) {
        std::cerr << "[Config] Could not safely write " << path_ << "\n";
        return false;
    }
    lastSavedDump_ = dump;
    return true;
}

bool ConfigManager::saveIfDirty() {
    std::string dump = toJson().dump(4);
    if (dump == lastSavedDump_) return false;
    if (!writeFileAtomically(path_, dump)) {
        std::cerr << "[Config] Could not safely write " << path_ << "\n";
        return false;
    }
    lastSavedDump_ = std::move(dump);
    return true;
}

void ConfigManager::markSaved() {
    lastSavedDump_ = toJson().dump(4);
}

void ConfigManager::setFavoriteDrivers(const std::set<int>& ids) {
    config_.favoriteDrivers = ids;
    save();
}

void ConfigManager::toggleFavorite(int driverId) {
    auto& favs = config_.favoriteDrivers;
    if (favs.contains(driverId))
        favs.erase(driverId);
    else
        favs.insert(driverId);
    save();
}

nlohmann::json ConfigManager::toJson() const {
    nlohmann::json j;
    j["data_source"] = config_.dataSource;
    j["driver_autopilot"]["enabled"] = config_.driverAutopilotEnabled;
    j["driver_autopilot"]["switch_interval"] = config_.driverAutopilotInterval;
    j["driver_autopilot"]["accident_focus_enabled"] = config_.accidentFocusEnabled;
    j["driver_autopilot"]["accident_hold_duration"] = config_.accidentHoldDuration;
    j["driver_autopilot"]["mode"] = static_cast<int>(config_.autopilotMode);
    j["camera_autopilot"]["enabled"] = config_.cameraAutopilotEnabled;
    j["camera_autopilot"]["switch_interval"] = config_.cameraAutopilotInterval;
    j["camera_autopilot"]["min_switch_cooldown"] = config_.cameraMinSwitchCooldown;
    j["favorite_drivers"] = std::vector<int>(config_.favoriteDrivers.begin(), config_.favoriteDrivers.end());
    std::vector<int> enabledClassIds;
    for (Category c : config_.enabledClasses)
        enabledClassIds.push_back(static_cast<int>(c));
    j["enabled_classes"] = enabledClassIds;
    j["custom_weights"] = {
        {"proximity", config_.customWeights.proximity},
        {"position", config_.customWeights.position},
        {"pace", config_.customWeights.pace},
        {"battle", config_.customWeights.battle},
        {"overtake", config_.customWeights.overtake},
        {"fuel", config_.customWeights.fuel},
        {"consistency", config_.customWeights.consistency},
        {"storyline", config_.customWeights.storyline},
        {"prediction", config_.customWeights.prediction},
        {"urgency", config_.customWeights.urgency},
        {"cluster", config_.customWeights.cluster},
        {"trending", config_.customWeights.trending},
        {"volatility", config_.customWeights.volatility},
        {"closing_laps", config_.customWeights.closingLaps},
        {"preferred", config_.customWeights.preferred},
    };
    j["udp"]["port"] = config_.udp.port;
    j["udp"]["address"] = config_.udp.address;
    j["shared_memory"]["name"] = config_.sharedMemory.name;
    j["rest"]["api_url"] = config_.rest.apiUrl;
    j["websocket"]["url"] = config_.websocket.url;

    // Replay config
    j["replay"]["enabled"] = config_.replay.enabled;
    j["replay"]["auto_replay_enabled"] = config_.replay.autoReplayEnabled;
    j["replay"]["show_accident_light"] = config_.replay.showAccidentLight;
    j["replay"]["show_accident_medium"] = config_.replay.showAccidentMedium;
    j["replay"]["show_accident_strong"] = config_.replay.showAccidentStrong;
    j["replay"]["show_accident_very_strong"] = config_.replay.showAccidentVeryStrong;
    j["replay"]["cooldown_seconds"] = config_.replay.cooldownSeconds;
    j["replay"]["delay_seconds"] = config_.replay.delaySeconds;
    j["replay"]["duration_seconds"] = config_.replay.durationSeconds;
    j["replay"]["offset_seconds"] = config_.replay.offsetSeconds;
    j["replay"]["max_queue_size"] = config_.replay.maxQueueSize;
    j["replay"]["max_replay_depth"] = config_.replay.maxReplayDepth;

    // UI window visibility
    j["ui"]["show_drivers"] = config_.ui.showDrivers;
    j["ui"]["show_incidents"] = config_.ui.showIncidents;
    j["ui"]["show_camera"] = config_.ui.showCamera;
    j["ui"]["show_autopilot"] = config_.ui.showAutopilot;
    j["ui"]["show_replay"] = config_.ui.showReplay;
    j["broadcast_overlays"] = {
        {"session", config_.broadcastOverlays.session},
        {"standings", config_.broadcastOverlays.standings},
        {"focused_driver", config_.broadcastOverlays.focusedDriver},
        {"air_status", config_.broadcastOverlays.airStatus},
        {"battle_graphic", config_.broadcastOverlays.battleGraphic},
        {"fastest_graphic", config_.broadcastOverlays.fastestGraphic},
        {"pit_graphic", config_.broadcastOverlays.pitGraphic},
        {"tower_mode", config_.broadcastOverlays.towerMode},
        {"autonomous_only", config_.broadcastOverlays.autonomousOnly},
        {"edit_layout", config_.broadcastOverlays.editLayout},
        {"always_on_top", config_.broadcastOverlays.alwaysOnTop},
        {"background_opacity", config_.broadcastOverlays.backgroundOpacity},
        {"on_camera_scale", config_.broadcastOverlays.onCameraScale},
        {"on_camera_opacity", config_.broadcastOverlays.onCameraOpacity}
    };

    return j;
}

void ConfigManager::fromJson(const nlohmann::json& j) {
    if (j.contains("data_source")) config_.dataSource = j["data_source"];
    if (j.contains("driver_autopilot")) {
        const auto& da = j["driver_autopilot"];
        if (!da.is_object()) throw std::runtime_error("\"driver_autopilot\" must be an object");
        if (da.contains("enabled")) config_.driverAutopilotEnabled = da["enabled"];
        if (da.contains("switch_interval")) config_.driverAutopilotInterval = da["switch_interval"];
        if (da.contains("accident_focus_enabled")) config_.accidentFocusEnabled = da["accident_focus_enabled"];
        if (da.contains("accident_hold_duration")) config_.accidentHoldDuration = da["accident_hold_duration"];
        if (da.contains("mode")) config_.autopilotMode = static_cast<AutopilotMode>(da["mode"].get<int>());
    }
    if (j.contains("camera_autopilot")) {
        const auto& ca = j["camera_autopilot"];
        if (!ca.is_object()) throw std::runtime_error("\"camera_autopilot\" must be an object");
        if (ca.contains("enabled")) config_.cameraAutopilotEnabled = ca["enabled"];
        if (ca.contains("switch_interval")) config_.cameraAutopilotInterval = ca["switch_interval"];
        if (ca.contains("min_switch_cooldown")) config_.cameraMinSwitchCooldown = ca["min_switch_cooldown"];
    }
    if (j.contains("favorite_drivers")) {
        if (!j["favorite_drivers"].is_array()) throw std::runtime_error("\"favorite_drivers\" must be an array");
        config_.favoriteDrivers.clear();
        for (const auto& id : j["favorite_drivers"])
            config_.favoriteDrivers.insert(id.get<int>());
    }
    if (j.contains("enabled_classes")) {
        if (!j["enabled_classes"].is_array()) throw std::runtime_error("\"enabled_classes\" must be an array");
        config_.enabledClasses.clear();
        for (const auto& c : j["enabled_classes"])
            config_.enabledClasses.insert(static_cast<Category>(c.get<int>()));
    }
    if (j.contains("custom_weights")) {
        const auto& cw = j["custom_weights"];
        if (!cw.is_object()) throw std::runtime_error("\"custom_weights\" must be an object");
        auto get = [&](const char* key, float def) { return cw.contains(key) ? cw[key].get<float>() : def; };
        config_.customWeights.proximity = get("proximity", 1.0f);
        config_.customWeights.position = get("position", 1.0f);
        config_.customWeights.pace = get("pace", 1.0f);
        config_.customWeights.battle = get("battle", 1.0f);
        config_.customWeights.overtake = get("overtake", 1.0f);
        config_.customWeights.fuel = get("fuel", 1.0f);
        config_.customWeights.consistency = get("consistency", 1.0f);
        config_.customWeights.storyline = get("storyline", 1.0f);
        config_.customWeights.prediction = get("prediction", 1.0f);
        config_.customWeights.urgency = get("urgency", 1.0f);
        config_.customWeights.cluster = get("cluster", 1.0f);
        config_.customWeights.trending = get("trending", 1.0f);
        config_.customWeights.volatility = get("volatility", 1.0f);
        config_.customWeights.closingLaps = get("closing_laps", 1.0f);
        config_.customWeights.preferred = get("preferred", 0.5f);
    }
    if (j.contains("udp")) {
        if (!j["udp"].is_object()) throw std::runtime_error("\"udp\" must be an object");
        if (j["udp"].contains("port")) config_.udp.port = j["udp"]["port"];
        if (j["udp"].contains("address")) config_.udp.address = j["udp"]["address"];
    }
    if (j.contains("shared_memory")) {
        if (!j["shared_memory"].is_object()) throw std::runtime_error("\"shared_memory\" must be an object");
        if (j["shared_memory"].contains("name")) config_.sharedMemory.name = j["shared_memory"]["name"];
    }
    if (j.contains("rest")) {
        if (!j["rest"].is_object()) throw std::runtime_error("\"rest\" must be an object");
        if (j["rest"].contains("api_url")) config_.rest.apiUrl = j["rest"]["api_url"];
    }
    if (j.contains("websocket")) {
        if (!j["websocket"].is_object()) throw std::runtime_error("\"websocket\" must be an object");
        if (j["websocket"].contains("url")) config_.websocket.url = j["websocket"]["url"];
    }

    if (j.contains("replay")) {
        const auto& r = j["replay"];
        if (!r.is_object()) throw std::runtime_error("\"replay\" must be an object");
        if (r.contains("enabled")) config_.replay.enabled = r["enabled"];
        if (r.contains("auto_replay_enabled")) config_.replay.autoReplayEnabled = r["auto_replay_enabled"];

        // Per-severity broadcast flags (new model). When absent, migrate the
        // legacy single replay_accident toggle into all four severities so an
        // old config.json keeps working. Legacy replay_mechanical has no
        // equivalent (MECHANICAL is no longer a public incident type) and is
        // silently dropped.
        const bool hasNew =
            r.contains("show_accident_light") ||
            r.contains("show_accident_medium") ||
            r.contains("show_accident_strong") ||
            r.contains("show_accident_very_strong");
        if (hasNew) {
            if (r.contains("show_accident_light"))       config_.replay.showAccidentLight = r["show_accident_light"];
            if (r.contains("show_accident_medium"))      config_.replay.showAccidentMedium = r["show_accident_medium"];
            if (r.contains("show_accident_strong"))      config_.replay.showAccidentStrong = r["show_accident_strong"];
            if (r.contains("show_accident_very_strong")) config_.replay.showAccidentVeryStrong = r["show_accident_very_strong"];
        } else if (r.contains("replay_accident")) {
            const bool v = r["replay_accident"];
            config_.replay.showAccidentLight = v;
            config_.replay.showAccidentMedium = v;
            config_.replay.showAccidentStrong = v;
            config_.replay.showAccidentVeryStrong = v;
        }
        if (r.contains("cooldown_seconds")) config_.replay.cooldownSeconds = r["cooldown_seconds"];
        if (r.contains("delay_seconds")) config_.replay.delaySeconds = r["delay_seconds"];
        if (r.contains("duration_seconds")) config_.replay.durationSeconds = r["duration_seconds"];
        if (r.contains("offset_seconds")) config_.replay.offsetSeconds = r["offset_seconds"];
        if (r.contains("max_queue_size")) config_.replay.maxQueueSize = r["max_queue_size"];
        if (r.contains("max_replay_depth")) config_.replay.maxReplayDepth = r["max_replay_depth"];
    }

    if (j.contains("broadcast_overlays")) {
        const auto& o = j["broadcast_overlays"];
        if (!o.is_object()) throw std::runtime_error("broadcast_overlays must be an object");
        if (o.contains("session")) config_.broadcastOverlays.session = o["session"];
        if (o.contains("standings")) config_.broadcastOverlays.standings = o["standings"];
        if (o.contains("focused_driver")) config_.broadcastOverlays.focusedDriver = o["focused_driver"];
        if (o.contains("air_status")) config_.broadcastOverlays.airStatus = o["air_status"];
        if (o.contains("battle_graphic")) config_.broadcastOverlays.battleGraphic = o["battle_graphic"];
        if (o.contains("fastest_graphic")) config_.broadcastOverlays.fastestGraphic = o["fastest_graphic"];
        if (o.contains("pit_graphic")) config_.broadcastOverlays.pitGraphic = o["pit_graphic"];
        if (o.contains("tower_mode")) {
            const int mode = o["tower_mode"].get<int>();
            config_.broadcastOverlays.towerMode = mode >= 0 && mode <= 3 ? mode : 0;
        }
        if (o.contains("autonomous_only")) config_.broadcastOverlays.autonomousOnly = o["autonomous_only"];
        if (o.contains("edit_layout")) config_.broadcastOverlays.editLayout = o["edit_layout"];
        if (o.contains("always_on_top")) config_.broadcastOverlays.alwaysOnTop = o["always_on_top"];
        if (o.contains("on_camera_scale") && o["on_camera_scale"].is_number_integer()) {
            const int scale = o["on_camera_scale"].get<int>();
            config_.broadcastOverlays.onCameraScale = scale >= 70 && scale <= 150 ? scale : 100;
        }
        if (o.contains("on_camera_opacity") && o["on_camera_opacity"].is_number_integer()) {
            const int opacity = o["on_camera_opacity"].get<int>();
            config_.broadcastOverlays.onCameraOpacity = opacity >= -1 && opacity <= 100 ? opacity : -1;
        }
        if (o.contains("background_opacity")) {
            const int opacity = o["background_opacity"].get<int>();
            config_.broadcastOverlays.backgroundOpacity = opacity >= 0 && opacity <= 100 ? opacity : 100;
        }
    }
    if (j.contains("ui")) {
        const auto& u = j["ui"];
        if (!u.is_object()) throw std::runtime_error("\"ui\" must be an object");
        if (u.contains("show_drivers")) config_.ui.showDrivers = u["show_drivers"];
        if (u.contains("show_incidents")) config_.ui.showIncidents = u["show_incidents"];
        if (u.contains("show_camera")) config_.ui.showCamera = u["show_camera"];
        if (u.contains("show_autopilot")) config_.ui.showAutopilot = u["show_autopilot"];
        if (u.contains("show_replay")) config_.ui.showReplay = u["show_replay"];
    }

}