#include "client-core-export.h"

#include "ipv6_server.h"
#include "msg.h"
#include "mul.h"
#include "udp_client.h"
#include "wss_client.h"
#include "logger.h"

#include <cstring>
#include <mutex>
#include <stdexcept>
#include <string>

namespace {

std::mutex error_mu;
std::string last_error;

void SetLastError(const std::string& error) {
  std::lock_guard<std::mutex> lock(error_mu);
  last_error = error;
}

void CopyField(char* dest, std::size_t capacity, const std::string& src) {
  const std::size_t copy = src.size() < capacity - 1 ? src.size() : capacity - 1;
  if (copy > 0) {
    std::memcpy(dest, src.data(), copy);
  }
  dest[copy] = '\0';
}

}  // namespace

extern "C" int ClientCoreCreate(const char* connect_host, const char* server_name,
                                const char* client_id, const char* display_name,
                                const char* broadcast_type, ClientCoreBusinessFn fn, void* user) {
  try {
    if (!connect_host || !client_id) {
      throw std::runtime_error("missing host or client id");
    }
    if (!fn) {
      Msg::GetInstance().SetBusinessHandler(nullptr);
    } else {
      Msg::GetInstance().SetBusinessHandler(
          [fn, user](const std::string& payload) {
            fn(reinterpret_cast<const std::uint8_t*>(payload.data()),
               static_cast<std::uint32_t>(payload.size()), user);
          });
    }
    WssClient::GetInstance().SetBusinessHandler(
        [](const std::string& payload) { Msg::GetInstance().OnBusiness(payload); });
    Msg::GetInstance().Start(client_id);
    Ipv6Server::GetInstance().Start();
    const char* name = (server_name && server_name[0] != '\0') ? server_name : connect_host;
    Mul::GetInstance().Start(client_id, display_name ? display_name : "",
                             broadcast_type ? broadcast_type : "", name,
                             Msg::GetInstance().LanPort());
    UdpClient::GetInstance().Start(connect_host);
    WssClient::GetInstance().Start(connect_host, name, client_id, display_name ? display_name : "");
    SetLastError("");
  } catch (const std::exception& ex) {
    LOG_ERROR("{}", ex.what());
    SetLastError(ex.what());
    return 1;
  }
  return 0;
}

extern "C" int ClientCoreLastError(char* buffer, int capacity) {
  if (buffer == nullptr || capacity <= 0) {
    return 1;
  }
  std::lock_guard<std::mutex> lock(error_mu);
  CopyField(buffer, static_cast<std::size_t>(capacity), last_error);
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

extern "C" int ClientCoreSend(const char* peer_id, const std::uint8_t* data, std::uint32_t size) {
  try {
    if (!peer_id || peer_id[0] == '\0') {
      throw std::runtime_error("missing peer id");
    }
    if (!data && size > 0) {
      throw std::runtime_error("missing payload");
    }
    const std::string payload(size == 0 ? std::string()
                                        : std::string(reinterpret_cast<const char*>(data), size));
    Msg::GetInstance().Send(peer_id, payload);
    SetLastError("");
  } catch (const std::exception& ex) {
    LOG_ERROR("{}", ex.what());
    SetLastError(ex.what());
    return 1;
  }
  return 0;
}
