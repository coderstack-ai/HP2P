#include "client-core-export.h"

#include "IPV6Server.h"
#include "Mul.h"
#include "UDPClient.h"
#include "WSSClient.h"
#include "logger.h"

#include <stdexcept>
#include <string>

extern "C" int ClientCoreCreate(const char* connect_host, const char* server_name, std::uint16_t port,
                                const char* client_id, const char* display_name, ClientCoreBusinessFn fn,
                                void* user) {
  try {
    if (!connect_host || !client_id) {
      throw std::runtime_error("missing host or client id");
    }
    if (!fn) {
      WSSClient::GetInstance().set_business_handler(nullptr);
    } else {
      WSSClient::GetInstance().set_business_handler(
          [fn, user](const std::string& payload) {
            fn(reinterpret_cast<const std::uint8_t*>(payload.data()),
               static_cast<std::uint32_t>(payload.size()), user);
          });
    }
    IPV6Server::GetInstance().start();
    Mul::GetInstance().start();
    UDPClient::GetInstance().start(connect_host);
    const char* name = (server_name && server_name[0] != '\0') ? server_name : connect_host;
    WSSClient::GetInstance().start(connect_host, name, port, client_id, display_name ? display_name : "");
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
    WSSClient::GetInstance().send_business(payload);
  } catch (const std::exception& ex) {
    LOG_ERROR("{}", ex.what());
    return 1;
  }
  return 0;
}
