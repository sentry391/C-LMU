#include <doctest/doctest.h>
#include "core/ConfigManager.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

namespace {

std::filesystem::path makeConfigTestPath() {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() /
        ("LMUBroadcast_ConfigManager_" + std::to_string(stamp) + ".json");
}

} // namespace

TEST_CASE("ConfigManager atomically saves and reloads configuration") {
    const auto path = makeConfigTestPath();

    ConfigManager source(path.string());
    source.get().dataSource = "shm";
    source.get().udp.port = 5607;

    CHECK(source.save());
    CHECK_FALSE(source.saveIfDirty());

    ConfigManager loaded(path.string());
    REQUIRE(loaded.load());
    CHECK(loaded.get().dataSource == "shm");
    CHECK(loaded.get().udp.port == 5607);

    std::filesystem::remove(path);
}

TEST_CASE("ConfigManager leaves current settings unchanged after malformed configuration") {
    const auto path = makeConfigTestPath();
    {
        std::ofstream file(path);
        REQUIRE(file.is_open());
        file << R"({"data_source":"shm","driver_autopilot":{"enabled":"not-a-boolean"}})";
    }

    ConfigManager config(path.string());
    CHECK_FALSE(config.load());
    CHECK(config.get().dataSource == "rest");
    CHECK(config.get().driverAutopilotEnabled);

    std::filesystem::remove(path);
}

TEST_CASE("ConfigManager does not mark a failed save as clean") {
    const auto path = makeConfigTestPath();
    const auto missingParent = path.parent_path() / (path.stem().string() + "_missing");
    const auto blockedPath = missingParent / path.filename();

    ConfigManager config(blockedPath.string());
    config.get().dataSource = "shm";

    CHECK_FALSE(config.saveIfDirty());

    std::filesystem::create_directories(missingParent);
    CHECK(config.saveIfDirty());
    CHECK(std::filesystem::exists(blockedPath));

    std::filesystem::remove_all(missingParent);
}


TEST_CASE("Broadcast overlays are opt-in and persist independent switches") {
    const auto path = makeConfigTestPath();
    ConfigManager source(path.string());
    CHECK_FALSE(source.get().broadcastOverlays.session);
    CHECK_FALSE(source.get().broadcastOverlays.standings);
    CHECK_FALSE(source.get().broadcastOverlays.focusedDriver);
    CHECK_FALSE(source.get().broadcastOverlays.airStatus);
    CHECK(source.get().broadcastOverlays.towerMode == 0);
    CHECK(source.get().broadcastOverlays.autonomousOnly);
    CHECK_FALSE(source.get().broadcastOverlays.editLayout);
    CHECK(source.get().broadcastOverlays.alwaysOnTop);
    CHECK(source.get().broadcastOverlays.backgroundOpacity == 100);
    CHECK(source.get().broadcastOverlays.onCameraScale == 100);
    CHECK(source.get().broadcastOverlays.onCameraOpacity == -1);
    source.get().broadcastOverlays.session = true;
    source.get().broadcastOverlays.focusedDriver = true;
    source.get().broadcastOverlays.airStatus = true;
    source.get().broadcastOverlays.towerMode = 2;
    source.get().broadcastOverlays.autonomousOnly = false;
    source.get().broadcastOverlays.editLayout = true;
    source.get().broadcastOverlays.alwaysOnTop = false;
    source.get().broadcastOverlays.backgroundOpacity = 37;
    source.get().broadcastOverlays.onCameraScale = 125;
    source.get().broadcastOverlays.onCameraOpacity = 0;
    REQUIRE(source.save());
    ConfigManager loaded(path.string());
    REQUIRE(loaded.load());
    CHECK(loaded.get().broadcastOverlays.session);
    CHECK_FALSE(loaded.get().broadcastOverlays.standings);
    CHECK(loaded.get().broadcastOverlays.focusedDriver);
    CHECK(loaded.get().broadcastOverlays.airStatus);
    CHECK(loaded.get().broadcastOverlays.towerMode == 2);
    CHECK_FALSE(loaded.get().broadcastOverlays.autonomousOnly);
    CHECK(loaded.get().broadcastOverlays.editLayout);
    CHECK_FALSE(loaded.get().broadcastOverlays.alwaysOnTop);
    CHECK(loaded.get().broadcastOverlays.backgroundOpacity == 37);
    CHECK(loaded.get().broadcastOverlays.onCameraScale == 125);
    CHECK(loaded.get().broadcastOverlays.onCameraOpacity == 0);
    std::filesystem::remove(path);
}


TEST_CASE("Optional event overlay switches default off and persist independently") {
    const auto path=makeConfigTestPath();
    ConfigManager source(path.string());
    auto& o=source.get().broadcastOverlays;
    CHECK_FALSE(o.battleGraphic); CHECK_FALSE(o.fastestGraphic); CHECK_FALSE(o.pitGraphic);
    o.battleGraphic=true; o.pitGraphic=true;
    REQUIRE(source.save());
    ConfigManager loaded(path.string()); REQUIRE(loaded.load());
    CHECK(loaded.get().broadcastOverlays.battleGraphic);
    CHECK_FALSE(loaded.get().broadcastOverlays.fastestGraphic);
    CHECK(loaded.get().broadcastOverlays.pitGraphic);
    std::filesystem::remove(path);
}


TEST_CASE("Broadcast opacity falls back to opaque for out of range configuration") {
    const auto path=makeConfigTestPath();
    ConfigManager source(path.string());
    source.get().broadcastOverlays.backgroundOpacity=150;
    REQUIRE(source.save());
    ConfigManager loaded(path.string());
    REQUIRE(loaded.load());
    CHECK(loaded.get().broadcastOverlays.backgroundOpacity==100);
    std::filesystem::remove(path);
}


TEST_CASE("Invalid On Camera settings restore safe defaults") {
    const auto path=makeConfigTestPath();
    ConfigManager source(path.string());
    source.get().broadcastOverlays.onCameraScale=250;
    source.get().broadcastOverlays.onCameraOpacity=-5;
    REQUIRE(source.save());
    ConfigManager loaded(path.string()); REQUIRE(loaded.load());
    CHECK(loaded.get().broadcastOverlays.onCameraScale==100);
    CHECK(loaded.get().broadcastOverlays.onCameraOpacity==-1);
    std::filesystem::remove(path);
}
