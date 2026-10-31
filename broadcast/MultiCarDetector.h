#pragma once
#include "data/types.h"
#include <vector>

// MultiCarDetector.
//
// Groups incidents that happened at nearly the same time AND close together in
// space into a single multi-car incident. Time-only grouping (previous v1) can
// merge two unrelated accidents in different sectors; adding a spatial
// proximity check avoids that. Groups are emitted as an INCIDENT of type
// MULTI_CAR with the involved drivers listed.
class MultiCarDetector {
public:
    MultiCarDetector() = default;

    // Groups a batch of per-car incidents into multi-car incidents.
    std::vector<Incident> group(std::vector<Incident> incidents) const;
};
