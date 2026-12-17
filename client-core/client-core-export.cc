#include "client-core-export.h"

#include "client.h"
#include "logger.h"

#include <stdexcept>
#include <string>

extern "C" int ClientCoreCreate(const char* host, std::uint16_t port, const char* client_id,
                                const char* display_name, ClientCoreBusinessFn fn, void* user) {
  try {
    if (!host || !client_id) {
      throw std::runtime_error("missing host or client id");
    }
    if (!fn) {
      Client::GetInstance().set_business_handler(nullptr);
    } else {
      Client::GetInstance().set_business_handler(
          [fn, user](const std::string& payload) {
            fn(reinterpret_cast<const std::uint8_t*>(payload.data()),
               static_cast<std::uint32_t>(payload.size()), user);
          });
    }
    Client::GetInstance().start(host, port, client_id, display_name ? display_name : "");
  } catch (const std::exception& ex) {
    LOG_ERROR("{}", ex.what());
    return 1;
  }
  return 0;
}

extern "C" int ClientCoreSend(const std::uint8_t* data, std::uint32_t size) {
  try {
    if (!data && size > 0) {
      throw std::runtime_error("missing payload");
    }
    const std::string payload(size == 0 ? std::string()
                                        : std::string(reinterpret_cast<const char*>(data), size));
    Client::GetInstance().send_business(payload);
  } catch (const std::exception& ex) {
    LOG_ERROR("{}", ex.what());
    return 1;
  }
  return 0;
}
