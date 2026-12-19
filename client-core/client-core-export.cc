#include "client-core-export.h"

#include "ipv6_server.h"
#include "mul.h"
#include "udp_client.h"
#include "wss_client.h"
#include "logger.h"

#include <cstring>
#include <stdexcept>
#include <string>

namespace {

void CopyField(char* dest, std::size_t capacity, const std::string& src) {
  const std::size_t copy = src.size() < capacity - 1 ? src.size() : capacity - 1;
  if (copy > 0) {
    std::memcpy(dest, src.data(), copy);
  }
  dest[copy] = '\0';
}

}  // namespace

extern "C" int ClientCoreCreate(const char* connect_host, const char* server_name,
                                const char* client_id, const char* display_name, ClientCoreBusinessFn fn,
                                void* user) {
  try {
    if (!connect_host || !client_id) {
      throw std::runtime_error("missing host or client id");
    }
    if (!fn) {
      WssClient::GetInstance().SetBusinessHandler(nullptr);
    } else {
      WssClient::GetInstance().SetBusinessHandler(
          [fn, user](const std::string& payload) {
            fn(reinterpret_cast<const std::uint8_t*>(payload.data()),
               static_cast<std::uint32_t>(payload.size()), user);
          });
    }
    Ipv6Server::GetInstance().Start();
    Mul::GetInstance().Start(client_id, display_name ? display_name : "");
    UdpClient::GetInstance().Start(connect_host);
    const char* name = (server_name && server_name[0] != '\0') ? server_name : connect_host;
    WssClient::GetInstance().Start(connect_host, name, client_id, display_name ? display_name : "");
  } catch (const std::exception& ex) {
    LOG_ERROR("{}", ex.what());
    return 1;
  }
  return 0;
}

extern "C" int ClientCoreGetLanUsers(ClientLanUser* items, int capacity, int* total) {
  try {
    if (total == nullptr || capacity < 0 || (capacity > 0 && items == nullptr)) {
      throw std::runtime_error("invalid lan user buffer");
    }
    const auto users = Mul::GetInstance().GetUsers();
    int count = 0;
    for (const auto& user : users) {
      if (items != nullptr && count < capacity) {
        CopyField(items[count].client_id, sizeof(items[count].client_id), user.client_id);
        CopyField(items[count].display_name, sizeof(items[count].display_name), user.display_name);
      }
      ++count;
    }
    *total = count;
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
    WssClient::GetInstance().SendBusiness(payload);
  } catch (const std::exception& ex) {
    LOG_ERROR("{}", ex.what());
    return 1;
  }
  return 0;
}
