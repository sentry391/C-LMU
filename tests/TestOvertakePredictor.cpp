#include <doctest/doctest.h>
#include "broadcast/OvertakePredictor.h"

TEST_CASE("OvertakePredictor - empty history returns zero likelihood") {
    OvertakePredictor predictor;
    std::vector<DriverInfo> drivers;

    DriverInfo chaser, leader;
    chaser.id = 1;
    chaser.position = 2;
    chaser.gapLeader = 2.0f;
    leader.id = 2;
    leader.position = 1;
    leader.gapLeader = 0.0f;
    drivers.push_back(leader);
    drivers.push_back(chaser);

    auto pred = predictor.predictOvertake(1, 2, drivers);
    CHECK(pred.likelihood == 0.0f);
}

TEST_CASE("OvertakePredictor - slower chaser has low likelihood") {
    OvertakePredictor predictor;
    std::vector<DriverInfo> drivers;

    DriverInfo chaser, leader;
    chaser.id = 1;
    chaser.position = 2;
    chaser.gapLeader = 2.0f;
    leader.id = 2;
    leader.position = 1;
    leader.gapLeader = 0.0f;
    drivers.push_back(leader);
    drivers.push_back(chaser);

    // Chaser is slower: 95s vs 90s laps
    for (int i = 0; i < 5; ++i) {
        predictor.updateLapTime(1, 95.0f);
        predictor.updateLapTime(2, 90.0f);
    }

    auto pred = predictor.predictOvertake(1, 2, drivers);
    CHECK(pred.likelihood < 0.5f);
}

TEST_CASE("OvertakePredictor - faster chaser with small gap gets high likelihood") {
    OvertakePredictor predictor;
    std::vector<DriverInfo> drivers;

    DriverInfo chaser, leader;
    chaser.id = 1;
    chaser.position = 2;
    chaser.gapLeader = 1.0f;
    leader.id = 2;
    leader.position = 1;
    leader.gapLeader = 0.0f;
    drivers.push_back(leader);
    drivers.push_back(chaser);

    // Chaser is significantly faster
    for (int i = 0; i < 5; ++i) {
        predictor.updateLapTime(1, 88.0f);
        predictor.updateLapTime(2, 92.0f);
    }

    auto pred = predictor.predictOvertake(1, 2, drivers);
    CHECK(pred.likelihood > 0.5f);
}

TEST_CASE("OvertakePredictor - getAllPredictions filters low likelihood") {
    OvertakePredictor predictor;
    std::vector<DriverInfo> drivers;

    for (int i = 0; i < 5; ++i) {
        DriverInfo d;
        d.id = i + 1;
        d.position = i + 1;
        d.gapLeader = static_cast<float>(i);
        d.status = DriverStatus::RUNNING;
        d.isPitting = false;
        drivers.push_back(d);

        predictor.updateLapTime(i + 1, 90.0f + i * 5.0f);
    }

    auto preds = predictor.getAllPredictions(drivers);
    for (const auto& p : preds) {
        CHECK(p.likelihood >= 0.2f);
    }
}

TEST_CASE("OvertakePredictor - updateLapTime maintains fixed history size") {
    OvertakePredictor predictor;

    // Chaser: 5 slow laps then 5 fast laps (10 total -> history must be the
    // last 5, i.e. only the fast 90 s laps once MAX_LAP_HISTORY=5 kicks in).
    for (int i = 0; i < 5; ++i) predictor.updateLapTime(1, 100.0f);
    for (int i = 0; i < 5; ++i) predictor.updateLapTime(1, 90.0f);
    // Leader: steady 95 s laps.
    for (int i = 0; i < 5; ++i) predictor.updateLapTime(2, 95.0f);

    DriverInfo chaser, leader;
    chaser.id = 1; chaser.position = 1; chaser.gapLeader = 0.0f;
    chaser.status = DriverStatus::RUNNING; chaser.isPitting = false;
    leader.id = 2; leader.position = 2; leader.gapLeader = 3.0f;
    leader.status = DriverStatus::RUNNING; leader.isPitting = false;

    auto pred = predictor.predictOvertake(1, 2, {chaser, leader});
    // With the fixed-size history the chaser's pace is 90 s (not the 95 s
    // blended average of all 10 laps), a 5 s/lap advantage over the leader at a
    // 3 s gap -> imminent overtake. If the older 100 s laps leaked into the
    // history, paces would be equal and the prediction would collapse to 0.1.
    CHECK(pred.likelihood == doctest::Approx(0.9f));
    CHECK(pred.confidence == doctest::Approx(1.0f));
}
