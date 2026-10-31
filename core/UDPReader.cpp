#include "UDPReader.h"
#include <iostream>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")

UDPReader::UDPReader(const std::string& address, int port)
    : address_(address), port_(port) {
    recvBuf_[0] = 0;
}

UDPReader::~UDPReader() {
    disconnect();
}

bool UDPReader::connect() {
    WSADATA wsaData;
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
        std::cerr << "[UDPReader] WSAStartup failed\n";
        return false;
    }
    sock_ = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock_ == INVALID_SOCKET) {
        std::cerr << "[UDPReader] socket() failed\n";
        WSACleanup();
        return false;
    }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port_);
    inet_pton(AF_INET, address_.c_str(), &addr.sin_addr);

    if (bind(sock_, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR) {
        std::cerr << "[UDPReader] bind() failed on " << address_ << ":" << port_ << "\n";
        closesocket(sock_);
        sock_ = INVALID_SOCKET;
        WSACleanup();
        return false;
    }
    u_long mode = 1; // non-blocking
    ioctlsocket(sock_, FIONBIO, &mode);

    connected_ = true;
    std::cout << "[UDPReader] Listening on " << address_ << ":" << port_ << "\n";
    return true;
}

void UDPReader::disconnect() {
    if (sock_ != INVALID_SOCKET) {
        closesocket(sock_);
        sock_ = INVALID_SOCKET;
    }
    WSACleanup();
    connected_ = false;
}

bool UDPReader::isConnected() const { return connected_; }
std::string UDPReader::getSourceName() const { return "UDP(" + address_ + ":" + std::to_string(port_) + ")"; }

std::optional<GameState> UDPReader::poll() {
    if (!connected_) return std::nullopt;

    sockaddr_in sender{};
    int senderLen = sizeof(sender);
    int bytes = recvfrom(sock_, recvBuf_, sizeof(recvBuf_) - 1, 0,
                         (sockaddr*)&sender, &senderLen);
    if (bytes > 0) {
        recvBuf_[bytes] = 0;
        // TODO: Parsear protocolo UDP de LMU.
        // Until the packet format is decoded, a datagram must NOT be reported
        // as a usable snapshot: returning a default-empty GameState would make
        // every packet look like a valid empty race to downstream consumers.
        return std::nullopt;
    }
    return std::nullopt;
}

bool UDPReader::sendCameraCommand(int /*cameraId*/, int /*driverId*/) {
    // UDP is receive-only (broadcast data). Camera commands are not supported.
    // Use REST reader for camera control.
    return false;
}
