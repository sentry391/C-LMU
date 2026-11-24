#pragma once
#include "data/types.h"
#include "CarHistory.h"
#include "IncidentClassifier.h"
#include "IncidentScoreEngine.h"
#include "MultiCarDetector.h"
#include <unordered_map>
#include <vector>
#include <memory>

class IDetector;

class IncidentDetector {
public:
    IncidentDetector();
    ~IncidentDetector();

    std::vector<Incident> analyze(const GameState& state);

    void addDetector(std::unique_ptr<IDetector> detector);
    void invalidateHistory();

private:
    // Master activation gate (spec 2-6). Corrección de cabeceras oficiales:
    // el motor solo se activa cuando ScoringInfoV01::mGamePhase == 5 (Green flag),
    // tal y como documenta el SDK. NINGÚN otro valor activa la detección
    // (0-4 pre-sesión/parrilla/formation/countdown, 6 FCY/SC, 7 stopped,
    // 8 over, 9 paused).

    void resetDetectionState();

    std::unordered_map<int, CarHistory> history_;
    std::vector<std::unique_ptr<IDetector>> detectors_;
    int nextId_ = 1;
    float gameTime_ = 0.0f;

    // Green-flag transition state.
    int lastPhase_ = -1;       // mGamePhase of the previous analyze() (reset detection when it becomes 5)
    bool firstCall_ = true;    // first analyze() ever (primes the log)
    bool graceFrame_ = false;  // the transition frame: references only, no output

    IncidentClassifier classifier_;
    MultiCarDetector multiCar_;
};
