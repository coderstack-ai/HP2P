#include "client-core-export.h"

#include "logger.h"
#include "msg.h"
#include "mul.h"
#include "tcp_client.h"
#include "udp_client.h"
#include "wss_client.h"

#include <chrono>
#include <cstring>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>

static std::mutex error_mu;
static std::string last_error;

static void SetLastError(const std::string &error) {
  std::lock_guard<std::mutex> lock(error_mu);
  last_error = error;
}

static void CopyField(char *dest, std::size_t capacity, const std::string &src) {
  const std::size_t copy = src.size() < capacity - 1 ? src.size() : capacity - 1;
  if (copy > 0) {
    std::memcpy(dest, src.data(), copy);
  }
  dest[copy] = '\0';
}

extern "C" int ClientCoreInit() {
  try {
    Mul::GetInstance().Start();
    UdpClient::GetInstance().Start();
    TcpClient::GetInstance().Start();
    WssClient::GetInstance().Start();
    Msg::GetInstance().Start();
  } catch (const std::exception &ex) {
    LOG_ERROR("{}", ex.what());
    SetLastError(ex.what());
    return 1;
  }
  return 0;
}

extern "C" int ClientCoreDeinit() {
  try {
    WssClient::GetInstance().Shutdown();
    TcpClient::GetInstance().Shutdown();
    UdpClient::GetInstance().Shutdown();
    Msg::GetInstance().Shutdown();
    Mul::GetInstance().Shutdown();
    SetLastError("");
  } catch (const std::exception &ex) {
    LOG_ERROR("{}", ex.what());
    SetLastError(ex.what());
    return 1;
  }
  return 0;
}

extern "C" int ClientCoreCreate(const char *connect_host, const char *server_name, const char *client_id, const char *client_name, const char *broadcast_type,
                                ClientCoreBusinessFn fn) {
  try {
    LOG_INFO("client_id={}, client_name={}, broadcast_type={}, server_name={}", client_id, client_name, broadcast_type, server_name);

    Mul::GetInstance().SetClient(client_id, client_name);
    Mul::GetInstance().SetBroadcastType(broadcast_type);
    Mul::GetInstance().SetServerName(server_name);
    Msg::GetInstance().SetClientId(client_id);
    if (!fn) {
      Msg::GetInstance().SetBusinessHandler(nullptr);
    } else {
      Msg::GetInstance().SetBusinessHandler([fn](const std::string &payload) {
        fn(reinterpret_cast<const std::uint8_t *>(payload.data()), static_cast<std::uint32_t>(payload.size()), nullptr);
      });
    }
    WssClient::GetInstance().SetClient(client_id, client_name);
    WssClient::GetInstance().SetHost(connect_host, server_name);

    for (int i = 0; i < 150; i++) {
      if (WssClient::GetInstance().IsLoggedIn()) {
        return 0;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    if (WssClient::GetInstance().IsLoggedIn()) {
      return 0;
    }
    SetLastError(WssClient::GetInstance().GetLoginError());
    return 1;
  } catch (const std::exception &ex) {
    LOG_ERROR("{}", ex.what());
    SetLastError(ex.what());
    return 1;
  }
  return 0;
}

extern "C" int ClientCoreLastError(char *buffer, int capacity) {
  if (buffer == nullptr || capacity <= 0) {
    return 1;
  }
  std::lock_guard<std::mutex> lock(error_mu);
  CopyField(buffer, static_cast<std::size_t>(capacity), last_error);
  return 0;
}

extern "C" int ClientCoreGetLanUsers(ClientLanUser *items, int capacity, int *total) {
  try {
    if (total == nullptr || capacity < 0 || (capacity > 0 && items == nullptr)) {
      throw std::runtime_error("invalid lan user buffer");
    }
    const auto users = Mul::GetInstance().GetUsers();
    int count = 0;
    for (const auto &user : users) {
      if (items != nullptr && count < capacity) {
        std::memset(&items[count], 0, sizeof(items[count]));
        CopyField(items[count].client_id, sizeof(items[count].client_id), user.client_id);
        CopyField(items[count].display_name, sizeof(items[count].display_name), user.display_name);
        CopyField(items[count].lan_ipv4, sizeof(items[count].lan_ipv4), user.lan_ipv4);
        items[count].lan_port = user.lan_port;
      }
      ++count;
    }
    *total = count;
  } catch (const std::exception &ex) {
    LOG_ERROR("{}", ex.what());
    return 1;
  }
  return 0;
}

extern "C" int ClientCoreGetLanAdapters(ClientLanAdapter *items, int capacity, int *total) {
  try {
    if (total == nullptr || capacity < 0 || (capacity > 0 && items == nullptr)) {
      throw std::runtime_error("invalid lan adapter buffer");
    }
    const auto adapters = Mul::GetInstance().ListAdapters();
    int count = 0;
    for (const auto &adapter : adapters) {
      if (items != nullptr && count < capacity) {
        std::memset(&items[count], 0, sizeof(items[count]));
        CopyField(items[count].name, sizeof(items[count].name), adapter.name);
        CopyField(items[count].ipv4, sizeof(items[count].ipv4), adapter.ipv4);
      }
      ++count;
    }
    *total = count;
  } catch (const std::exception &ex) {
    LOG_ERROR("{}", ex.what());
    return 1;
  }
  return 0;
}

extern "C" int ClientCoreSetLanAdapter(const char *ipv4) {
  try {
    Mul::GetInstance().SetInterface(ipv4 == nullptr ? "" : ipv4);
    SetLastError("");
  } catch (const std::exception &ex) {
    LOG_ERROR("{}", ex.what());
    SetLastError(ex.what());
    return 1;
  }
  return 0;
}

extern "C" int ClientCoreSend(const char *account_id, const std::uint8_t *data, std::uint32_t size, char *via, int via_capacity) {
  try {
    if (!account_id) {
      throw std::runtime_error("missing account id");
    }
    if (!data && size > 0) {
      throw std::runtime_error("missing payload");
    }
    const std::string payload(size == 0 ? std::string() : std::string(reinterpret_cast<const char *>(data), size));
    const std::string sent_via = Msg::GetInstance().Send(account_id, payload);
    if (via != nullptr && via_capacity > 0) {
      const std::size_t copy = sent_via.size() < static_cast<std::size_t>(via_capacity - 1) ? sent_via.size() : static_cast<std::size_t>(via_capacity - 1);
      if (copy > 0) {
        std::memcpy(via, sent_via.data(), copy);
      }
      via[copy] = '\0';
    }
    SetLastError("");
  } catch (const std::exception &ex) {
    LOG_ERROR("{}", ex.what());
    SetLastError(ex.what());
    return 1;
  }
  return 0;
}

extern "C" int ClientCoreSetMediaHandler(ClientCoreMediaFn fn, void *user) {
  try {
    if (!fn) {
      Msg::GetInstance().SetMediaHandler(nullptr);
    } else {
      Msg::GetInstance().SetMediaHandler([fn, user](const std::string &account_id, const std::string &kind, const std::string &name, const std::string &bytes) {
        fn(account_id.c_str(), kind.c_str(), name.c_str(), reinterpret_cast<const std::uint8_t *>(bytes.data()), static_cast<std::uint32_t>(bytes.size()), user);
      });
    }
    SetLastError("");
  } catch (const std::exception &ex) {
    LOG_ERROR("{}", ex.what());
    SetLastError(ex.what());
    return 1;
  }
  return 0;
}

extern "C" int ClientCoreSetMediaProgressHandler(ClientCoreMediaProgressFn fn, void *user) {
  try {
    if (!fn) {
      Msg::GetInstance().SetMediaProgressHandler(nullptr);
    } else {
      Msg::GetInstance().SetMediaProgressHandler([fn, user](const std::string &account_id, const std::string &kind, const std::string &name, std::uint32_t received, std::uint32_t total) {
        fn(account_id.c_str(), kind.c_str(), name.c_str(), received, total, user);
      });
    }
    SetLastError("");
  } catch (const std::exception &ex) {
    LOG_ERROR("{}", ex.what());
    SetLastError(ex.what());
    return 1;
  }
  return 0;
}

extern "C" int ClientCoreSetMediaSendProgressHandler(ClientCoreMediaProgressFn fn, void *user) {
  try {
    if (!fn) {
      Msg::GetInstance().SetMediaSendProgressHandler(nullptr);
    } else {
      Msg::GetInstance().SetMediaSendProgressHandler([fn, user](const std::string &account_id, const std::string &kind, const std::string &name, std::uint32_t sent, std::uint32_t total) {
        fn(account_id.c_str(), kind.c_str(), name.c_str(), sent, total, user);
      });
    }
    SetLastError("");
  } catch (const std::exception &ex) {
    LOG_ERROR("{}", ex.what());
    SetLastError(ex.what());
    return 1;
  }
  return 0;
}

extern "C" int ClientCoreSendMedia(const char *account_id, const char *kind, const char *name, const std::uint8_t *data, std::uint32_t size, char *via, int via_capacity) {
  try {
    if (!account_id || !kind || !name) {
      throw std::runtime_error("missing media target");
    }
    if (!data && size > 0) {
      throw std::runtime_error("missing payload");
    }
    const std::string bytes(size == 0 ? std::string() : std::string(reinterpret_cast<const char *>(data), size));
    const std::string sent_via = Msg::GetInstance().SendMedia(account_id, kind, name, bytes);
    if (via != nullptr && via_capacity > 0) {
      const std::size_t copy = sent_via.size() < static_cast<std::size_t>(via_capacity - 1) ? sent_via.size() : static_cast<std::size_t>(via_capacity - 1);
      if (copy > 0) {
        std::memcpy(via, sent_via.data(), copy);
      }
      via[copy] = '\0';
    }
    SetLastError("");
  } catch (const std::exception &ex) {
    LOG_ERROR("{}", ex.what());
    SetLastError(ex.what());
    return 1;
  }
  return 0;
}

extern "C" int ClientCoreSetStreamHandler(ClientCoreStreamFn fn, void *user) {
  try {
    if (!fn) {
      Msg::GetInstance().SetStreamHandler(nullptr);
    } else {
      Msg::GetInstance().SetStreamHandler(
          [fn, user](const std::string &account_id, int kind, const std::uint8_t *data, std::uint32_t size) { fn(account_id.c_str(), kind, data, size, user); });
    }
    SetLastError("");
  } catch (const std::exception &ex) {
    LOG_ERROR("{}", ex.what());
    SetLastError(ex.what());
    return 1;
  }
  return 0;
}

extern "C" int ClientCoreSendStream(const char *account_id, int kind, const std::uint8_t *data, std::uint32_t size) {
  try {
    if (!account_id) {
      throw std::runtime_error("missing account id");
    }
    if (!Msg::GetInstance().SendRealtime(account_id, kind, data, size)) {
      throw std::runtime_error("quic stream send failed");
    }
    SetLastError("");
  } catch (const std::exception &ex) {
    LOG_ERROR("{}", ex.what());
    SetLastError(ex.what());
    return 1;
  }
  return 0;
}
