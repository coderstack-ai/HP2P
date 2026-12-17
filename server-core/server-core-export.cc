#include "server-core-export.h"

#include "logger.h"
#include "server.h"

#include <stdexcept>

extern "C" int ServerCoreCreate(std::uint16_t ws_port, ServerCoreBusinessFn fn, void* user) {
  try {
    if (!fn) {
      Server::GetInstance().set_business_handler(nullptr);
    } else {
      Server::GetInstance().set_business_handler(
          [fn, user](const std::string& client_id, const std::string& payload) {
            fn(client_id.c_str(), reinterpret_cast<const std::uint8_t*>(payload.data()),
               static_cast<std::uint32_t>(payload.size()), user);
          });
    }
    Server::GetInstance().start(ws_port);
  } catch (const std::exception &ex) {
    LOG_ERROR("{}", ex.what());
    return 1;
  }
  return 0;
}
