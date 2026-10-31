#pragma once
#include "GameDataReader.h"
#include <string>
#include <winsock2.h>

class UDPReader : public IGameDataReader {
public:
    UDPReader(const std::string& address, int port);
    ~UDPReader() override;

    bool connect() override;
    void disconnect() override;
    bool isConnected() const override;
    std::string getSourceName() const override;

    std::optional<GameState> poll() override;
    bool sendCameraCommand(int cameraId, int driverId) override;

private:
    std::string address_;
    int port_;
    SOCKET sock_ = INVALID_SOCKET;
    bool connected_ = false;
    char recvBuf_[65536];
};
