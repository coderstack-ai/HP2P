#include "ipv6_server.h"

#include "wss_client.h"
#include "logger.h"

#include <boost/asio/ip/address_v6.hpp>
#include <boost/asio/ip/v6_only.hpp>

#include <cstring>
#include <string>
#include <utility>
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

Ipv6Server& Ipv6Server::GetInstance() {
  static Ipv6Server instance;
  return instance;
}

Ipv6Server::Ipv6Server() : acceptor_(ioc_) {}

Ipv6Server::~Ipv6Server() { StopWorker(); }

void Ipv6Server::StopWorker() {
  closing_ = true;
  ioc_.stop();
  boost::system::error_code ec;
  if (acceptor_.is_open()) {
    acceptor_.close(ec);
  }
  if (worker_.joinable()) {
    worker_.join();
  }
  running_.store(false);
}

void Ipv6Server::SetAcceptHandler(std::function<void(boost::asio::ip::tcp::socket)> handler) {
  accept_handler_ = std::move(handler);
}

void Ipv6Server::Start() {
  if (running_.exchange(true)) {
    return;
  }

  const auto address = FindIpv6();
  if (address.is_unspecified()) {
    running_.store(false);
    LOG_INFO("no ipv6 address");
    return;
  }

  closing_ = false;
  boost::system::error_code ec;
  acceptor_.open(boost::asio::ip::tcp::v6(), ec);
  if (ec) {
    running_.store(false);
    LOG_ERROR("ipv6 open: {}", ec.message());
    return;
  }
  acceptor_.set_option(boost::asio::ip::v6_only(true), ec);
  acceptor_.set_option(boost::asio::socket_base::reuse_address(true), ec);
  acceptor_.bind(boost::asio::ip::tcp::endpoint(address, 0), ec);
  if (ec) {
    const auto bind_ec = ec;
    acceptor_.close(ec);
    running_.store(false);
    LOG_ERROR("ipv6 bind: {}", bind_ec.message());
    return;
  }
  acceptor_.listen(boost::asio::socket_base::max_listen_connections, ec);
  if (ec) {
    const auto listen_ec = ec;
    acceptor_.close(ec);
    running_.store(false);
    LOG_ERROR("ipv6 listen: {}", listen_ec.message());
    return;
  }

  const auto local = acceptor_.local_endpoint(ec);
  if (ec) {
    acceptor_.close(ec);
    running_.store(false);
    LOG_ERROR("ipv6 endpoint: {}", ec.message());
    return;
  }

  const auto text = address.to_string();
  WssClient::GetInstance().SetIpv6Info(text, local.port());
  LOG_INFO("ipv6 listen [{}]:{}", text, local.port());

  ioc_.restart();
  DoAccept();
  worker_ = std::thread([this] { ioc_.run(); });
}

void Ipv6Server::DoAccept() {
  if (closing_) {
    return;
  }
  acceptor_.async_accept([this](const boost::system::error_code& ec, boost::asio::ip::tcp::socket socket) {
    OnAccept(ec, std::move(socket));
  });
}

void Ipv6Server::OnAccept(const boost::system::error_code& ec, boost::asio::ip::tcp::socket socket) {
  if (closing_) {
    return;
  }
  if (ec) {
    if (ec != boost::asio::error::operation_aborted) {
      LOG_INFO("ipv6 accept: {}", ec.message());
      DoAccept();
    }
    return;
  }

  boost::system::error_code endpoint_ec;
  const auto remote = socket.remote_endpoint(endpoint_ec);
  if (!endpoint_ec) {
    LOG_INFO("ipv6 accept [{}]:{}", remote.address().to_string(), remote.port());
  }
  if (accept_handler_) {
    accept_handler_(std::move(socket));
  } else {
    socket.close(endpoint_ec);
  }
  DoAccept();
}
