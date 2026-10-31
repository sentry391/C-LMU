#pragma once

// Shared-memory ABI between LMU_Broadcast_Plugin (plugin/LMUBroadcastPlugin.cpp)
// and the external broadcast/overlay consumer that opens `Local\LMU_Broadcast_Damage`.
// Field names/order mirror the plugin-side usage; do not change without updating
// the consumer.

enum { PLUGIN_DAMAGE_ENTRIES = 128 };

// One vehicle damage slot. `mID` == -1 marks a free slot; the plugin re-uses a
// slot by `mID` (falling back to a linear search then the hash home) so a car
// collision never mixes two accumulators in one cell.
struct PluginDamageEntry {
    long mID;                        // vehicle slot id, -1 = free
    float mMaxImpactMagnitude;       // max single impact magnitude
    float mAccumulatedImpactMagnitude; // running sum of impact magnitudes
    unsigned char mDentSeverity[8];  // dent severity at 8 body locations
    bool mDetached;                  // any non-wheel part detached
};