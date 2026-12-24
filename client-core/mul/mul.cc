#include "mul.h"

#include "mul_receiver.h"
#include "mul_sender.h"

#include <boost/asio/ip/address_v4.hpp>

#include <cstring>
#include <vector>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <windows.h>
#else
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#endif

Mul &Mul::GetInstance() {
  static Mul instance;
  return instance;
}

Mul::Mul() {
  MulReceiver::GetInstance();
  MulSender::GetInstance();
  Start();
}

void Mul::Start() {
  MulReceiver::GetInstance().Start();
  MulSender::GetInstance().Start();
  MulReceiver::GetInstance().SetGroup(group_, port_);
  MulSender::GetInstance().SetGroup(group_, port_);
}

void Mul::Shutdown() {
  MulReceiver::GetInstance().Shutdown();
  MulSender::GetInstance().Shutdown();
}

void Mul::SetClient(const std::string &client_id, const std::string &client_name) {
  client_id_ = client_id;
  client_name_ = client_name;
  MulReceiver::GetInstance().SetClient(client_id);
  MulSender::GetInstance().SetClient(client_id, client_name);
}
void Mul::SetBroadcastType(const std::string &broadcast_type) {
  broadcast_type_ = broadcast_type;
  MulReceiver::GetInstance().SetBroadcastType(broadcast_type);
  MulSender::GetInstance().SetBroadcastType(broadcast_type);
}
void Mul::SetServerName(const std::string &server_name) {
  server_name_ = server_name;
  MulReceiver::GetInstance().SetServerName(server_name);
  MulSender::GetInstance().SetServerName(server_name);
}
void Mul::SetLanPort(unsigned short lan_port) { MulSender::GetInstance().SetLanPort(lan_port); }

std::vector<MulAdapter> Mul::ListAdapters() const {
  std::vector<MulAdapter> adapters;

#if defined(_WIN32)
  ULONG size = 15 * 1024;
  std::vector<unsigned char> buffer(size);
  auto *rows = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buffer.data());
  const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
  ULONG result = GetAdaptersAddresses(AF_INET, flags, nullptr, rows, &size);
  if (result == ERROR_BUFFER_OVERFLOW) {
    buffer.resize(size);
    rows = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buffer.data());
    result = GetAdaptersAddresses(AF_INET, flags, nullptr, rows, &size);
  }
  if (result != ERROR_SUCCESS) {
    return adapters;
  }
  for (auto *adapter = rows; adapter != nullptr; adapter = adapter->Next) {
    if (adapter->OperStatus != IfOperStatusUp || adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK) {
      continue;
    }
    std::string name;
    if (adapter->FriendlyName != nullptr) {
      const int bytes = WideCharToMultiByte(CP_UTF8, 0, adapter->FriendlyName, -1, nullptr, 0, nullptr, nullptr);
      if (bytes > 1) {
        name.resize(static_cast<std::size_t>(bytes - 1));
        WideCharToMultiByte(CP_UTF8, 0, adapter->FriendlyName, -1, name.data(), bytes, nullptr, nullptr);
      }
    }
    for (auto *unicast = adapter->FirstUnicastAddress; unicast != nullptr; unicast = unicast->Next) {
      if (unicast->Address.lpSockaddr == nullptr || unicast->Address.lpSockaddr->sa_family != AF_INET) {
        continue;
      }
      const auto *raw = reinterpret_cast<sockaddr_in *>(unicast->Address.lpSockaddr);
      boost::asio::ip::address_v4::bytes_type bytes{};
      std::memcpy(bytes.data(), &raw->sin_addr, bytes.size());
      const auto ipv4 = boost::asio::ip::address_v4(bytes);
      if (ipv4.is_unspecified() || ipv4.is_loopback() || ipv4.is_multicast()) {
        continue;
      }
      adapters.push_back(MulAdapter{name, ipv4.to_string()});
    }
  }
#else
  ifaddrs *interfaces = nullptr;
  if (getifaddrs(&interfaces) != 0) {
    return adapters;
  }
  for (auto *item = interfaces; item != nullptr; item = item->ifa_next) {
    if (item->ifa_addr == nullptr || item->ifa_addr->sa_family != AF_INET) {
      continue;
    }
    if ((item->ifa_flags & IFF_UP) == 0 || (item->ifa_flags & IFF_LOOPBACK) != 0) {
      continue;
    }
    const auto *raw = reinterpret_cast<sockaddr_in *>(item->ifa_addr);
    boost::asio::ip::address_v4::bytes_type bytes{};
    std::memcpy(bytes.data(), &raw->sin_addr, bytes.size());
    const auto ipv4 = boost::asio::ip::address_v4(bytes);
    if (ipv4.is_unspecified() || ipv4.is_loopback() || ipv4.is_multicast()) {
      continue;
    }
    adapters.push_back(MulAdapter{item->ifa_name == nullptr ? std::string() : item->ifa_name, ipv4.to_string()});
  }
  freeifaddrs(interfaces);
#endif

  return adapters;
}

void Mul::SetInterface(const std::string &ipv4) {
  iface_ipv4_ = ipv4;
  Shutdown();
  MulReceiver::GetInstance().SetInterface(ipv4);
  MulSender::GetInstance().SetInterface(ipv4);
  MulReceiver::GetInstance().ClearUsers();
  Start();
  if (!client_id_.empty()) {
    SetClient(client_id_, client_name_);
  }
  if (!broadcast_type_.empty()) {
    SetBroadcastType(broadcast_type_);
  }
  if (!server_name_.empty()) {
    SetServerName(server_name_);
  }
}

std::string Mul::GetInterface() const { return iface_ipv4_; }

std::vector<MulUser> Mul::GetUsers() {
  std::vector<MulUser> users;
  for (const auto &client : MulReceiver::GetInstance().GetUsers()) {
    users.push_back(MulUser{client.client_id, client.display_name, client.lan_ipv4, client.lan_port});
  }
  return users;
}
