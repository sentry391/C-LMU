#include "WebSocketReader.h"
#include "core/Utils.h"
#include <nlohmann/json.hpp>
#include <iostream>
#include <algorithm>
#include <vector>
#include <thread>
#include <charconv>
#include <chrono>

WebSocketReader::WebSocketReader(const std::string& url) : url_(url) {
    parseUrl();
}

WebSocketReader::~WebSocketReader() {
    disconnect();
}

bool WebSocketReader::parseUrl() {
    std::string s = url_;
    secure_ = (s.find("wss://") == 0);
    if (s.find("ws://") == 0) {
        s = s.substr(5);
    } else if (s.find("wss://") == 0) {
        s = s.substr(6);
    }
    auto slash = s.find('/');
    std::string hostPort = (slash != std::string::npos) ? s.substr(0, slash) : s;
    path_ = (slash != std::string::npos) ? s.substr(slash) : "/";

    auto colon = hostPort.find(':');
    if (colon != std::string::npos) {
        host_ = hostPort.substr(0, colon);
        // Defensive parse: a malformed port must never throw from stoi; on
        // failure fall back to the scheme default (ws -> 80, wss -> 443).
        auto portStr = hostPort.substr(colon + 1);
        auto [ptr, ec] = std::from_chars(portStr.data(), portStr.data() + portStr.size(), port_);
        if (ec != std::errc() || port_ < 1 || port_ > 65535)
            port_ = (url_.find("wss://") == 0) ? 443 : 80;
    } else {
        host_ = hostPort;
    }
    return true;
}

bool WebSocketReader::connectInternal() {
    std::lock_guard<std::mutex> handlesLock(handlesMutex_);
    if (shutdown_) return false;
    hSession_ = WinHttpOpen(L"LMUBroadcast/1.0",
                           WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                           nullptr, nullptr, 0);
    if (!hSession_) return false;

    std::wstring whost(host_.begin(), host_.end());
    std::wstring wpath(path_.begin(), path_.end());

    DWORD timeout = 1000;
    WinHttpSetTimeouts(hSession_, timeout, timeout, timeout, timeout);

    HINTERNET hConnect = WinHttpConnect(hSession_, whost.c_str(), port_, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession_);
        hSession_ = nullptr;
        return false;
    }

    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", wpath.c_str(),
        nullptr, nullptr, nullptr, secure_ ? WINHTTP_FLAG_SECURE : 0);

    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession_);
        hSession_ = nullptr;
        return false;
    }

    // Explicitly request an HTTP-to-WebSocket protocol upgrade before sending.
    if (!WinHttpSetOption(hRequest, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0)) {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession_);
        hSession_ = nullptr;
        return false;
    }

    if (!WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                            nullptr, 0, 0, 0)) {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession_);
        hSession_ = nullptr;
        return false;
    }

    if (!WinHttpReceiveResponse(hRequest, nullptr)) {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession_);
        hSession_ = nullptr;
        return false;
    }

    hWebSocket_ = WinHttpWebSocketCompleteUpgrade(hRequest, 0);
    WinHttpCloseHandle(hRequest);
    hRequest = nullptr;
    WinHttpCloseHandle(hConnect);

    if (!hWebSocket_) {
        WinHttpCloseHandle(hSession_);
        hSession_ = nullptr;
        return false;
    }

    // Send subscription
    std::string sub = R"({"mType":"subscribe","msg":{"type":"all"}})";
    if (WinHttpWebSocketSend(hWebSocket_,
        WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE,
        const_cast<char*>(sub.data()), static_cast<DWORD>(sub.size())) != ERROR_SUCCESS) {
        WinHttpCloseHandle(hWebSocket_);
        hWebSocket_ = nullptr;
        WinHttpCloseHandle(hSession_);
        hSession_ = nullptr;
        return false;
    }
    connected_ = true;
    return true;
}

bool WebSocketReader::connect() {
    std::lock_guard<std::mutex> lifecycleLock(lifecycleMutex_);
    if (receiveThread_.joinable()) return connected_.load();
    shutdown_ = false;
    if (!connectInternal()) return false;
    receiveThread_ = std::thread(&WebSocketReader::receiveLoop, this);
    return true;
}

void WebSocketReader::disconnect() {
    std::lock_guard<std::mutex> lifecycleLock(lifecycleMutex_);
    shutdown_ = true;
    connected_ = false;

    {
        std::lock_guard<std::mutex> handlesLock(handlesMutex_);
        if (hWebSocket_) {
            // Keep the handle alive while requesting protocol shutdown.
            WinHttpWebSocketShutdown(hWebSocket_,
                WINHTTP_WEB_SOCKET_SUCCESS_CLOSE_STATUS, nullptr, 0);
        }
    }

    if (receiveThread_.joinable()) {
        receiveThread_.join();
    }
    connected_ = false;

    if (hWebSocket_) {
        WinHttpCloseHandle(hWebSocket_);
        hWebSocket_ = nullptr;
    }

    if (hSession_) {
        WinHttpCloseHandle(hSession_);
        hSession_ = nullptr;
    }

    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        latestState_.reset();
    }
}

bool WebSocketReader::isConnected() const {
    return connected_;
}

std::string WebSocketReader::getSourceName() const {
    return "WebSocket(" + url_ + ")";
}

std::optional<GameState> WebSocketReader::poll() {
    std::lock_guard<std::mutex> lock(stateMutex_);
    if (!connected_ || shutdown_) return std::nullopt;
    return latestState_;
}

bool WebSocketReader::sendCameraCommand(int /*cameraId*/, int /*driverId*/) {
    // WebSocket could theoretically send camera commands, but LMU's broadcast API
    // only supports camera control via REST. Use REST reader for camera control.
    return false;
}

void WebSocketReader::receiveLoop() {
    std::vector<char> buf(65536);
    std::string pendingMessage;
    bool discardMessage = false;
    constexpr size_t MAX_MESSAGE_SIZE = 4 * 1024 * 1024;
    int reconnectDelay = 1000;
    // Check shutdown during backoff instead of blocking disconnect for 30 seconds.
    const auto waitForReconnect = [this](int delay) {
        for (int remaining = delay; remaining > 0 && !shutdown_;) {
            const int slice = std::min(remaining, 50);
            std::this_thread::sleep_for(std::chrono::milliseconds(slice));
            remaining -= slice;
        }
    };

    while (!shutdown_) {
        if (!connected_) {
            if (!connectInternal()) {
                waitForReconnect(reconnectDelay);
                reconnectDelay = std::min(reconnectDelay * 2, 30000);
                continue;
            }
            reconnectDelay = 1000;
        }

        if (shutdown_) break;
        DWORD bytesRead = 0;
        WINHTTP_WEB_SOCKET_BUFFER_TYPE bufferType;

        HRESULT hr = WinHttpWebSocketReceive(hWebSocket_, buf.data(),
            static_cast<DWORD>(buf.size()), &bytesRead, &bufferType);

        if (hr != S_OK || bufferType == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) {
            connected_ = false;
            pendingMessage.clear();
            discardMessage = false;
            {
                std::lock_guard<std::mutex> lock(stateMutex_);
                latestState_.reset();
            }
            {
            std::lock_guard<std::mutex> handlesLock(handlesMutex_);
            if (hWebSocket_) {
                // Release the socket handle after receive has completed or failed.
                WinHttpCloseHandle(hWebSocket_);
                hWebSocket_ = nullptr;
            }
            if (hSession_) {
                WinHttpCloseHandle(hSession_);
                hSession_ = nullptr;
            }
            }
            if (shutdown_) break;
            waitForReconnect(reconnectDelay);
            reconnectDelay = std::min(reconnectDelay * 2, 30000);
            continue;
        }

        if (bufferType == WINHTTP_WEB_SOCKET_UTF8_FRAGMENT_BUFFER_TYPE ||
            bufferType == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE) {
            if (discardMessage || bytesRead > MAX_MESSAGE_SIZE - pendingMessage.size()) {
                // Discard the entire oversized message, including subsequent fragments.
                pendingMessage.clear();
                discardMessage = bufferType != WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE;
                continue;
            }

            pendingMessage.append(buf.data(), bytesRead);
            if (bufferType == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE) {
                processMessage(pendingMessage);
                pendingMessage.clear();
            }
        } else {
            // Binary frames are not part of the LMU JSON feed.
            pendingMessage.clear();
        }
    }
}

void WebSocketReader::processMessage(const std::string& msg) {
    try {
        auto j = nlohmann::json::parse(msg);
        std::string mType = j.value("mType", "");

        if (mType == "standings") {
            processStandings(j["msg"]);
        } else if (mType == "sessionInfo") {
            processSessionInfo(j["msg"]);
        }
    } catch (const std::exception&) {}
}

void WebSocketReader::processStandings(const nlohmann::json& j) {
    GameState state;
    if (!j.is_array()) return;

    state.drivers.reserve(j.size());
    for (size_t i = 0; i < j.size(); ++i) {
        state.drivers.push_back(parseDriver(j[i]));
    }

    std::lock_guard<std::mutex> lock(stateMutex_);
    if (latestState_) {
        state.gameTime = latestState_->gameTime;
        state.sessionTimeRemaining = latestState_->sessionTimeRemaining;
        state.gamePhase = latestState_->gamePhase;
        state.trackName = latestState_->trackName;
        state.session = latestState_->session;
        state.isYellowFlag = latestState_->isYellowFlag;
        state.isFullCourseYellow = latestState_->isFullCourseYellow;
        state.isRaining = latestState_->isRaining;
        state.ambientTemp = latestState_->ambientTemp;
        state.trackTemp = latestState_->trackTemp;
        state.racePhase = latestState_->racePhase;
    }
    latestState_ = state;
}

void WebSocketReader::processSessionInfo(const nlohmann::json& j) {
    std::lock_guard<std::mutex> lock(stateMutex_);
    if (latestState_) {
        latestState_->gameTime = j.value("currentEventTime", 0.0f);
        latestState_->sessionTimeRemaining = j.value("timeRemainingInGamePhase", 0.0f);
        latestState_->gamePhase = j.value("gamePhase", 0);
        latestState_->trackName = j.value("trackName", "");
        latestState_->session = j.value("session", "");
        latestState_->isRaining = j.value("raining", 0) > 0.5f;
        latestState_->ambientTemp = j.value("ambientTemp", 0.0f);
        latestState_->trackTemp = j.value("trackTemp", 0.0f);

        std::string yellowFlag = j.value("yellowFlagState", "");
        for (char& c : yellowFlag) c = static_cast<char>(::tolower(static_cast<unsigned char>(c)));
        // Full-course vs sector yellow distinction (L4), matching RESTReader.
        const bool fcy = (yellowFlag == "fullcourse");
        latestState_->isYellowFlag = fcy || (yellowFlag == "sector1") ||
                                     (yellowFlag == "sector2") || (yellowFlag == "sector3");
        latestState_->isFullCourseYellow = fcy;

        latestState_->racePhase = ::detectRacePhase(
            latestState_->gamePhase,
            latestState_->sessionTimeRemaining,
            j.value("endEventTime", 0.0f),
            latestState_->drivers.empty() ? 0 : latestState_->drivers[0].lapsCompleted
        );
    }
}

DriverInfo WebSocketReader::parseDriver(const nlohmann::json& j) {
    DriverInfo d;
    d.id = j.value("slotId", j.value("slotID", 0));
    d.name = j.value("driverName", "");
    d.team = j.value("fullTeamName", j.value("vehicleName", ""));
    d.carClass = j.value("carClass", "");
    d.category = classifyCategory(d.carClass);
    d.position = j.value("position", 0);
    d.lastLapTime = j.value("lastLapTime", 0.0f);
    d.bestLapTime = j.value("bestLapTime", 0.0f);
    d.lapsCompleted = j.value("lapsCompleted", 0);
    d.speed = j.value("speed", 0.0f);
    d.gapLeader = j.value("timeBehindLeader", 0.0f);
    d.gapNext = j.value("timeBehindNext", 0.0f);
    d.lapDistance = j.value("lapDistance", 0.0f);
    d.pitStops = j.value("totalPitStops", 0);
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

Category WebSocketReader::classifyCategory(const std::string& carClass) const {
    if (ciFind(carClass, "HYPERCAR") || ciFind(carClass, "HYPER") || ciFind(carClass, "LMH") || ciFind(carClass, "LMDH"))
        return Category::HYPERCAR;
    if (ciFind(carClass, "LMP2")) return Category::LMP2;
    if (ciFind(carClass, "LMP3")) return Category::LMP3;
    // GTE must be matched BEFORE the generic GT catch, otherwise "LMGTE" would
    // fall through into LMGT3.
    if (ciFind(carClass, "GTE")) return Category::LMGTE;
    if (ciFind(carClass, "GT")) return Category::LMGT3;
    return Category::UNKNOWN;
}
