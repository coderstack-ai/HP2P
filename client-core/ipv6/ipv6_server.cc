#include "ipv6_server.h"

#include "logger.h"

#include <boost/asio/ip/address_v6.hpp>

#include <cstring>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#else
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif

namespace {

int AddressRank(const boost::asio::ip::address_v6& address) {
  if (address.is_unspecified() || address.is_loopback() || address.is_link_local() ||
      address.is_multicast() || address.is_v4_mapped()) {
    return 0;
  }
  const auto bytes = address.to_bytes();
  if ((bytes[0] & 0xfe) == 0xfc) {
    return 1;
  }
  return 2;
}

boost::asio::ip::address_v6 FindIpv6() {
  boost::asio::ip::address_v6 best;
  int best_rank = 0;

#if defined(_WIN32)
  ULONG size = 15 * 1024;
  std::vector<unsigned char> buffer(size);
  auto* addresses = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
  const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
  ULONG result = GetAdaptersAddresses(AF_INET6, flags, nullptr, addresses, &size);
  if (result == ERROR_BUFFER_OVERFLOW) {
    buffer.resize(size);
    addresses = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
    result = GetAdaptersAddresses(AF_INET6, flags, nullptr, addresses, &size);
  }
  if (result != ERROR_SUCCESS) {
    return {};
  }
  for (auto* adapter = addresses; adapter != nullptr; adapter = adapter->Next) {
    if (adapter->OperStatus != IfOperStatusUp) {
      continue;
    }
    for (auto* unicast = adapter->FirstUnicastAddress; unicast != nullptr; unicast = unicast->Next) {
      if (unicast->Address.lpSockaddr == nullptr ||
          unicast->Address.lpSockaddr->sa_family != AF_INET6) {
        continue;
      }
      const auto* address = reinterpret_cast<sockaddr_in6*>(unicast->Address.lpSockaddr);
      boost::asio::ip::address_v6::bytes_type bytes{};
      std::memcpy(bytes.data(), &address->sin6_addr, bytes.size());
      const auto ipv6 = boost::asio::ip::address_v6(bytes, address->sin6_scope_id);
      int rank = AddressRank(ipv6);
      if (rank == 2 && unicast->SuffixOrigin == IpSuffixOriginRandom) {
        rank = 1;
      }
      if (rank > best_rank) {
        best = ipv6;
        best_rank = rank;
      }
    }
  }
#else
  ifaddrs* interfaces = nullptr;
  if (getifaddrs(&interfaces) != 0) {
    return {};
  }
  for (auto* item = interfaces; item != nullptr; item = item->ifa_next) {
    if (item->ifa_addr == nullptr || item->ifa_addr->sa_family != AF_INET6) {
      continue;
    }
    if ((item->ifa_flags & IFF_UP) == 0) {
      continue;
    }
    const auto* address = reinterpret_cast<sockaddr_in6*>(item->ifa_addr);
    boost::asio::ip::address_v6::bytes_type bytes{};
    std::memcpy(bytes.data(), &address->sin6_addr, bytes.size());
    const auto ipv6 = boost::asio::ip::address_v6(bytes, address->sin6_scope_id);
    const int rank = AddressRank(ipv6);
    if (rank > best_rank) {
      best = ipv6;
      best_rank = rank;
    }
  }
  freeifaddrs(interfaces);
#endif

  if (best_rank == 0) {
    return {};
  }
  return best;
}

} // namespace

Ipv6Server &Ipv6Server::GetInstance() {
  static Ipv6Server instance;
  return instance;
}

void Ipv6Server::Start() {
  if (!address_.empty()) {
    return;
  }
  const auto address = FindIpv6();
  if (address.is_unspecified()) {
    LOG_INFO("no ipv6 address");
    return;
  }
  address_ = address.to_string();
  LOG_INFO("ipv6 address [{}]", address_);
}

std::string Ipv6Server::Address() const { return address_; }
