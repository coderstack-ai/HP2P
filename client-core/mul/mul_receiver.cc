#include "mul_receiver.h"

#include "json.hpp"
#include "logger.h"

#include <boost/asio/ip/address_v4.hpp>
#include <boost/asio/ip/multicast.hpp>

#include <chrono>
#include <cstring>
#include <stdexcept>
#include <vector>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#else
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#endif

std::vector<boost::asio::ip::address_v4> MulReceiver::ListLanIpv4() const {
  std::vector<boost::asio::ip::address_v4> addresses;

#if defined(_WIN32)
  ULONG size = 15 * 1024;
  std::vector<unsigned char> buffer(size);
  auto *adapters = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buffer.data());
  const ULONG flags =
      GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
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
    if (adapter->OperStatus != IfOperStatusUp ||
        adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK) {
      continue;
    }
    for (auto *unicast = adapter->FirstUnicastAddress; unicast != nullptr;
         unicast = unicast->Next) {
      if (unicast->Address.lpSockaddr == nullptr ||
          unicast->Address.lpSockaddr->sa_family != AF_INET) {
        continue;
      }
      const auto *raw =
          reinterpret_cast<sockaddr_in *>(unicast->Address.lpSockaddr);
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
    if ((item->ifa_flags & IFF_UP) == 0 ||
        (item->ifa_flags & IFF_LOOPBACK) != 0) {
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

MulReceiver& MulReceiver::GetInstance() {
  static MulReceiver instance;
  return instance;
}

MulReceiver::MulReceiver() : socket_(ioc_), retry_timer_(ioc_) {
  Start();
}

MulReceiver::~MulReceiver() { StopWorker(); }

void MulReceiver::Start() {
  if (worker_.joinable()) {
    return;
  }
  closing_.store(false);
  running_.store(false);
  worker_ = std::thread([this] { Run(); });
}

void MulReceiver::Shutdown() { StopWorker(); }

void MulReceiver::StopWorker() {
  closing_.store(true);
  ready_cv_.notify_all();
  work_.reset();
  ioc_.stop();
  boost::system::error_code ec;
  retry_timer_.cancel();
  if (socket_.is_open()) {
    socket_.close(ec);
  }
  if (worker_.joinable()) {
    worker_.join();
  }
  running_.store(false);
}

void MulReceiver::SetGroup(const std::string& group, unsigned short port) {
  if (port == 0) {
    throw std::runtime_error("invalid multicast port");
  }
  boost::system::error_code address_ec;
  const auto address = boost::asio::ip::make_address_v4(group, address_ec);
  if (address_ec || !address.is_multicast()) {
    throw std::runtime_error("invalid multicast address");
  }
  {
    std::lock_guard<std::mutex> lock(mu_);
    group_ = group;
    port_ = port;
  }
  ready_cv_.notify_all();
}

void MulReceiver::SetClient(const std::string& client_id) {
  std::lock_guard<std::mutex> lock(mu_);
  client_id_ = client_id;
}

void MulReceiver::SetBroadcastType(const std::string& broadcast_type) {
  std::lock_guard<std::mutex> lock(mu_);
  broadcast_type_ = broadcast_type;
}

void MulReceiver::SetServerName(const std::string& server_name) {
  std::lock_guard<std::mutex> lock(mu_);
  server_name_ = server_name;
}

void MulReceiver::SetInterface(const std::string& ipv4) {
  std::lock_guard<std::mutex> lock(mu_);
  iface_ipv4_ = ipv4;
}

void MulReceiver::ClearUsers() {
  std::lock_guard<std::mutex> lock(mu_);
  users_.clear();
}

void MulReceiver::Run() {
  std::string group;
  unsigned short port = 0;
  {
    std::unique_lock<std::mutex> lock(mu_);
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

  ioc_.restart();

  boost::system::error_code ec;
  socket_.open(boost::asio::ip::udp::v4(), ec);
  if (ec) {
    LOG_ERROR("mul open: {}", ec.message());
    return;
  }
  socket_.set_option(boost::asio::socket_base::reuse_address(true), ec);
  if (ec) {
    LOG_ERROR("mul reuse: {}", ec.message());
    socket_.close(ec);
    return;
  }
  socket_.bind(boost::asio::ip::udp::endpoint(boost::asio::ip::udp::v4(), port), ec);
  if (ec) {
    LOG_ERROR("mul bind: {}", ec.message());
    socket_.close(ec);
    return;
  }

  bool joined = false;
  boost::system::error_code join_ec;
  for (const auto& iface : ListLanIpv4()) {
    socket_.set_option(boost::asio::ip::multicast::join_group(address, iface), ec);
    if (ec) {
      join_ec = ec;
      LOG_INFO("mul join {}: {}", iface.to_string(), ec.message());
      continue;
    }
    joined = true;
  }
  if (!joined) {
    socket_.set_option(boost::asio::ip::multicast::join_group(address), ec);
    if (ec) {
      LOG_ERROR("mul join: {}", (join_ec ? join_ec : ec).message());
      socket_.close(ec);
      return;
    }
  }

  if (closing_.load()) {
    socket_.close(ec);
    return;
  }
  work_ = std::make_unique<boost::asio::executor_work_guard<boost::asio::io_context::executor_type>>(
      ioc_.get_executor());
  running_.store(true);
  DoReceive();
  LOG_INFO("mul recv {}:{}", group, port);
  ioc_.run();
}

std::vector<MulClient> MulReceiver::GetUsers() {
  std::lock_guard<std::mutex> lock(mu_);
  ExpireUsers(NowMs());
  std::vector<MulClient> users;
  users.reserve(users_.size());
  for (const auto& entry : users_) {
    users.push_back(entry.second);
  }
  return users;
}

void MulReceiver::DoReceive() {
  if (closing_.load()) {
    return;
  }
  socket_.async_receive_from(
      boost::asio::buffer(buffer_), remote_,
      [this](const boost::system::error_code& ec, std::size_t bytes) { OnReceive(ec, bytes); });
}

void MulReceiver::RetryReceive() {
  if (closing_.load()) {
    return;
  }
  retry_timer_.expires_after(std::chrono::milliseconds(200));
  retry_timer_.async_wait([this](const boost::system::error_code& ec) {
    if (ec || closing_.load()) {
      return;
    }
    DoReceive();
  });
}

void MulReceiver::OnReceive(const boost::system::error_code& ec, std::size_t bytes) {
  if (closing_.load()) {
    return;
  }
  if (ec) {
    if (ec != boost::asio::error::operation_aborted) {
      LOG_INFO("mul recv: {}", ec.message());
      RetryReceive();
    }
    return;
  }

  try {
    HandlePayload(std::string(buffer_.data(), bytes), remote_.address().to_string());
  } catch (const std::exception& ex) {
    LOG_INFO("mul payload: {}", ex.what());
  }
  DoReceive();
}

void MulReceiver::HandlePayload(const std::string& payload, const std::string& ipv4) {
  if (payload.rfind(packet_header_, 0) != 0) {
    return;
  }
  const auto body = nlohmann::json::parse(payload.substr(packet_header_.size()), nullptr, false);
  if (body.is_discarded() || !body.contains("id") || !body["id"].is_string()) {
    return;
  }
  const std::string client_id = body["id"].get<std::string>();
  std::string display_name;
  if (body.contains("name") && body["name"].is_string()) {
    display_name = body["name"].get<std::string>();
  }
  std::string broadcast_type;
  if (body.contains("type") && body["type"].is_string()) {
    broadcast_type = body["type"].get<std::string>();
  }
  std::string server_name;
  if (body.contains("server") && body["server"].is_string()) {
    server_name = body["server"].get<std::string>();
  }
  if (client_id.empty() || !IsClientId(client_id) || display_name.size() > 127) {
    return;
  }
  unsigned short lan_port = 0;
  if (body.contains("lan_port")) {
    if (!body["lan_port"].is_number_integer()) {
      return;
    }
    const auto port = body["lan_port"].get<std::int64_t>();
    if (port < 0 || port > 65535) {
      return;
    }
    lan_port = static_cast<unsigned short>(port);
  }
  std::lock_guard<std::mutex> lock(mu_);
  if (client_id == client_id_ || broadcast_type != broadcast_type_ ||
      server_name != server_name_) {
    return;
  }
  const auto found = users_.find(client_id);
  const bool keep_ip = found != users_.end() && !found->second.lan_ipv4.empty() &&
                       SharesLocalSubnet(found->second.lan_ipv4) &&
                       !SharesLocalSubnet(ipv4);
  MulClient& user = users_[client_id];
  user.client_id = client_id;
  user.display_name = display_name;
  if (!keep_ip) {
    user.lan_ipv4 = ipv4;
  }
  user.lan_port = lan_port;
  user.seen_at_ms = NowMs();
  LOG_INFO("{} mul {}:{}", user.lan_ipv4, client_id, user.lan_port);
}

void MulReceiver::ExpireUsers(std::int64_t now_ms) {
  for (auto it = users_.begin(); it != users_.end();) {
    if (now_ms - it->second.seen_at_ms > lan_expire_ms_) {
      it = users_.erase(it);
    } else {
      ++it;
    }
  }
}

std::int64_t MulReceiver::NowMs() const {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

bool MulReceiver::SameSubnet24(const std::string& left, const std::string& right) const {
  boost::system::error_code left_ec;
  boost::system::error_code right_ec;
  const auto left_addr = boost::asio::ip::make_address_v4(left, left_ec);
  const auto right_addr = boost::asio::ip::make_address_v4(right, right_ec);
  if (left_ec || right_ec) {
    return false;
  }
  const auto left_bytes = left_addr.to_bytes();
  const auto right_bytes = right_addr.to_bytes();
  return left_bytes[0] == right_bytes[0] && left_bytes[1] == right_bytes[1] &&
         left_bytes[2] == right_bytes[2];
}

bool MulReceiver::SharesLocalSubnet(const std::string& ipv4) const {
  for (const auto& local : ListLanIpv4()) {
    if (SameSubnet24(ipv4, local.to_string())) {
      return true;
    }
  }
  return false;
}

bool MulReceiver::IsClientId(const std::string& id) const {
  if (id.size() < 6 || id.size() > 12) {
    return false;
  }
  for (char ch : id) {
    if (ch < '0' || ch > '9') {
      return false;
    }
  }
  return true;
}
