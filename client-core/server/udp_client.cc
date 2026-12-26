#include "udp_client.h"

#include "logger.h"
#include "udp/udp.pb.h"
#include "wss_client.h"

#include <boost/asio/buffer.hpp>
#include <boost/asio/error.hpp>
#include <boost/asio/ip/address.hpp>

#include <chrono>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

std::int64_t UdpClient::NowMs() const { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }

std::string UdpClient::EndpointIp(const boost::asio::ip::udp::endpoint &endpoint) const {
  const auto address = endpoint.address();
  if (address.is_v6() && address.to_v6().is_v4_mapped()) {
    return boost::asio::ip::make_address_v4(boost::asio::ip::v4_mapped, address.to_v6()).to_string();
  }
  return address.to_string();
}

bool UdpClient::IsIpv4Endpoint(const boost::asio::ip::udp::endpoint &endpoint) const {
  const auto address = endpoint.address();
  return address.is_v4() || (address.is_v6() && address.to_v6().is_v4_mapped());
}

UdpClient &UdpClient::GetInstance() {
  static UdpClient instance;
  return instance;
}

UdpClient::UdpClient() : resolver_(ioc_), socket_(ioc_), lan_socket_(ioc_), timer_(ioc_) { Start(); }

UdpClient::~UdpClient() { StopWorker(); }

void UdpClient::Start() {
  if (worker_.joinable()) {
    return;
  }
  stopping_.store(false);
  closing_.store(false);
  loop_started_.store(false);
  running_.store(true);
  ioc_.restart();
  work_ = std::make_unique<boost::asio::executor_work_guard<boost::asio::io_context::executor_type>>(ioc_.get_executor());
  worker_ = std::thread([this] { Run(); });
}

void UdpClient::Shutdown() { StopWorker(); }

void UdpClient::Run() {
  {
    std::unique_lock<std::mutex> lock(server_mu_);
    ready_cv_.wait(lock, [this] { return stopping_.load() || (!server_host_.empty() && server_port_ != 0); });
    if (stopping_.load()) {
      return;
    }
  }
  loop_started_.store(true);
  OpenSocket();
  OpenLanChannel();
  DoReceive();
  BeginConnect();
  ioc_.run();
}

void UdpClient::StopWorker() {
  stopping_.store(true);
  closing_.store(true);
  ready_cv_.notify_all();
  work_.reset();
  ioc_.stop();
  boost::system::error_code ec;
  timer_.cancel();
  if (socket_.is_open()) {
    socket_.close(ec);
  }
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    local_port_ = 0;
  }
  if (lan_socket_.is_open()) {
    lan_socket_.close(ec);
  }
  if (worker_.joinable()) {
    worker_.join();
  }
  running_.store(false);
}

void UdpClient::Fail(const std::string &reason) {
  if (stopping_.load()) {
    return;
  }
  if (closing_.exchange(true)) {
    return;
  }
  timer_.cancel();
  ++resolve_id_;
  if (!reason.empty()) {
    LOG_INFO("{} udp close: {}", remote_.empty() ? server_host_ : remote_, reason);
  }
  ArmReconnect();
}

void UdpClient::ArmReconnect() {
  if (stopping_.load()) {
    return;
  }
  std::string host;
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    host = server_host_;
  }
  LOG_INFO("{} udp reconnect after {}s", host, reconnect_interval_.count());
  timer_.expires_after(reconnect_interval_);
  timer_.async_wait([this](const boost::system::error_code &ec) { OnReconnect(ec); });
}

void UdpClient::OnReconnect(const boost::system::error_code &ec) {
  if (ec || stopping_.load()) {
    return;
  }
  BeginConnect();
}

void UdpClient::BeginConnect() {
  closing_.store(false);
  std::string host;
  unsigned short port = 0;
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    remote_.clear();
    server_ = {};
    host = server_host_;
    port = server_port_;
  }
  if (!host.empty() && port != 0) {
    DoResolve();
  }
}

void UdpClient::Restart() {
  if (stopping_.load()) {
    return;
  }
  timer_.cancel();
  ++resolve_id_;
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    remote_.clear();
    server_ = {};
  }
  LOG_INFO("udp reconnect with new host or port");
  BeginConnect();
}

void UdpClient::SetServerHost(const std::string &host) {
  if (host.empty()) {
    throw std::runtime_error("invalid udp host");
  }
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    server_host_ = host;
  }
  ready_cv_.notify_all();
  if (loop_started_.load() && !stopping_.load()) {
    boost::asio::post(ioc_, [this] { Restart(); });
  }
}

void UdpClient::SetServerPort(unsigned short port) {
  if (port == 0) {
    throw std::runtime_error("invalid udp port");
  }
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    server_port_ = port;
  }
  ready_cv_.notify_all();
  if (loop_started_.load() && !stopping_.load()) {
    boost::asio::post(ioc_, [this] { Restart(); });
  }
}

unsigned short UdpClient::LocalPort() const {
  std::lock_guard<std::mutex> lock(server_mu_);
  return local_port_;
}

void UdpClient::SendTo(const std::string &ip, unsigned short port,
                       const std::string &bytes) {
  if (ip.empty() || port == 0 || bytes.empty()) {
    return;
  }
  boost::asio::post(ioc_, [this, ip, port, bytes] {
    OpenSocket();
    if (!socket_.is_open()) {
      return;
    }
    boost::system::error_code address_ec;
    const auto address = boost::asio::ip::make_address(ip, address_ec);
    if (address_ec) {
      LOG_INFO("udp send to {}:{} invalid address", ip, port);
      return;
    }
    boost::system::error_code send_ec;
    socket_.send_to(boost::asio::buffer(bytes),
                    boost::asio::ip::udp::endpoint(address, port), 0, send_ec);
    if (send_ec) {
      LOG_INFO("udp send to {}:{} {}", ip, port, send_ec.message());
    }
  });
}

void UdpClient::SetHandler(
    std::function<void(const std::string &ip, unsigned short port,
                       const std::string &bytes)>
        handler) {
  std::lock_guard<std::mutex> lock(handler_mu_);
  handler_ = std::move(handler);
}

void UdpClient::SetLanPort(unsigned short port) {
  if (port == 0) {
    throw std::runtime_error("invalid lan port");
  }
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    lan_port_ = port;
  }
  if (loop_started_.load() && !stopping_.load()) {
    boost::asio::post(ioc_, [this] {
      if (!stopping_.load()) {
        OpenLanChannel();
      }
    });
  }
}

void UdpClient::OpenSocket() {
  if (socket_.is_open()) {
    return;
  }
  boost::system::error_code ec;
  socket_.open(boost::asio::ip::udp::v4(), ec);
  if (ec) {
    Fail(ec.message());
    return;
  }
  socket_.bind(boost::asio::ip::udp::endpoint(boost::asio::ip::udp::v4(), 0), ec);
  if (ec) {
    socket_.close(ec);
    Fail(ec.message());
    return;
  }
  boost::system::error_code local_ec;
  const auto local = socket_.local_endpoint(local_ec);
  if (!local_ec) {
    {
      std::lock_guard<std::mutex> lock(server_mu_);
      local_port_ = local.port();
    }
    LOG_INFO("udp local {}:{}", EndpointIp(local), local.port());
  }
}

void UdpClient::OpenLanChannel() {
  unsigned short lan_port = 0;
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    lan_port = lan_port_;
  }
  if (lan_port == 0) {
    return;
  }
  boost::system::error_code ec;
  if (lan_socket_.is_open()) {
    lan_socket_.close(ec);
  }
  lan_socket_.open(boost::asio::ip::udp::v4(), ec);
  if (ec) {
    LOG_INFO("udp lan open: {}", ec.message());
    return;
  }
  lan_socket_.connect(boost::asio::ip::udp::endpoint(boost::asio::ip::address_v4::loopback(), lan_port), ec);
  if (ec) {
    LOG_INFO("udp lan connect: {}", ec.message());
    lan_socket_.close(ec);
    return;
  }
  LOG_INFO("udp lan forward to 127.0.0.1:{}", lan_port);
}

void UdpClient::ForwardToLan(const std::string &ip, unsigned short port,
                             const std::string &bytes) {
  if (ip.empty() || port == 0 || bytes.empty()) {
    return;
  }
  if (!lan_socket_.is_open()) {
    OpenLanChannel();
  }
  if (!lan_socket_.is_open()) {
    LOG_INFO("udp lan forward skipped {}:{} lan socket closed", ip, port);
    return;
  }
  if (ip.size() > 255) {
    return;
  }
  std::string packet;
  packet.reserve(7 + ip.size() + bytes.size());
  packet.append("HP2F", 4);
  packet.push_back(static_cast<char>((port >> 8) & 0xff));
  packet.push_back(static_cast<char>(port & 0xff));
  packet.push_back(static_cast<char>(ip.size()));
  packet.append(ip);
  packet.append(bytes);
  boost::system::error_code ec;
  lan_socket_.send(boost::asio::buffer(packet), 0, ec);
  if (ec) {
    LOG_INFO("udp lan forward {}:{} {}", ip, port, ec.message());
    return;
  }
  unsigned short lan_port = 0;
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    lan_port = lan_port_;
  }
  LOG_INFO("udp lan forward {}:{} -> 127.0.0.1:{} bytes={}", ip, port, lan_port,
           bytes.size());
}

void UdpClient::DoReceive() {
  if (closing_.load() || stopping_.load() || !socket_.is_open()) {
    return;
  }
  socket_.async_receive_from(boost::asio::buffer(recv_buffer_), recv_remote_, [this](const boost::system::error_code &ec, std::size_t bytes) { OnReceive(ec, bytes); });
}

void UdpClient::OnReceive(const boost::system::error_code &ec, std::size_t bytes) {
  if (stopping_.load()) {
    return;
  }
  if (ec) {
    if (ec != boost::asio::error::operation_aborted && !closing_.load()) {
      LOG_INFO("udp recv: {}", ec.message());
      DoReceive();
    }
    return;
  }
  const std::string packet(recv_buffer_.data(), bytes);
  const std::string ip = EndpointIp(recv_remote_);
  const unsigned short port = recv_remote_.port();
  if (IsServer(ip, port)) {
    OnServerPacket(packet);
  } else {
    LOG_INFO("udp recv {}:{} bytes={}", ip, port, bytes);
    ForwardToLan(ip, port, packet);
  }
  DoReceive();
}

bool UdpClient::IsServer(const std::string &ip, unsigned short port) const {
  std::lock_guard<std::mutex> lock(server_mu_);
  if (!remote_.empty()) {
    return EndpointIp(server_) == ip && server_.port() == port;
  }
  return server_port_ != 0 && server_port_ == port;
}

void UdpClient::OnServerPacket(const std::string &bytes) {
  std::string remote;
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    remote = remote_;
  }
  hybrid::udp::Datagram datagram;
  hybrid::udp::HeartbeatAck ack;
  if (bytes.empty() || bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()) || !datagram.ParseFromArray(bytes.data(), static_cast<int>(bytes.size()))) {
    LOG_INFO("{} udp: invalid server packet", remote);
    return;
  }
  if (datagram.type() != hybrid::udp::DATAGRAM_TYPE_HEARTBEAT_ACK) {
    LOG_INFO("{} udp: unexpected server packet {}", remote, static_cast<int>(datagram.type()));
    return;
  }
  if (!ack.ParseFromString(datagram.payload()) || ack.public_ip().empty() || ack.public_port() == 0 || ack.public_port() > 65535) {
    LOG_INFO("{} udp: invalid heartbeat ack", remote);
    return;
  }
  LOG_INFO("{} mapped {}:{}", remote, ack.public_ip(), ack.public_port());
  WssClient::GetInstance().SetPublicAddress(ack.public_ip(), static_cast<unsigned short>(ack.public_port()));
}

void UdpClient::DoResolve() {
  const auto resolve_id = ++resolve_id_;
  std::string host;
  unsigned short port = 0;
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    host = server_host_;
    port = server_port_;
  }
  resolver_.async_resolve(host, std::to_string(port), [this, resolve_id](const boost::system::error_code &ec, boost::asio::ip::udp::resolver::results_type results) {
    OnResolve(resolve_id, ec, std::move(results));
  });
}

void UdpClient::OnResolve(std::uint64_t id, const boost::system::error_code &ec, boost::asio::ip::udp::resolver::results_type results) {
  if (closing_.load() || stopping_.load() || id != resolve_id_) {
    return;
  }
  if (ec) {
    Fail(ec.message());
    return;
  }
  auto chosen = results.end();
  for (auto it = results.begin(); it != results.end(); ++it) {
    if (IsIpv4Endpoint(it->endpoint())) {
      chosen = it;
      break;
    }
  }
  if (chosen == results.end()) {
    chosen = results.begin();
  }
  if (chosen == results.end()) {
    Fail("udp resolve failed");
    return;
  }

  {
    std::lock_guard<std::mutex> lock(server_mu_);
    server_ = chosen->endpoint();
    remote_ = EndpointIp(server_) + ":" + std::to_string(server_.port());
  }
  SendHeartbeat();
}

void UdpClient::SendHeartbeat() {
  if (closing_.load() || server_port_ == 0) {
    return;
  }
  hybrid::udp::Heartbeat heartbeat;
  heartbeat.set_client_time_ms(NowMs());
  auto outbound = EncodeDatagram(hybrid::udp::DATAGRAM_TYPE_HEARTBEAT, heartbeat);
  if (outbound.empty()) {
    std::string host;
    {
      std::lock_guard<std::mutex> lock(server_mu_);
      host = server_host_;
    }
    LOG_INFO("{} udp: encode heartbeat failed", remote_.empty() ? host : remote_);
    ArmTimer();
    return;
  }
  std::string ip;
  unsigned short port = 0;
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    ip = EndpointIp(server_);
    port = server_.port();
  }
  OpenSocket();
  if (socket_.is_open()) {
    boost::system::error_code send_ec;
    boost::system::error_code address_ec;
    const auto address = boost::asio::ip::make_address(ip, address_ec);
    if (!address_ec) {
      socket_.send_to(boost::asio::buffer(outbound), boost::asio::ip::udp::endpoint(address, port), 0, send_ec);
      if (send_ec) {
        LOG_INFO("{} udp send: {}", remote_, send_ec.message());
      }
    }
  }
  // LOG_INFO("{} heartbeat", remote_);
  ArmTimer();
}

void UdpClient::ArmTimer() {
  if (closing_.load()) {
    return;
  }
  timer_.expires_after(heartbeat_interval_);
  timer_.async_wait([this](const boost::system::error_code &ec) { OnTimer(ec); });
}

void UdpClient::OnTimer(const boost::system::error_code &ec) {
  if (ec || closing_.load()) {
    return;
  }
  SendHeartbeat();
}
