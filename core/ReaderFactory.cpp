#include "ReaderFactory.h"
#include "UDPReader.h"
#include "RESTReader.h"
#include "WebSocketReader.h"
#include "HybridReader.h"
#include <iostream>

#ifdef HAVE_LMU_SDK
#include "SHMReader.h"
#endif

std::unique_ptr<IGameDataReader> ReaderFactory::create(const AppConfig& config) {
    const std::string& src = config.dataSource;
    if (src == "udp") {
        return std::make_unique<UDPReader>(config.udp.address, config.udp.port);
    }
    if (src == "rest_only") return std::make_unique<RESTReader>(config.rest.apiUrl);
    if (src == "rest" || src == "http" || src == "hybrid") {
        // Keep existing config aliases: native scoring/physics is primary,
        // REST is optional metadata and the command transport.
        auto primary = std::make_unique<RESTReader>(config.rest.apiUrl);
#ifdef HAVE_LMU_SDK
        auto telemetry = std::make_unique<SHMReader>(config.sharedMemory.name);
        return std::make_unique<HybridReader>(std::move(primary), std::move(telemetry));
#else
        std::cerr << "[ReaderFactory] REST mode without SHM fallback (LMU SDK not configured)\n";
        return primary;
#endif
    }
    if (src == "websocket" || src == "ws") {
        return std::make_unique<WebSocketReader>(config.websocket.url);
    }
    if (src == "shared_memory" || src == "shm") {
#ifdef HAVE_LMU_SDK
        return std::make_unique<SHMReader>(config.sharedMemory.name);
#else
        std::cerr << "[ReaderFactory] Shared memory source requested but LMU SDK not configured\n";
        return std::make_unique<RESTReader>(config.rest.apiUrl);
#endif
    }
    std::cerr << "[ReaderFactory] Unknown source: " << src << ", defaulting to REST\n";
    return std::make_unique<RESTReader>(config.rest.apiUrl);
}