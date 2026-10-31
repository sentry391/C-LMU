#pragma once
#include "data/types.h"
#include <string>
#include <cctype>
#include <algorithm>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

// Diagnostic helper (L2): no-op in release builds so the extra fopen-per-event
// cost is never paid in production; only _DEBUG builds append to the diag log.
inline FILE* diagLogFileAppend() {
#ifndef _DEBUG
    return nullptr;
#else
    char exe[32768];
    DWORD n = GetModuleFileNameA(nullptr, exe, (DWORD)sizeof(exe));
    if (n == 0 || n >= sizeof(exe)) return nullptr;
    std::string path(exe, n);
    size_t slash = path.find_last_of("\\/");
    if (slash != std::string::npos) path.resize(slash + 1);
    path += "incident_diag.txt";
#pragma warning(push)
#pragma warning(disable : 4996) // fopen: used intentionally for the diag log
    return std::fopen(path.c_str(), "a");
#pragma warning(pop)
#endif
}
#endif

inline bool ciFind(const std::string& str, const char* needle) {
    if (!needle) return false;
    // Uppercase the needle once up front so the comparator is truly
    // case-insensitive even when the needle is not already in caps (L1).
    std::string n = needle;
    for (char& c : n)
        c = static_cast<char>(::toupper(static_cast<unsigned char>(c)));
    if (str.size() < n.size()) return false;
    for (size_t i = 0; i <= str.size() - n.size(); ++i) {
        bool match = true;
        for (size_t j = 0; j < n.size(); ++j) {
            if (::toupper(static_cast<unsigned char>(str[i + j])) != static_cast<unsigned char>(n[j])) {
                match = false;
                break;
            }
        }
        if (match) return true;
    }
    return false;
}

inline RacePhase detectRacePhase(int gamePhase, float timeRemaining, float totalTime, int lapsCompleted) {
    if (gamePhase <= 4) return RacePhase::COUNTDOWN;
    if (gamePhase == 5) {
        if (timeRemaining <= 0.0f && totalTime > 0.0f) return RacePhase::FINISH;
        float progress = totalTime > 0.0f ? 1.0f - (timeRemaining / totalTime) : 0.0f;
        if (progress < 0.1f) return RacePhase::START;
        if (progress > 0.85f) return RacePhase::CLOSING_LAPS;
        return RacePhase::MID_RACE;
    }
    return RacePhase::UNKNOWN;
}
