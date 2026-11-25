#pragma once
#include "data/types.h"
#include <cmath>
#include <unordered_map>

// Editorial gate only: the incident detector and manual replay controls
// remain unchanged. A previously queued accident is one episode until
// its participant demonstrates sustained live recovery. This survives
// replay transitions and acquisition discontinuities.
class AutomaticReplayGuard {
    struct Episode {
        std::string name;
        float movingSince = -1;
        float lastSample = -1;
    };
    std::unordered_map<int,Episode> episodes_;
    std::string track_,session_;
    float lastTime_ = -1;
    static constexpr float RecoverySpeed = 30.0f; // km/h
    static constexpr float RecoverySeconds = 2.0f;
    static constexpr float MaxSampleGap = 0.5f;

    static const DriverInfo* find(const GameState& state,int id) {
        for (const auto& d:state.drivers) if (d.id==id) return &d;
        return nullptr;
    }
    bool blocked(const DriverInfo& d) const {
        const auto it=episodes_.find(d.id);
        return it!=episodes_.end() && it->second.name==d.name;
    }
    void mark(const DriverInfo& d) {
        if (!blocked(d)) episodes_.insert_or_assign(d.id,Episode{d.name});
    }
public:
    void reset() {episodes_.clear();track_.clear();session_.clear();lastTime_=-1;}
    // A replay or a gap in native samples must not count as recovery time.
    void interruptRecovery() {
        for (auto& [id,e]:episodes_) { e.movingSince=-1; e.lastSample=-1; }
    }
    void observe(const GameState& state) {
        if (!std::isfinite(state.gameTime) || state.gameTime<0) {interruptRecovery();return;}
        if (lastTime_>=0 && (state.gameTime+1<lastTime_ ||
            (!track_.empty() && !state.trackName.empty() && state.trackName!=track_) ||
            (!session_.empty() && !state.session.empty() && state.session!=session_))) reset();
        if (!state.trackName.empty()) track_=state.trackName;
        if (!state.session.empty()) session_=state.session;
        lastTime_=state.gameTime;
        if (state.incidentDiscontinuity) interruptRecovery();
        for (int id:state.slotResets) episodes_.erase(id);
        for (auto it=episodes_.begin();it!=episodes_.end();) {
            const auto* d=find(state,it->first);
            auto& e=it->second;
            if (d && !d->name.empty() && d->name!=e.name) {it=episodes_.erase(it);continue;}
            if (!d || d->name.empty() || !std::isfinite(d->speed) || d->speed<RecoverySpeed ||
                d->status!=DriverStatus::RUNNING || d->isPitting || d->inGarageStall) {
                e.movingSince=-1;e.lastSample=-1;++it;continue;
            }
            const float t=state.gameTime;
            if (e.lastSample<0 || t<e.lastSample || t-e.lastSample>MaxSampleGap) e.movingSince=t;
            e.lastSample=t;
            if (e.movingSince>=0 && t-e.movingSince>=RecoverySeconds) it=episodes_.erase(it);
            else ++it;
        }
    }
    // Call only for an eligible, verified automatic replay request.
    // A new participant in a genuine grouped accident remains eligible,
    // even if one participant has not recovered from an earlier crash.
    bool allowAndRemember(const Incident& inc,const GameState& state) {
        const auto* primary=find(state,inc.driverId);
        if (!primary || primary->name.empty()) return true; // original eligibility path
        bool fresh=!blocked(*primary);
        for (int id:inc.involvedDrivers) {
            const auto* d=find(state,id);
            if (d && !d->name.empty() && !blocked(*d)) fresh=true;
        }
        if (!fresh) return false;
        mark(*primary);
        for (int id:inc.involvedDrivers) {
            const auto* d=find(state,id);
            if (d && !d->name.empty()) mark(*d);
        }
        return true;
    }
};
