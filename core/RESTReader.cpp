#include "RESTReader.h"
#include "core/Standings.h"
#include "core/Utils.h"
#include <nlohmann/json.hpp>
#include <iostream>
#include <sstream>
#include <regex>
#include <algorithm>
#include <thread>
#include <charconv>
#include <stdexcept>
#include <cmath>
#include <initializer_list>

static bool httpStatusOk(DWORD code) {
    return code == 200 || code == 204;
}

RESTReader::RESTReader(const std::string& baseUrl) : baseUrl_(baseUrl) {
    parseUrl();
}

RESTReader::~RESTReader() {
    disconnect();
}

bool RESTReader::parseUrl() {
    std::string s = baseUrl_;
    useSsl_ = s.find("https://") == 0;
    if (s.find("http://") == 0 || s.find("https://") == 0) {
        s = s.substr(s.find("://") + 3);
    }
    auto colon = s.find(':');
    if (colon != std::string::npos) {
        host_ = s.substr(0, colon);
        auto slash = s.find('/', colon);
        std::string portStr = (slash != std::string::npos) ? s.substr(colon + 1, slash - colon - 1) : s.substr(colon + 1);
        // Parse defensively: a malformed port (non-numeric, empty, or out of
        // range) must never throw from stoi — fall back to the scheme default.
        auto [ptr, ec] = std::from_chars(portStr.data(), portStr.data() + portStr.size(), port_);
        if (ec != std::errc() || ptr != portStr.data() + portStr.size() || port_ < 1 || port_ > 65535)
            port_ = useSsl_ ? 443 : 80;
    } else {
        auto slash = s.find('/');
        host_ = (slash != std::string::npos) ? s.substr(0, slash) : s;
        port_ = useSsl_ ? 443 : 80;
    }
    return true;
}

bool RESTReader::connectTransport() {
    disconnect();
    hSession_ = WinHttpOpen(L"LMUBroadcast/1.0",
                           WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                           nullptr, nullptr, 0);
    if (!hSession_) {
        std::cerr << "[RESTReader] WinHttpOpen failed: " << GetLastError() << "\n";
        return false;
    }

    DWORD timeout = 1000;
    WinHttpSetTimeouts(hSession_, timeout, timeout, timeout, timeout);

    std::wstring whost(host_.begin(), host_.end());
    hConnect_ = WinHttpConnect(hSession_, whost.c_str(), port_, 0);
    if (!hConnect_) {
        std::cerr << "[RESTReader] WinHttpConnect failed: " << GetLastError() << "\n";
        WinHttpCloseHandle(hSession_);
        hSession_ = nullptr;
        return false;
    }

    connected_ = true;
    lastPollTime_ = std::chrono::steady_clock::now();
    return true;
}

bool RESTReader::connect() {
    if (!connectTransport()) return false;
    bool serverOk = !httpGetInternal("/rest/watch/standings").empty();

    connected_ = serverOk;
    lastPollTime_ = std::chrono::steady_clock::now();

    if (!serverOk) {
        std::cerr << "[RESTReader] Server not reachable (is LMU running?)\n";
        disconnect();
    }

    return serverOk;
}

void RESTReader::disconnect() {
    if (hConnect_) {
        WinHttpCloseHandle(hConnect_);
        hConnect_ = nullptr;
    }
    if (hSession_) {
        WinHttpCloseHandle(hSession_);
        hSession_ = nullptr;
    }
    connected_ = false;
}

bool RESTReader::isConnected() const { return connected_; }
std::string RESTReader::getSourceName() const { return "REST(" + baseUrl_ + ")"; }

std::string RESTReader::httpGet(const std::string& path) {
    if (!connected_ || !hConnect_) return {};
    return httpGetInternal(path);
}

std::string RESTReader::httpGetInternal(const std::string& path) {
    if (!hConnect_) return {};

    std::wstring wpath(path.begin(), path.end());

    HINTERNET hRequest = WinHttpOpenRequest(hConnect_,
        L"GET", wpath.c_str(), nullptr, nullptr, nullptr,
        useSsl_ ? WINHTTP_FLAG_SECURE : 0);
    if (!hRequest) return {};

    std::string result;
    constexpr size_t MAX_RESPONSE_SIZE = 2048 * 1024;
    if (WinHttpSendRequest(hRequest, nullptr, 0, nullptr, 0, 0, 0)) {
        if (WinHttpReceiveResponse(hRequest, nullptr)) {
            DWORD statusCode = 0;
            DWORD statusSize = sizeof(statusCode);
            if (WinHttpQueryHeaders(hRequest,
                    WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                    nullptr, &statusCode, &statusSize, nullptr) &&
                httpStatusOk(statusCode)) {
                DWORD bytesAvailable = 0;
                do {
                    bytesAvailable = 0;
                    if (!WinHttpQueryDataAvailable(hRequest, &bytesAvailable)) {
                        result.clear();
                        break;
                    }
                    if (bytesAvailable == 0) break;
                    const size_t remaining = MAX_RESPONSE_SIZE - result.size();
                    if (bytesAvailable > remaining) {
                        result.clear(); // Reject oversized responses, never parse truncation.
                        break;
                    }
                    DWORD toRead = bytesAvailable;
                    std::vector<char> buf(static_cast<size_t>(toRead) + 1);
                    DWORD bytesRead = 0;
                    if (WinHttpReadData(hRequest, buf.data(), toRead, &bytesRead) && bytesRead > 0) {
                        result.append(buf.data(), bytesRead);
                    } else {
                        result.clear();
                        break;
                    }
                } while (bytesAvailable > 0 && result.size() < MAX_RESPONSE_SIZE);

                // The loop may stop exactly at the cap; check whether more
                // response data remains so an exactly-full prefix is not
                // mistaken for a complete JSON document.
                if (result.size() == MAX_RESPONSE_SIZE) {
                    DWORD extraAvailable = 0;
                    if (!WinHttpQueryDataAvailable(hRequest, &extraAvailable) ||
                        extraAvailable > 0) {
                        result.clear();
                    }
                }
            }
        }
    }

    WinHttpCloseHandle(hRequest);
    return result;
}

bool RESTReader::httpPut(const std::string& path) {
    if (!connected_ || !hConnect_) return false;

    std::wstring wpath(path.begin(), path.end());

    HINTERNET hRequest = WinHttpOpenRequest(hConnect_,
        L"PUT", wpath.c_str(), nullptr, nullptr, nullptr,
        useSsl_ ? WINHTTP_FLAG_SECURE : 0);
    if (!hRequest) return false;

    bool success = false;
    if (WinHttpSendRequest(hRequest, nullptr, 0, nullptr, 0, 0, 0)) {
        if (WinHttpReceiveResponse(hRequest, nullptr)) {
            DWORD statusCode = 0;
            DWORD statusSize = sizeof(statusCode);
            WinHttpQueryHeaders(hRequest,
                WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                nullptr, &statusCode, &statusSize, nullptr);
            success = httpStatusOk(statusCode);
        }
    }

    WinHttpCloseHandle(hRequest);
    return success;
}

bool RESTReader::httpPost(const std::string& path, const std::string& body) {
    if (!connected_ || !hConnect_) return false;

    std::wstring wpath(path.begin(), path.end());
    HINTERNET hRequest = WinHttpOpenRequest(hConnect_,
        L"POST", wpath.c_str(), nullptr, nullptr, nullptr,
        useSsl_ ? WINHTTP_FLAG_SECURE : 0);
    if (!hRequest) return false;

    bool success = false;
    DWORD bodyLen = static_cast<DWORD>(body.size());
    const void* bodyPtr = body.empty() ? nullptr : body.c_str();
    if (WinHttpSendRequest(hRequest,
        L"Content-Type: application/json\r\n", (DWORD)-1,
        const_cast<void*>(bodyPtr), bodyLen, bodyLen, 0))
    {
        if (WinHttpReceiveResponse(hRequest, nullptr)) {
            DWORD statusCode = 0;
            DWORD statusSize = sizeof(statusCode);
            WinHttpQueryHeaders(hRequest,
                WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                nullptr, &statusCode, &statusSize, nullptr);
            success = httpStatusOk(statusCode);
        }
    }
    WinHttpCloseHandle(hRequest);
    return success;
}

bool RESTReader::toggleReplayMode() {
    return httpPost("/rest/replay/toggleactive", "");
}

bool RESTReader::isReplayActive() {
    return queryReplayActive().value_or(false);
}

std::optional<bool> RESTReader::queryReplayActive() {
    auto result = httpGet("/rest/replay/isActive");
    try {
        auto j = nlohmann::json::parse(result);
        if (j.is_boolean()) return j.get<bool>();
        if (j.is_string()) {
            auto s = j.get<std::string>();
            if (s == "true" || s == "True" || s == "TRUE") return true;
            if (s == "false" || s == "False" || s == "FALSE") return false;
        }
    } catch (const std::exception&) {}
    return std::nullopt;
}

bool RESTReader::setReplayTime(float seconds) {
    std::ostringstream oss;
    oss.precision(1);
    oss << std::fixed << seconds;
    return httpPut("/rest/watch/replaytime/" + oss.str());
}

std::optional<GameState> RESTReader::poll() {
    if (!connected_) return std::nullopt;

    auto now = std::chrono::steady_clock::now();
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - lastPollTime_).count();
    if (elapsed < pollIntervalMs_) return std::nullopt;

    lastPollTime_ = now;

    std::string standingsJson = httpGet("/rest/watch/standings");
    if (standingsJson.empty()) return std::nullopt;

    GameState state;
    try {
        state = parseStandings(standingsJson);
    } catch (const std::exception& e) {
        std::cerr << "[RESTReader] Invalid standings: " << e.what() << "\n";
        return std::nullopt;
    }

    std::string sessionJson = httpGet("/rest/watch/sessioninfo");
    if (!sessionJson.empty()) {
        parseSessionInfo(state, sessionJson);
    }

    return state;
}

bool RESTReader::focusDriver(int slotId) {
    return httpPut("/rest/watch/focus/" + std::to_string(slotId));
}

bool RESTReader::sendCameraCommand(int cameraId, int driverId) {
    bool focusOk = httpPut("/rest/watch/focus/" + std::to_string(driverId));
    int cam = (cameraId > 0) ? cameraId : 1;
    bool camOk = httpPut("/rest/watch/focus/" + std::to_string(cam) + "/0/false");
    return focusOk && camOk;
}

bool RESTReader::focusCamera(int cameraType, int trackSideGroup, int shouldAdvance) {
    return httpPut("/rest/watch/focus/" + std::to_string(cameraType) + "/" +
                   std::to_string(trackSideGroup) + "/" +
                   (shouldAdvance ? "true" : "false"));
}

GameState RESTReader::parseStandings(const std::string& json) {
    GameState state;
    auto j = nlohmann::json::parse(json);
    if (!j.is_array()) throw std::runtime_error("standings must be an array");
    state.drivers.reserve(j.size());
    for (size_t i = 0; i < j.size(); ++i) {
        state.drivers.push_back(parseDriver(j[i]));
    }
    standings::assignClassPositions(state.drivers);
    return state;
}

void RESTReader::parseSessionInfo(GameState& state, const std::string& json) {
    try {
        auto j = nlohmann::json::parse(json);
        state.gameTime = j.value("currentEventTime", 0.0f);
        state.sessionTimeRemaining = j.value("timeRemainingInGamePhase", 0.0f);
        state.sessionLaps = j.value("maxLaps", 0);
        state.trackName = j.value("trackName", "");
        state.session = j.value("session", "");
        state.gamePhase = j.value("gamePhase", 0);
        state.isRaining = j.value("raining", 0) > 0.5f;
        state.ambientTemp = j.value("ambientTemp", 0.0f);
        state.trackTemp = j.value("trackTemp", 0.0f);

        std::string yellowFlag = j.value("yellowFlagState", "");
        for (char& c : yellowFlag) c = static_cast<char>(::tolower(static_cast<unsigned char>(c)));
        // Distinguish a full-course yellow from a sector yellow: both force the
        // generic yellow-bit, but only the full course disables racing for the
        // whole circuit (L4).
        const bool fcy = (yellowFlag == "fullcourse");
        state.isYellowFlag = fcy || (yellowFlag == "sector1") ||
                             (yellowFlag == "sector2") || (yellowFlag == "sector3");
        state.isFullCourseYellow = fcy;
        state.isSafetyCar = j.value("isSafetyCar", false);

        state.racePhase = ::detectRacePhase(
            state.gamePhase,
            state.sessionTimeRemaining,
            j.value("endEventTime", 0.0f),
            state.drivers.empty() ? 0 : state.drivers[0].lapsCompleted
        );
    } catch (const std::exception& e) {
        std::cerr << "[RESTReader] JSON parse error (session): " << e.what() << "\n";
    }
}

namespace {
std::optional<double> timingNumber(const nlohmann::json& j, const char* key) {
    const auto it = j.find(key);
    if (it == j.end() || !it->is_number()) return std::nullopt;
    const double value = it->get<double>();
    if (!std::isfinite(value)) return std::nullopt;
    return value;
}
std::optional<float> timingPercent(const nlohmann::json& j, const char* key, double scale) {
    const auto value = timingNumber(j, key);
    if (!value || *value < 0.0 || *value > 100.0 / scale) return std::nullopt;
    return static_cast<float>(*value * scale);
}
}

DriverInfo RESTReader::parseDriver(const nlohmann::json& j) {
    DriverInfo d;
    d.id = j.value("slotId", j.value("slotID", 0));
    d.name = j.value("driverName", "");
    d.team = j.value("fullTeamName", j.value("vehicleName", ""));
    if (auto it = j.find("vehicleName"); it != j.end() && it->is_string())
        d.carName = it->get<std::string>();
    if (auto it = j.find("carNumber"); it != j.end()) {
        if (it->is_string()) d.carNumber = it->get<std::string>();
        else if (it->is_number_integer()) d.carNumber = it->dump();
    }
    d.carClass = j.value("carClass", "");
    d.category = classifyCategory(d.carClass);
    d.position = j.value("position", 0);
    d.lastLapTime = j.value("lastLapTime", 0.0f);
    d.bestLapTime = j.value("bestLapTime", 0.0f);
    d.lapsCompleted = j.value("lapsCompleted", 0);
    if (j.contains("carVelocity") && j["carVelocity"].is_object()) {
        const auto& v = j["carVelocity"];
        auto vel = timingNumber(v, "velocity");
        if (!vel || *vel < 0.0) {
            const auto x = timingNumber(v, "x"), y = timingNumber(v, "y"), z = timingNumber(v, "z");
            if (x && y && z) vel = std::hypot(*x, *y, *z);
        }
        if (vel && *vel >= 0.0 && *vel <= 150.0) {
            d.speed = static_cast<float>(*vel * 3.6);
            d.hasSpeed = true;
        }
    }
    if (!d.hasSpeed) {
        const auto speed = timingNumber(j, "speed");
        if (speed && *speed >= 0.0 && *speed <= 540.0) {
            d.speed = static_cast<float>(*speed);
            d.hasSpeed = true;
        }
    }
    if (const auto gap = timingNumber(j, "timeBehindLeader"); gap && *gap >= 0 && *gap <= 1e7) {
        d.gapLeader = static_cast<float>(*gap);
        d.hasGapLeader = true;
    }
    if (const auto gap = timingNumber(j, "timeBehindNext"); gap && *gap >= 0 && *gap <= 1e7) {
        d.gapNext = static_cast<float>(*gap);
        d.hasGapNext = true;
    }
    const auto lapGap = [&](const char* key) -> std::optional<int> {
        const auto laps = timingNumber(j, key);
        if (!laps || *laps < 0 || *laps > 100000 || std::floor(*laps) != *laps) return std::nullopt;
        return static_cast<int>(*laps);
    };
    d.lapsBehindLeader = lapGap("lapsBehindLeader");
    d.lapsBehindNext = lapGap("lapsBehindNext");
    d.sector = 0;
    d.lapDistance = j.value("lapDistance", 0.0f);
    for (const char* key : {"pitstops", "totalPitStops"}) {
        const auto stops = timingNumber(j, key);
        if (stops && *stops >= 0 && *stops <= 10000 && std::floor(*stops) == *stops) {
            d.pitStops = static_cast<int>(*stops);
            d.hasPitStops = true;
            break;
        }
    }
    auto fuel = timingPercent(j, "fuelFraction", 100.0);
    if (!fuel) fuel = timingPercent(j, "fuelPercent", 1.0);
    if (!fuel) fuel = timingPercent(j, "fuelLevel", 1.0); // existing legacy convention
    if (fuel) {
        d.fuelPercent = *fuel;
        d.hasFuelPercent = true;
    }
    d.virtualEnergyPercent = timingPercent(j, "veFraction", 100.0);
    d.fuelLiters = j.value("fuelLiters", j.value("currentFuel", 0.0f));
    d.isPitting = j.value("pitting", false);
    d.status = d.isPitting ? DriverStatus::PIT : DriverStatus::RUNNING;
    std::string finishStatus = j.value("finishStatus", "");
    if (finishStatus == "DNF") d.status = DriverStatus::DNF;
    else if (finishStatus == "DSQ") d.status = DriverStatus::DSQ;

    if (d.lastLapTime > 0.0f && d.bestLapTime > 0.0f) {
        d.lapDelta = d.lastLapTime - d.bestLapTime;
    }

    return d;
}

Category RESTReader::classifyCategory(const std::string& carClass) const {
    if ((carClass.size() == 2 && ciFind(carClass, "IC")) || ciFind(carClass, "Innovative Car") || ciFind(carClass, "Garage 56") || ciFind(carClass, "Garage56"))
        return Category::IC;
    if (ciFind(carClass, "HYPERCAR") || ciFind(carClass, "HYPER") || ciFind(carClass, "LMH") || ciFind(carClass, "LMDH"))
        return Category::HYPERCAR;
    if (ciFind(carClass, "LMP2")) return Category::LMP2;
    if (ciFind(carClass, "LMP3")) return Category::LMP3;
    if (ciFind(carClass, "LMGTE") || ciFind(carClass, "GTE"))
        return Category::LMGTE;
    if (ciFind(carClass, "GT3") || ciFind(carClass, "LMGT3") || ciFind(carClass, "GT"))
        return Category::LMGT3;
    return Category::UNKNOWN;
}
