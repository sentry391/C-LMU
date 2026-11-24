#pragma once
#include "data/types.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <string_view>
#include <tuple>

namespace standings {
// Derive category rank from the overall classification, not input row order.
// Unknown class / unclassified cars have no rank. Equal positions share a rank.
inline void assignClassPositions(std::vector<DriverInfo>& drivers) {
    for (auto& d : drivers) {
        d.positionClass = 0;
        if (d.position <= 0 || d.category == Category::UNKNOWN) continue;
        d.positionClass = 1 + static_cast<int>(std::count_if(drivers.begin(), drivers.end(),
            [&](const DriverInfo& other) {
                return other.category == d.category && other.position > 0 &&
                    other.position < d.position;
            }));
    }
}

enum class Column : unsigned {
    Position = 1, Class, Number, Driver, Car, Best, Last, Gap, Interval,
    Laps, Pits, Speed, Fuel, Energy
};

template<typename T>
inline int compareOptional(const std::optional<T>& a, const std::optional<T>& b, bool asc) {
    if (a.has_value() != b.has_value()) return a ? -1 : 1; // unknown last in both directions
    if (!a) return 0;
    const int result = *a < *b ? -1 : *b < *a ? 1 : 0;
    return asc ? result : -result;
}
inline std::optional<float> finiteValue(float value, bool available) {
    return available && std::isfinite(value) ? std::optional<float>(value) : std::nullopt;
}
inline std::optional<int> positive(int value) {
    return value > 0 ? std::optional<int>(value) : std::nullopt;
}
inline std::optional<std::string_view> present(std::string_view value) {
    return value.empty() ? std::nullopt : std::optional<std::string_view>(value);
}
inline std::optional<std::pair<int, float>> gapKey(const DriverInfo& d, bool leader) {
    const auto laps = leader ? d.lapsBehindLeader : d.lapsBehindNext;
    const float gap = leader ? d.gapLeader : d.gapNext;
    const bool has = leader ? d.hasGapLeader : d.hasGapNext;
    if (d.position == 1) return std::pair<int,float>{0,0};
    if (laps && *laps > 0) return std::pair<int,float>{*laps,0};
    if (std::isfinite(gap) && gap >= 0 && (has || gap > 0))
        return std::pair<int,float>{0,gap};
    return std::nullopt;
}
inline std::tuple<int, size_t, std::string_view> numberKey(std::string_view number) {
    if (number.find_first_not_of("0123456789") != std::string_view::npos)
        return {1, 0, number};
    auto first = number.find_first_not_of('0');
    auto normalized = first == std::string_view::npos ? number.substr(number.size()-1) : number.substr(first);
    return {0, normalized.size(), normalized};
}
inline int compare(const DriverInfo& a, const DriverInfo& b, Column column, bool asc, bool numbers) {
    switch (column) {
        case Column::Position: return compareOptional(positive(a.position),positive(b.position),asc);
        case Column::Class: {
            using Key = std::pair<unsigned,int>;
            auto key = [](const DriverInfo& d) -> std::optional<Key> {
                if (d.positionClass <= 0 || d.category == Category::UNKNOWN) return std::nullopt;
                return Key{static_cast<unsigned>(d.category),d.positionClass};
            };
            return compareOptional(key(a),key(b),asc);
        }
        case Column::Number: {
            if (!numbers) return compareOptional(std::optional<int>(a.id),std::optional<int>(b.id),asc);
            using Key = std::tuple<int,size_t,std::string_view>;
            auto key = [](const DriverInfo& d) -> std::optional<Key> {
                return d.carNumber.empty() ? std::nullopt : std::optional<Key>(numberKey(d.carNumber));
            };
            return compareOptional(key(a),key(b),asc);
        }
        case Column::Driver: return compareOptional(present(a.name),present(b.name),asc);
        case Column::Car: return compareOptional(present(a.carName.empty()?a.team:a.carName),present(b.carName.empty()?b.team:b.carName),asc);
        case Column::Best: return compareOptional(finiteValue(a.bestLapTime,a.bestLapTime>0),finiteValue(b.bestLapTime,b.bestLapTime>0),asc);
        case Column::Last: return compareOptional(finiteValue(a.lastLapTime,a.lastLapTime>0),finiteValue(b.lastLapTime,b.lastLapTime>0),asc);
        case Column::Gap: return compareOptional(gapKey(a,true),gapKey(b,true),asc);
        case Column::Interval: return compareOptional(gapKey(a,false),gapKey(b,false),asc);
        case Column::Laps: return compareOptional(std::optional<int>(a.lapsCompleted),std::optional<int>(b.lapsCompleted),asc);
        case Column::Pits: return compareOptional(a.hasPitStops||a.pitStops>0?std::optional<int>(a.pitStops):std::nullopt,b.hasPitStops||b.pitStops>0?std::optional<int>(b.pitStops):std::nullopt,asc);
        case Column::Speed: return compareOptional(finiteValue(a.speed,a.hasSpeed||a.speed>0),finiteValue(b.speed,b.hasSpeed||b.speed>0),asc);
        case Column::Fuel: return compareOptional(finiteValue(a.fuelPercent,a.hasFuelPercent||a.fuelPercent>0),finiteValue(b.fuelPercent,b.hasFuelPercent||b.fuelPercent>0),asc);
        case Column::Energy: return compareOptional(a.virtualEnergyPercent,b.virtualEnergyPercent,asc);
    }
    return 0;
}
inline void sort(std::vector<DriverInfo>& drivers, Column column, bool asc, bool numbers) {
    std::sort(drivers.begin(),drivers.end(),[=](const DriverInfo& a,const DriverInfo& b){
        int result=compare(a,b,column,asc,numbers);
        if (result==0) result=compareOptional(positive(a.position),positive(b.position),true);
        if (result==0) return a.id<b.id;
        return result<0;
    });
}
} // namespace standings
