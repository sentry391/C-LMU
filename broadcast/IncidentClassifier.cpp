#include "IncidentClassifier.h"
#include "IncidentConfig.h"
#include "IncidentTracker.h"
#include "core/Utils.h"
#include <algorithm>
#include <cstdio>

namespace {

inline bool hasDetachedState(const DriverInfo& d) {
    if (d.hasDetachedParts) return true;
    for (bool w : d.wheelDetached) if (w) return true;
    return false;
}

inline uint8_t dentMaxOf(const DriverInfo& d) {
    uint8_t m = 0;
    for (uint8_t v : d.dentSeverity) if (v > m) m = v;
    return m;
}

const char* modifierName(IncidentType t) {
    switch (t) {
        case IncidentType::IMPACT:      return "Impact";
        case IncidentType::OFF_TRACK:   return "Off-track";
        case IncidentType::MECHANICAL:  return "Mechanical";
        case IncidentType::SPIN:        return "Spin";
        case IncidentType::DAMAGE:      return "Damage";
        case IncidentType::STOPPED:     return "Stopped";
        case IncidentType::WHEEL_LOCK:  return "Wheel-lock";
        default:                        return "";
    }
}

// Primary-priority rank is gone (L20): everything the pipeline emits is a
// single ACCIDENT category, so a rank-aware episode cooldown could never pick
// a "higher rank" re-emission; the cooldown below is pure time-gating.
inline bool containsType(const std::vector<IncidentType>& v, IncidentType t) {
    return std::find(v.begin(), v.end(), t) != v.end();
}

} // namespace

std::vector<Incident> IncidentClassifier::process(std::vector<Incident> raw, const GameState& state) {
    std::vector<Incident> out;
    if (raw.empty()) return out;

    std::unordered_map<int, const DriverInfo*> drivers;
    drivers.reserve(state.drivers.size());
    for (const auto& d : state.drivers)
        drivers.emplace(d.id, &d);

    // Group the raw events by driver (already per-driver from the detector loop,
    // but keep it deterministic and stable regardless of detector order).
    // stable_sort: equal driverIds keep the detectors' arrival order, so the
    // "first event" chosen as description source is reproducible.
    std::stable_sort(raw.begin(), raw.end(),
        [](const Incident& a, const Incident& b) { return a.driverId < b.driverId; });

    size_t i = 0;
    while (i < raw.size()) {
        const int id = raw[i].driverId;
        size_t j = i;
        while (j < raw.size() && raw[j].driverId == id) ++j;

        bool hasImpact = false, hasRawAccident = false, hasOffTrack = false;
        bool hasMechanical = false, hasSpin = false, hasDamage = false, hasStopped = false;
        bool hasWheelLock = false;
        bool isCarContact = false;   // impact correlated with another car (ContactDetector)
        float impactMag = 0.0f, impactTime = 0.0f, spinMag = 0.0f;
        Vector3 impactPos{};
        const Incident* src = nullptr;
        IncidentType srcType = IncidentType::UNKNOWN;

        for (size_t k = i; k < j; ++k) {
            const Incident& e = raw[k];
            switch (e.type) {
                case IncidentType::IMPACT:
                case IncidentType::ACCIDENT:
                    hasImpact = true;
                    if (!e.involvedDrivers.empty()) isCarContact = true;
                    if (e.type == IncidentType::ACCIDENT) hasRawAccident = true;
                    if (e.magnitude > impactMag) {
                        impactMag = e.magnitude;
                        if (lengthSq(e.worldPos) > 1.0f) impactPos = e.worldPos;
                    }
                    if (e.gameTime > impactTime) impactTime = e.gameTime;
                    if (e.type == IncidentType::ACCIDENT ||
                        (srcType != IncidentType::ACCIDENT && !src)) {
                        src = &e;
                        srcType = e.type;
                    }
                    break;
                case IncidentType::OFF_TRACK:
                    hasOffTrack = true;
                    if (!src) { src = &e; srcType = e.type; }
                    break;
                case IncidentType::MECHANICAL:
                    hasMechanical = true;
                    if (!src) { src = &e; srcType = e.type; }
                    break;
                case IncidentType::SPIN:
                    hasSpin = true;
                    spinMag = std::max(spinMag, e.magnitude);
                    if (!src) { src = &e; srcType = e.type; }
                    break;
                case IncidentType::DAMAGE:
                    hasDamage = true;
                    if (!src) { src = &e; srcType = e.type; }
                    break;
                case IncidentType::STOPPED:
                    hasStopped = true;
                    if (!src) { src = &e; srcType = e.type; }
                    break;
                case IncidentType::WHEEL_LOCK:
                    hasWheelLock = true;
                    if (!src) { src = &e; srcType = e.type; }
                    break;
                default:
                    break;
            }
        }

        const DriverInfo* d = nullptr;
        auto dit = drivers.find(id);
        if (dit != drivers.end()) d = dit->second;

        bool detachedState = d && hasDetachedState(*d);
        // Real CURRENT body damage (dent now, or detached parts) as opposed to
        // the session-aggregated impact sum, which is monotonic and stays huge
        // from any past impact (LMU SDK magnitudes reach hundreds).
        bool realBodyDamage = d && (dentMaxOf(*d) >= IncidentConfig::DamageDentSevere ||
                                    hasDetachedState(*d));
        bool stoppedState = hasStopped || (d && d->speed < IncidentConfig::StoppedSpeed &&
                                           !d->isPitting && d->status == DriverStatus::RUNNING);

        // -- ACCIDENT-only model --------------------------------------------------
        // Only ACCIDENT is ever surfaced to the outside world. Every detector
        // signal (impact, off-track, spin, mechanical, damage, stopped,
        // wheel-lock) is EVIDENCE that decides eligibility and severity; any
        // of them WITHOUT a real physical accident produces NOTHING.
        IncidentType primary = IncidentType::UNKNOWN;
        float mag = 0.0f;
        const char* ignoreReason = nullptr;

        if (hasImpact) {
            // A moderate spin is corroborating crash evidence when it occurs
            // in the same batch as a real impact. Keep this in the impact
            // branch: an else-if here would make the hasImpact arm unreachable.
            const bool spinCorroboratesImpact =
                hasSpin && spinMag >= IncidentConfig::SpinPrimaryMinMagnitude;
            bool eligible = hasRawAccident ||
                isCarContact ||
                impactMag >= static_cast<float>(IncidentConfig::ImpactLightMax) ||
                (impactMag >= static_cast<float>(IncidentConfig::ImpactMinMagnitude) &&
                 (realBodyDamage || stoppedState)) ||
                spinCorroboratesImpact;
            if (eligible) {
                primary = IncidentType::ACCIDENT;
                mag = spinCorroboratesImpact ? (std::max)(impactMag, spinMag) : impactMag;
            } else {
                ignoreReason = "LIGHT_IMPACT_WITHOUT_ADDITIONAL_EVIDENCE";
            }
        } else if (hasSpin && spinMag >= IncidentConfig::SpinPrimaryMinMagnitude &&
               spinMag >= IncidentConfig::SpinHighMinMagnitude && realBodyDamage) {
            // A spin that ends up with real crash evidence (body damage or
            // detached parts) is a crash into the environment; the SDK often
            // reports no raw impact magnitude for wall hits. A moderate spin
            // (half-spin, e.g. an over-rotation on a hairpin) is only promoted
            // to ACCIDENT when the same episode carries a real impact; a full
            // ~260 deg spin is unambiguous even with persistent body damage.
            primary = IncidentType::ACCIDENT;
            mag = spinMag;
        }

        if (primary == IncidentType::UNKNOWN) {
            if (!ignoreReason) {
                if (hasOffTrack)      ignoreReason = "OFFTRACK_WITHOUT_IMPACT";
                else if (hasMechanical) ignoreReason = "MECHANICAL_WITHOUT_IMPACT";
                else if (hasSpin)     ignoreReason = "SPIN_WITHOUT_IMPACT";
                else if (hasStopped)  ignoreReason = "STOPPED_WITHOUT_IMPACT";
                else                  ignoreReason = "NO_PRIMARY_EVENT";
            }
            // Logging hygiene (spec 5): [IGNORED] is written ONLY when a
            // genuinely new physical event (a NEW IMPACT) was discarded this
            // batch. Evidence without any impact (spin / damage / wheel-lock /
            // mechanical / stopped) is routine racing telemetry: silent by
            // default, full trace when LMU_DIAG_EVIDENCE is defined.
            const bool logIgnored =
#ifdef LMU_DIAG_EVIDENCE
                true;
#else
                hasImpact;
#endif
            if (logIgnored) {
                FILE* f = diagLogFileAppend();
                if (f) {
                    std::fprintf(f, "[IGNORED] Driver=%d Car=%d Reason=%s\n",
                        id, id, ignoreReason);
                    std::fclose(f);
                }
            }
            i = j;
            continue;
        }

        // Episode cooldown: with a single ACCIDENT category, emissions within
        // the window are held back so the same ongoing episode is not
        // re-reported every frame.
        auto eit = lastEmit_.find(id);
        if (eit != lastEmit_.end() &&
            (state.gameTime - eit->second.time) < IncidentConfig::EpisodeMinInterval) {
            i = j;
            continue;
        }

        Incident inc;
        inc.type = primary;
        inc.driverId = id;
        inc.gameTime = (impactTime > 0.0f) ? impactTime : (src ? src->gameTime : state.gameTime);
        inc.magnitude = mag;
        inc.active = true;
        inc.worldPos = (lengthSq(impactPos) > 1.0f) ? impactPos
                    : (d ? d->worldPos : (src ? src->worldPos : Vector3{}));

        // Internal evidence is kept as modifiers on the single ACCIDENT type.
        if (hasImpact)
            inc.modifiers.push_back(IncidentType::IMPACT);
        if (hasOffTrack)
            inc.modifiers.push_back(IncidentType::OFF_TRACK);
        if (hasMechanical)
            inc.modifiers.push_back(IncidentType::MECHANICAL);
        if (hasSpin)
            inc.modifiers.push_back(IncidentType::SPIN);
        if (hasDamage)
            inc.modifiers.push_back(IncidentType::DAMAGE);
        if (detachedState && !containsType(inc.modifiers, IncidentType::DAMAGE))
            inc.modifiers.push_back(IncidentType::DAMAGE);
        if (hasStopped)
            inc.modifiers.push_back(IncidentType::STOPPED);
        if (hasWheelLock)
            inc.modifiers.push_back(IncidentType::WHEEL_LOCK);

        std::string desc = "Accident";
        if (src && !src->description.empty() &&
            src->description.find("Accident") == std::string::npos) {
            desc += " (" + src->description + ")";
        }
        if (!inc.modifiers.empty()) {
            desc += " +";
            for (size_t k = 0; k < inc.modifiers.size(); ++k) {
                desc += " ";
                desc += modifierName(inc.modifiers[k]);
            }
        }
        inc.description = desc;

        // Score / severity / replay priority. Severity is magnitude-driven so
        // an ACCIDENT reads as ACCIDENT_LEVE/_MEDIO/_FUERTE/_MUY_FUERTE.
        auto res = scoreEngine_.evaluate(inc, d, state);
        inc.score = res.score;
        inc.severity = res.severity;
        inc.replayPriority = res.replayPriority;

        {
            FILE* f = diagLogFileAppend();
            if (f) {
                std::string ev;
                for (IncidentType m : inc.modifiers) {
                    ev += ev.empty() ? "" : " + ";
                    ev += modifierName(m);
                }
                if (ev.empty()) ev = "EVIDENCE";
                std::fprintf(f, "[ACCIDENT] Driver=%d Car=%d Severity=%s Evidence=%s\n",
                    id, id, IncidentTracker::severityName(res.severity),
                    ev.c_str());
                std::fclose(f);
            }
        }

        lastEmit_[id] = EmitStamp{state.gameTime};
        out.push_back(std::move(inc));
        i = j;
    }

    return out;
}