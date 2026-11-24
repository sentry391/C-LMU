#include <doctest/doctest.h>
#include "broadcast/ReplayManager.h"
#include "core/GameDataReader.h"
#include "core/CameraSystem.h"

namespace {
class FakeReplayReader : public IGameDataReader {
public:
    std::optional<bool> active = false;
    bool applyToggle = true;
    int toggles = 0;
    bool focusOk = true;
    bool cameraOk = true;
    int focusCalls = 0;
    int cameraCalls = 0;
    bool connect() override { return true; }
    void disconnect() override {}
    bool isConnected() const override { return true; }
    std::string getSourceName() const override { return "fake"; }
    std::optional<GameState> poll() override { return std::nullopt; }
    bool sendCameraCommand(int, int) override { ++cameraCalls; return cameraOk; }
    bool focusDriver(int) override { ++focusCalls; return focusOk; }
    bool supportsReplay() const override { return true; }
    std::optional<bool> queryReplayActive() override { return active; }
    bool toggleReplayMode() override {
        ++toggles;
        if (applyToggle && active.has_value()) active = !*active;
        return applyToggle;
    }
    bool setReplayTime(float) override { return true; }
};
}

TEST_CASE("Replay activation never toggles an unknown game state") {
    FakeReplayReader reader;
    reader.active.reset();
    ReplayManager replay;
    replay.setReader(&reader);
    replay.triggerManualReplay(5, 7);
    replay.tick(1.1f, GameState{});
    CHECK(reader.toggles == 0);
    CHECK(replay.getState() == ReplayState::ENTERING_REPLAY);
    reader.active = false;
    replay.tick(1.1f, GameState{});
    CHECK(reader.toggles == 1);
    CHECK(replay.getState() == ReplayState::SEEKING);
}

TEST_CASE("Replay recovery requires confirmed live state even after repeated failures") {
    FakeReplayReader reader;
    reader.active = true;
    ReplayManager replay;
    replay.setReader(&reader);
    replay.triggerManualReplay(5, 7);
    replay.tick(1.1f, GameState{});
    REQUIRE(replay.getState() == ReplayState::SEEKING);
    replay.abortReplay();
    reader.active.reset();
    for (int i = 0; i < 6; ++i) replay.tick(2.1f, GameState{});
    CHECK(reader.toggles == 0);
    CHECK(replay.getState() == ReplayState::RETURNING_TO_LIVE);
    reader.active = true;
    replay.tick(2.1f, GameState{});
    CHECK(reader.toggles == 1);
    CHECK(replay.getState() == ReplayState::RETURNING_TO_LIVE);
    replay.tick(2.1f, GameState{});
    CHECK(replay.getState() == ReplayState::COOLDOWN);
}

TEST_CASE("Disabling replay still completes return to live") {
    FakeReplayReader reader;
    reader.active = true;
    ReplayManager replay;
    replay.setReader(&reader);
    replay.triggerManualReplay(5, 7);
    replay.tick(1.1f, GameState{});
    replay.setEnabled(false);
    replay.tick(0.6f, GameState{});
    CHECK(reader.toggles == 1);
    CHECK(replay.getState() == ReplayState::RETURNING_TO_LIVE);
    replay.tick(0.6f, GameState{});
    CHECK(replay.getState() == ReplayState::COOLDOWN);
    replay.tick(0.1f, GameState{});
    CHECK(replay.getState() == ReplayState::IDLE);
}

TEST_CASE("Manual replacement waits until live mode is confirmed") {
    FakeReplayReader reader;
    reader.active = true;
    ReplayManager replay;
    replay.setReader(&reader);
    replay.triggerManualReplay(5, 7);
    replay.tick(1.1f, GameState{});
    replay.triggerManualReplay(10, 9);
    CHECK(replay.getState() == ReplayState::RETURNING_TO_LIVE);
    replay.tick(0.6f, GameState{});
    CHECK(replay.getState() == ReplayState::RETURNING_TO_LIVE);
    replay.tick(0.6f, GameState{});
    CHECK(replay.getState() == ReplayState::ENTERING_REPLAY);
    REQUIRE(replay.getCurrentEvent());
    CHECK(replay.getCurrentEvent()->driverId == 9);
}

TEST_CASE("Replay waits for successful focus and camera commands") {
    FakeReplayReader reader;
    reader.focusOk = false;
    reader.cameraOk = false;
    CameraSystem cameras;
    cameras.setReader(&reader);
    ReplayManager replay;
    replay.setReader(&reader);
    replay.setCameraSystem(&cameras);
    replay.triggerManualReplay(5, 7);
    replay.tick(1.1f, GameState{});
    replay.tick(0.2f, GameState{});
    REQUIRE(replay.getState() == ReplayState::FOCUSING);
    replay.tick(0.2f, GameState{});
    CHECK(reader.focusCalls == 1);
    CHECK(replay.getState() == ReplayState::FOCUSING);
    replay.tick(0.2f, GameState{});
    CHECK(reader.focusCalls == 1);
    reader.focusOk = true;
    replay.tick(0.4f, GameState{});
    REQUIRE(replay.getState() == ReplayState::FOCUSING_CAMERA);
    replay.tick(0.2f, GameState{});
    CHECK(reader.cameraCalls == 1);
    CHECK(replay.getState() == ReplayState::FOCUSING_CAMERA);
    reader.cameraOk = true;
    replay.tick(0.6f, GameState{});
    CHECK(reader.cameraCalls == 2);
    CHECK(replay.getState() == ReplayState::PLAYING);
    CHECK(replay.getTimer() == 0.0f);
}

TEST_CASE("Replay camera refresh bypasses cached camera selection") {
    FakeReplayReader reader;
    CameraSystem cameras;
    cameras.setReader(&reader);
    CameraDef camera;
    camera.id = 4;
    REQUIRE(cameras.applyCamera(camera, 7));
    CHECK(reader.cameraCalls == 1);
    ReplayManager replay;
    replay.setReader(&reader);
    replay.setCameraSystem(&cameras);
    replay.triggerManualReplay(5, 7, 4);
    replay.tick(1.1f, GameState{});
    replay.tick(0.2f, GameState{});
    replay.tick(0.2f, GameState{});
    replay.tick(0.2f, GameState{});
    REQUIRE(replay.getState() == ReplayState::PLAYING);
    CHECK(reader.cameraCalls == 2);
    replay.tick(2.1f, GameState{});
    CHECK(reader.cameraCalls == 3);
    CHECK(replay.getState() == ReplayState::PLAYING);
    replay.abortReplay();
    replay.tick(0.6f, GameState{});
    replay.tick(0.6f, GameState{});
    CHECK(replay.getState() == ReplayState::COOLDOWN);
    CHECK(cameras.getCurrentDriverId() == -1);
    REQUIRE(cameras.applyCamera(camera, 7));
    CHECK(reader.cameraCalls == 4);
}

TEST_CASE("Repeated camera failure ends startup instead of entering PLAYING") {
    FakeReplayReader reader;
    reader.cameraOk = false;
    ReplayManager replay;
    replay.setReader(&reader);
    replay.triggerManualReplay(5, 7);
    replay.tick(1.1f, GameState{});
    replay.tick(0.2f, GameState{});
    replay.tick(0.2f, GameState{});
    REQUIRE(replay.getState() == ReplayState::FOCUSING_CAMERA);
    for (int i = 0; i < 30 && replay.getState() == ReplayState::FOCUSING_CAMERA; ++i)
        replay.tick(0.6f, GameState{});
    CHECK(replay.getState() == ReplayState::RETURNING_TO_LIVE);
}
