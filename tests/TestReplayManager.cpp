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
    std::string identity = "Alice";
    bool canFocusDriver(int, const std::string& expected = {}) const override {
        return expected.empty() || expected == identity;
    }
    std::string getDriverIdentity(int) const override { return identity; }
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

TEST_CASE("Replay diagnostics capture commands, state and visual markers locally") {
    namespace fs = std::filesystem;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto directory = fs::temp_directory_path() / ("clmu_replay_diag_test_" + std::to_string(stamp));
    REQUIRE(fs::create_directory(directory));
    struct Cleanup {
        fs::path directory;
        ~Cleanup() { std::error_code ec; fs::remove_all(directory, ec); }
    } cleanup{directory};
    FakeReplayReader reader;
    ReplayManager replay;
    replay.setReader(&reader);
    REQUIRE(replay.startDiagnostics(directory));
    CHECK(replay.diagnosticsActive());
    replay.triggerManualReplay(5, 7);
    replay.tick(1.1f, GameState{});
    replay.tick(0.2f, GameState{});
    replay.tick(0.2f, GameState{});
    replay.tick(0.2f, GameState{});
    replay.markDiagnostic(true);
    replay.stopDiagnostics();
    CHECK_FALSE(replay.diagnosticsActive());
    CHECK(replay.diagnosticsStatus().find("Saved: ") == 0);
    size_t count = 0;
    for (const auto& file : fs::directory_iterator(directory)) {
        ++count;
        std::ifstream in(file.path());
        const std::string contents((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        CHECK(contents.find("request_source\tmanual_rewind") != std::string::npos);
        CHECK(contents.find("effective_lead_in_s\t\t0.000") != std::string::npos);
        CHECK(contents.find("query_replay\tlive") != std::string::npos);
        CHECK(contents.find("toggle_to_replay\tok") != std::string::npos);
        CHECK(contents.find("seek\tok") != std::string::npos);
        CHECK(contents.find("focus_driver\tok") != std::string::npos);
        CHECK(contents.find("replay_camera\tok") != std::string::npos);
        CHECK(contents.find("visual_observation\tok") != std::string::npos);
        CHECK(contents.find("\tstop\t") != std::string::npos);
    }
    CHECK(count == 1);
}

TEST_CASE("Replay request source distinguishes automatic, selected and repeat") {
    FakeReplayReader reader;
    ReplayManager replay;
    replay.setReader(&reader);
    ReplayIncidentEvent automatic;
    automatic.driverId = 7;
    automatic.gameTime = 100.0f;
    replay.queueIncident(automatic);
    replay.tick(0.1f, GameState{});
    REQUIRE(replay.getCurrentEvent());
    CHECK(replay.getCurrentEvent()->origin == ReplayRequestOrigin::AutomaticIncident);
    // Replace the automatic replay with a manually selected incident.
    replay.triggerIncidentReplay(8, 95.0f);
    replay.tick(0.6f, GameState{});
    REQUIRE(replay.getCurrentEvent());
    CHECK(replay.getCurrentEvent()->origin == ReplayRequestOrigin::SelectedIncident);
    replay.repeatLastManualReplay();
    replay.tick(0.6f, GameState{});
    REQUIRE(replay.getCurrentEvent());
    CHECK(replay.getCurrentEvent()->origin == ReplayRequestOrigin::RepeatLast);
    CHECK(replay.getCurrentEvent()->applyLeadIn);
    CHECK(replay.getCurrentEvent()->gameTime == doctest::Approx(95.0f));
}

TEST_CASE("Replay revalidates the original driver identity after activation") {
    FakeReplayReader reader;
    ReplayManager replay;
    replay.setReader(&reader);
    replay.triggerIncidentReplay(7,100.0f,4,"Alice");
    replay.tick(1.1f, GameState{});
    replay.tick(0.2f, GameState{});
    REQUIRE(replay.getState()==ReplayState::FOCUSING);
    reader.identity="Bob";
    replay.tick(0.2f, GameState{});
    CHECK(reader.focusCalls==0);
    CHECK(reader.cameraCalls==0);
    CHECK(replay.getState()==ReplayState::FOCUSING);
    reader.identity="Alice";
    replay.tick(0.6f, GameState{});
    CHECK(reader.focusCalls==1);
}
TEST_CASE("Selected historical incident refuses reused slot") {
    FakeReplayReader reader;
    reader.identity="Bob";
    ReplayManager replay;
    replay.setReader(&reader);
    replay.triggerIncidentReplay(7,100.0f,4,"Alice");
    CHECK(replay.getState()==ReplayState::IDLE);
    CHECK(reader.toggles==0);
}
TEST_CASE("Manual rewind without a particular driver can be repeated") {
    FakeReplayReader reader;
    ReplayManager replay;
    replay.setReader(&reader);
    replay.triggerManualReplay(5);
    CHECK(replay.hasLastManualReplay());
    REQUIRE(replay.getCurrentEvent());
    CHECK(replay.getCurrentEvent()->driverId==-1);
}


#include "broadcast/AutomaticReplayGuard.h"
TEST_CASE("Automatic replay guard suppresses repeated accidents until observed recovery") {
    AutomaticReplayGuard guard;
    GameState s; s.gameTime=100; s.trackName="Spa"; s.session="Race";
    DriverInfo d;d.id=32;d.name="Driver";d.status=DriverStatus::RUNNING;d.speed=0;
    s.drivers={d};
    Incident inc;inc.driverId=32;inc.type=IncidentType::ACCIDENT;inc.gameTime=100;
    guard.observe(s);CHECK(guard.allowAndRemember(inc,s));
    for (int i=1;i<=3;++i) {
        guard.interruptRecovery();
        s.gameTime=100+14*i;inc.gameTime=s.gameTime;
        s.incidentDiscontinuity=true;guard.observe(s);s.incidentDiscontinuity=false;
        CHECK_FALSE(guard.allowAndRemember(inc,s));
    }
    s.drivers[0].speed=70;s.gameTime=150;guard.observe(s);
    s.gameTime=165;guard.observe(s); // no recovery across an unobserved gap
    CHECK_FALSE(guard.allowAndRemember(inc,s));
    for (int i=1;i<=20;++i) {s.gameTime=165+i*0.125f;guard.observe(s);}
    CHECK(guard.allowAndRemember(inc,s));
}
TEST_CASE("Automatic replay guard preserves new occupants, sessions and other accident participants") {
    AutomaticReplayGuard guard;
    GameState s;s.gameTime=100;s.trackName="Spa";s.session="Race";
    DriverInfo a,b;a.id=32;a.name="A";b.id=33;b.name="B";
    s.drivers={a,b};guard.observe(s);
    Incident inc;inc.driverId=32;CHECK(guard.allowAndRemember(inc,s));
    CHECK_FALSE(guard.allowAndRemember(inc,s));
    inc.involvedDrivers={33};CHECK(guard.allowAndRemember(inc,s));
    CHECK_FALSE(guard.allowAndRemember(inc,s));
    inc.involvedDrivers.clear();inc.driverId=33;CHECK_FALSE(guard.allowAndRemember(inc,s));
    s.drivers[1].name="C";guard.observe(s);CHECK(guard.allowAndRemember(inc,s));
    s.gameTime=1;guard.observe(s);CHECK(guard.allowAndRemember(inc,s));
    s.slotResets={33};guard.observe(s);CHECK(guard.allowAndRemember(inc,s));
}
