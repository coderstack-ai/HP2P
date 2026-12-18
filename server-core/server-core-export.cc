#include "server-core-export.h"

#include "logger.h"
#include "UDPServer.h"
#include "WSServer.h"

#include <iostream>
#include <stdexcept>

extern "C" int ServerCoreCreate(std::uint16_t ws_port, std::uint16_t udp_port, ServerCoreBusinessFn fn, void* user) {
  try {
    if (!fn) {
      WSServer::GetInstance().set_business_handler(nullptr);
    } else {
      WSServer::GetInstance().set_business_handler(
          [fn, user](const std::string& client_id, const std::string& payload) {
            fn(client_id.c_str(), reinterpret_cast<const std::uint8_t*>(payload.data()),
               static_cast<std::uint32_t>(payload.size()), user);
          });
    }
    UDPServer::GetInstance().start(udp_port);
    WSServer::GetInstance().start(ws_port, udp_port);
  } catch (const std::exception &ex) {
    LOG_ERROR("{}", ex.what());
    std::cerr << ex.what() << std::endl;
    return 1;
  }
  return 0;
}
