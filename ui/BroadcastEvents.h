#pragma once
#include "BroadcastOverlayModel.h"
#include <map>

namespace broadcast_overlay {
struct BattleGraphic {
    DriverInfo ahead, behind;
    float gap = 0;
};
inline bool onTrack(const DriverInfo& d) {
    return d.status == DriverStatus::RUNNING && !d.isPitting && !d.inGarageStall;
}
// Class neighbours, not neighbouring cars on the road or mixed-class traffic.
// Use explicit same-lap deficits and a comparable interval only.
inline std::optional<BattleGraphic> battleForCamera(const std::vector<DriverInfo>& all, int focused) {
    if (focused < 0) return std::nullopt;
    auto ranked=all;
    standings::assignClassPositions(ranked);
    std::optional<BattleGraphic> best;
    for (const auto& a : ranked) {
        if (a.positionClass<=0 || a.category==Category::UNKNOWN || !onTrack(a) || a.name.empty()) continue;
        for (const auto& b : ranked) {
            if (a.id==b.id || (a.id!=focused && b.id!=focused) || a.category!=b.category ||
                b.positionClass!=a.positionClass+1 || b.position<=a.position || !onTrack(b) || b.name.empty()) continue;
            auto al=overallLapDeficit(a), bl=overallLapDeficit(b);
            if (!al || !bl || *al!=*bl) continue;
            std::optional<float> gap;
            if (b.position==a.position+1 && b.lapsBehindNext && *b.lapsBehindNext==0 &&
                b.hasGapNext && std::isfinite(b.gapNext) && b.gapNext>=0)
                gap=b.gapNext;
            else if (*al==0) {
                auto x=overallSeconds(a), y=overallSeconds(b);
                if (x && y && *y>=*x) gap=*y-*x;
            }
            if (!gap || *gap>2.0f) continue;
            if (!best || *gap<best->gap || (*gap==best->gap && a.position<best->ahead.position))
                best=BattleGraphic{a,b,*gap};
        }
    }
    return best;
}
inline std::optional<DriverInfo> pitForCamera(const std::vector<DriverInfo>& all,int focused) {
    for (const auto& d:all)
        if (focused>=0 && d.id==focused && !d.name.empty() && !d.inGarageStall &&
            d.status!=DriverStatus::DNF && d.status!=DriverStatus::DSQ &&
            (d.isPitting || d.status==DriverStatus::PIT)) return d;
    return std::nullopt;
}
inline bool validLap(float t) {return std::isfinite(t) && t>0 && t<86400;}
struct FastestGraphic {DriverInfo driver; float improvement=0;};
class FastestTracker {
    struct Previous { std::string name; Category category; float best; int laps; };
    std::map<int,Previous> previous_;
    std::map<Category,float> records_;
    std::string track_,session_;
    float time_=0;
    bool seeded_=false;
public:
    void reset() {previous_.clear();records_.clear();track_.clear();session_.clear();time_=0;seeded_=false;}
    std::optional<FastestGraphic> update(const GameState& state) {
        if (!std::isfinite(state.gameTime) || state.gameTime<0) {reset();return {};}
        if (!seeded_ || track_!=state.trackName || session_!=state.session || state.gameTime+1<time_) reset();
        track_=state.trackName;session_=state.session;time_=state.gameTime;
        std::map<Category,const DriverInfo*> current;
        std::map<int,Previous> next;
        for (const auto& d:state.drivers) {
            if (d.name.empty() || d.category==Category::UNKNOWN) continue;
            next.insert_or_assign(d.id,Previous{d.name,d.category,d.bestLapTime,d.lapsCompleted});
            if (!validLap(d.bestLapTime)) continue;
            auto it=current.find(d.category);
            if (it==current.end() || d.bestLapTime<it->second->bestLapTime)
                current[d.category]=&d;
        }
        std::optional<FastestGraphic> result;
        for (const auto& [cat,d]:current) {
            auto record=records_.find(cat);
            auto prev=previous_.find(d->id);
            // No alert for joining, session seed, slot reuse or a pre-existing
            // personal best. Require an observed lap completion and new record.
            if (seeded_ && record!=records_.end() && d->bestLapTime+0.001f<record->second &&
                prev!=previous_.end() && prev->second.name==d->name && prev->second.category==cat &&
                d->lapsCompleted>prev->second.laps &&
                (!validLap(prev->second.best) || d->bestLapTime+0.001f<prev->second.best)) {
                float gain=record->second-d->bestLapTime;
                if (!result || gain>result->improvement) result=FastestGraphic{*d,gain};
            }
            if (record==records_.end() || d->bestLapTime<record->second)
                records_[cat]=d->bestLapTime;
        }
        previous_=std::move(next);seeded_=true;return result;
    }
};
}
