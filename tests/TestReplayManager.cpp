#include <doctest/doctest.h>
#include "broadcast/ReplayManager.h"
#include "core/GameDataReader.h"

namespace {
class FakeReplayReader : public IGameDataReader {
public:
    std::optional<bool> active = false;
    bool applyToggle = true;
    int toggles = 0;
    bool connect() override { return true; }
    void disconnect() override {}
    bool isConnected() const override { return true; }
    std::string getSourceName() const override { return "fake"; }
    std::optional<GameState> poll() override { return std::nullopt; }
    bool sendCameraCommand(int, int) override { return true; }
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
