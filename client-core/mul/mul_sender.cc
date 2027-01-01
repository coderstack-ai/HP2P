#include "mul_sender.h"

#include "json.hpp"
#include "logger.h"

#include <boost/asio/ip/address_v4.hpp>
#include <boost/asio/ip/multicast.hpp>

#include <chrono>
#include <cstring>
#include <exception>
#include <stdexcept>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <iphlpapi.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#endif

std::vector<boost::asio::ip::address_v4> MulSender::ListLanIpv4() const {
  std::vector<boost::asio::ip::address_v4> addresses;

#if defined(_WIN32)
  ULONG size = 15 * 1024;
  std::vector<unsigned char> buffer(size);
  auto *adapters = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buffer.data());
  const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
  ULONG result = GetAdaptersAddresses(AF_INET, flags, nullptr, adapters, &size);
  if (result == ERROR_BUFFER_OVERFLOW) {
    buffer.resize(size);
    adapters = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buffer.data());
    result = GetAdaptersAddresses(AF_INET, flags, nullptr, adapters, &size);
  }
  if (result != ERROR_SUCCESS) {
    return addresses;
  }
  for (auto *adapter = adapters; adapter != nullptr; adapter = adapter->Next) {
    if (adapter->OperStatus != IfOperStatusUp || adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK) {
      continue;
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
      if (!iface_ipv4_.empty() && ipv4.to_string() != iface_ipv4_) {
        continue;
      }
      addresses.push_back(ipv4);
    }
  }
#else
  ifaddrs *interfaces = nullptr;
  if (getifaddrs(&interfaces) != 0) {
    return addresses;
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
    if (!iface_ipv4_.empty() && ipv4.to_string() != iface_ipv4_) {
      continue;
    }
    addresses.push_back(ipv4);
  }
  freeifaddrs(interfaces);
#endif

  return addresses;
}

MulSender &MulSender::GetInstance() {
  static MulSender instance;
  return instance;
}

MulSender::MulSender() : socket_(ioc_) {
  Start();
}

MulSender::~MulSender() { StopWorker(); }

void MulSender::Start() {
  if (worker_.joinable()) {
    return;
  }
  closing_.store(false);
  running_.store(false);
  worker_ = std::thread([this] { Run(); });
}

void MulSender::Shutdown() { StopWorker(); }

void MulSender::StopWorker() {
  closing_.store(true);
  ready_cv_.notify_all();
  work_.reset();
  ioc_.stop();
  boost::system::error_code ec;
  if (socket_.is_open()) {
    socket_.close(ec);
  }
  if (worker_.joinable()) {
    worker_.join();
  }
  if (announce_thread_.joinable()) {
    announce_thread_.join();
  }
  running_.store(false);
}

void MulSender::SetGroup(const std::string &group, unsigned short port) {
  if (port == 0) {
    throw std::runtime_error("invalid multicast port");
  }
  boost::system::error_code address_ec;
  const auto address = boost::asio::ip::make_address_v4(group, address_ec);
  if (address_ec || !address.is_multicast()) {
    throw std::runtime_error("invalid multicast address");
  }
  {
    std::lock_guard<std::mutex> lock(identity_mu_);
    group_ = group;
    port_ = port;
  }
  ready_cv_.notify_all();
}

void MulSender::SetClient(const std::string &client_id, const std::string &client_name) {
  {
    std::lock_guard<std::mutex> lock(identity_mu_);
    client_id_ = client_id;
    display_name_ = client_name;
  }
  if (running_.load()) {
    Announce();
  }
}

void MulSender::SetBroadcastType(const std::string &broadcast_type) {
  {
    std::lock_guard<std::mutex> lock(identity_mu_);
    broadcast_type_ = broadcast_type;
  }
  if (running_.load()) {
    Announce();
  }
}

void MulSender::SetServerName(const std::string &server_name) {
  {
    std::lock_guard<std::mutex> lock(identity_mu_);
    server_name_ = server_name;
  }
  if (running_.load()) {
    Announce();
  }
}

void MulSender::Run() {
  std::string group;
  unsigned short port = 0;
  {
    std::unique_lock<std::mutex> lock(identity_mu_);
    ready_cv_.wait(lock, [this] { return closing_.load() || (!group_.empty() && port_ != 0); });
    if (closing_.load()) {
      return;
    }
    group = group_;
    port = port_;
  }

  boost::system::error_code address_ec;
  const auto address = boost::asio::ip::make_address_v4(group, address_ec);
  if (address_ec || !address.is_multicast()) {
    LOG_ERROR("invalid multicast address");
    return;
  }

  writing_ = false;
  send_iface_ = 0;
  queue_.clear();
  interfaces_ = ListLanIpv4();
  target_ = boost::asio::ip::udp::endpoint(address, port);
  ioc_.restart();

  boost::system::error_code ec;
  socket_.open(boost::asio::ip::udp::v4(), ec);
  if (ec) {
    LOG_ERROR("mul open: {}", ec.message());
    return;
  }
  socket_.set_option(boost::asio::ip::multicast::hops(lan_hops_), ec);
  if (ec) {
    LOG_ERROR("mul hops: {}", ec.message());
    socket_.close(ec);
    return;
  }
  socket_.set_option(boost::asio::ip::multicast::enable_loopback(true), ec);
  if (ec) {
    LOG_ERROR("mul loopback: {}", ec.message());
    socket_.close(ec);
    return;
  }

  if (closing_.load()) {
    socket_.close(ec);
    return;
  }
  work_ = std::make_unique<boost::asio::executor_work_guard<boost::asio::io_context::executor_type>>(ioc_.get_executor());
  running_.store(true);
  announce_thread_ = std::thread([this] { AnnounceLoop(); });
  LOG_INFO("mul send {}:{}", group, port);
  ioc_.run();
}

void MulSender::SetInterface(const std::string &ipv4) {
  std::lock_guard<std::mutex> lock(identity_mu_);
  iface_ipv4_ = ipv4;
}

void MulSender::SetLanPort(unsigned short lan_port) {
  {
    std::lock_guard<std::mutex> lock(identity_mu_);
    lan_port_ = lan_port;
  }
  if (running_.load()) {
    Announce();
  }
}

void MulSender::AnnounceLoop() {
  while (!closing_.load() && running_.load()) {
    Announce();
    for (std::int64_t waited_ms = 0;
         waited_ms < announce_interval_ms_ && !closing_.load() && running_.load();
         waited_ms += 100) {
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
  }
}

void MulSender::Announce() {
  std::string payload;
  {
    std::lock_guard<std::mutex> lock(identity_mu_);
    if (client_id_.empty()) {
      return;
    }
    nlohmann::json body;
    body["id"] = client_id_;
    body["name"] = display_name_;
    body["type"] = broadcast_type_;
    body["server"] = server_name_;
    body["lan_port"] = lan_port_;
    payload = packet_header_ + body.dump();
  }
  try {
    Send(std::move(payload));
  } catch (const std::exception &ex) {
    LOG_ERROR("mul announce failed: {}", ex.what());
  }
}

void MulSender::Send(std::string payload) {
  if (!running_.load()) {
    throw std::runtime_error("multicast sender not started");
  }
  if (payload.size() > max_datagram_bytes_) {
    throw std::runtime_error("multicast message too large");
  }
  boost::asio::post(ioc_, [this, payload = std::move(payload)] {
    if (closing_.load()) {
      return;
    }
    queue_.push_back(std::move(payload));
    if (!writing_) {
      StartWrite();
    }
  });
}

void MulSender::StartWrite() {
  writing_ = true;
  boost::system::error_code ec;
  if (!interfaces_.empty()) {
    socket_.set_option(boost::asio::ip::multicast::outbound_interface(interfaces_[send_iface_]), ec);
    if (ec) {
      LOG_INFO("mul outbound: {}", ec.message());
    }
  }
  socket_.async_send_to(boost::asio::buffer(queue_.front()), target_, [this](const boost::system::error_code &send_ec, std::size_t) { OnSend(send_ec); });
}

void MulSender::OnSend(const boost::system::error_code &ec) {
  if (closing_.load()) {
    return;
  }
  if (ec) {
    LOG_INFO("mul send: {}", ec.message());
  }
  if (!interfaces_.empty() && send_iface_ + 1 < interfaces_.size()) {
    ++send_iface_;
    StartWrite();
    return;
  }
  send_iface_ = 0;
  queue_.pop_front();
  if (!queue_.empty()) {
    StartWrite();
    return;
  }
  writing_ = false;
}
