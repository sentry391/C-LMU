#include <doctest/doctest.h>
#include "broadcast/IncidentDetector.h"
#include "broadcast/ImpactDetector.h"
#include "broadcast/SuddenStopDetector.h"
#include "broadcast/IncidentConfig.h"

// Green-flag master gate tests (spec 2-6, 39, 40):
//  - NINGUNA fase que no sea 5 produce incidentes, con independencia de lo que
//    reporte el SDK (0-4 pre-sesión/parrilla/formation/countdown, 6 FCY/SC,
//    7 stopped, 8 over, 9 paused).
//  - El primer frame de verde es un "grace frame" solo de referencias: la
//    pipeline se ejecuta para sembrar estado, pero lo detectado se DESCARTÓ de
//    forma que un impacto latchado en pre-verde nunca sale retroactivamente.
//  - Corrección de cabeceras oficiales: mGamePhase == 6 (FCY/SC) NO abre el
//    motor; solo mGamePhase == 5 (Green flag) lo hace.

static std::vector<int> inactivePhases() {
    return {0, 1, 2, 3, 4, 6, 7, 8, 9}; // 6 = FCY/SC: NO abre el gate (solo 5 lo hace)
}

// IncidentDetector holds a vector of unique_ptr and declares its own
// destructor, so it is move-constructed only via guaranteed elision; never
// copy/move it. Setup is done through a reference helper instead.
static void setupDetector(IncidentDetector& det) {
    det.addDetector(std::make_unique<ImpactDetector>());
    det.addDetector(std::make_unique<SuddenStopDetector>());
}

// A guaranteed-detectable crash frame (heavy impact + damage).
static void crashDriver(GameState& st) {
    DriverInfo d;
    d.id = 1;
    d.speed = 5.0f;
    d.lapsCompleted = 2;
    d.lapDistance = 1000.0f;
    d.status = DriverStatus::RUNNING;
    d.hasImpact = true;
    d.lastImpactET = st.gameTime - 0.1;
    d.lastImpactMagnitude = 1.5;
    d.damageAccumulatedImpact = 1.5;
    st.drivers.push_back(d);
}

TEST_CASE("GreenFlag - every non-green phase produces zero incidents") {
    for (int phase : inactivePhases()) {
        CAPTURE(phase);
        IncidentDetector det; setupDetector(det);
        GameState st;
        st.gameTime = 50.0f;
        st.gamePhase = phase;
        crashDriver(st);
        auto incs = det.analyze(st);
        CHECK(incs.empty());
    }
}

TEST_CASE("GreenFlag - safety car phase (6) produces zero incidents") {
    // Corrección de cabeceras oficiales: mGamePhase == 6 (FCY/SC) NO abre el
    // motor; solo mGamePhase == 5 (Green flag) lo hace. La detección está OFF
    // durante el coche de seguridad aunque la sesión siga activa.
    IncidentDetector det; setupDetector(det);
    GameState st;
    st.gameTime = 50.0f;
    st.gamePhase = 6;
    crashDriver(st);
    CHECK(det.analyze(st).empty());

    st.gameTime = 51.0f;
    st.drivers[0].lastImpactET = 50.9;
    CHECK(det.analyze(st).empty());
}

TEST_CASE("GreenFlag - first green frame is a grace frame (nothing emitted)") {
    IncidentDetector det; setupDetector(det);
    GameState st;
    st.gameTime = 10.0f;
    st.gamePhase = IncidentConfig::GreenFlagPhase;
    crashDriver(st);
    auto first = det.analyze(st); // green just opened: references only
    CHECK(first.empty());

    // A distinct impact on the next frame IS reported.
    st.drivers[0].lastImpactET = 10.2;
    st.gameTime = 10.4f;
    auto second = det.analyze(st);
    bool accident = false;
    for (const auto& inc : second)
        if (inc.type == IncidentType::ACCIDENT) accident = true;
    CHECK(accident);
}

TEST_CASE("GreenFlag - pre-green impacts are never reported retroactively") {
    IncidentDetector det; setupDetector(det);

    // Pre-green: a latched impact frame (engine OFF -> ignored, no state kept).
    GameState pre;
    pre.gameTime = 5.0f;
    pre.gamePhase = 3; // countdown
    crashDriver(pre);
    CHECK(det.analyze(pre).empty());

    // Green opens; the very first green frame is the grace frame.
    GameState goal = pre;
    goal.gamePhase = IncidentConfig::GreenFlagPhase;
    goal.gameTime = 6.0f;
    goal.drivers[0].lastImpactET = 5.95;
    auto first = det.analyze(goal);
    CHECK(first.empty());

    // Clean racing frames after green must NOT surface the old impact.
    goal.drivers[0].hasImpact = false;
    goal.drivers[0].damageAccumulatedImpact = 0.0;
    goal.drivers[0].speed = 180.0f;
    goal.drivers[0].lapDistance = 1500.0f;
    goal.gameTime = 7.0f;
    CHECK(det.analyze(goal).empty());
    goal.gameTime = 8.0f;
    CHECK(det.analyze(goal).empty());
}
