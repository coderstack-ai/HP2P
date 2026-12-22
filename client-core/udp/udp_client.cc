#include "udp_client.h"

#include "udp_server.h"
#include "wss_client.h"
#include "logger.h"
#include "udp/udp.pb.h"

#include <chrono>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

namespace {

constexpr auto kHeartbeatInterval = std::chrono::seconds(10);

std::int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

template <typename Message>
std::string EncodeDatagram(hybrid::udp::DatagramType type, const Message& message) {
  hybrid::udp::Datagram datagram;
  datagram.set_type(type);
  datagram.set_time_ms(NowMs());
  if (!message.SerializeToString(datagram.mutable_payload())) {
    return {};
  }
  std::string bytes;
  if (!datagram.SerializeToString(&bytes)) {
    return {};
  }
  return bytes;
}

std::string EndpointIp(const boost::asio::ip::udp::endpoint& endpoint) {
  const auto address = endpoint.address();
  if (address.is_v6() && address.to_v6().is_v4_mapped()) {
    return boost::asio::ip::make_address_v4(boost::asio::ip::v4_mapped,
                                           address.to_v6())
        .to_string();
  }
  return address.to_string();
}

} // namespace

UdpClient& UdpClient::GetInstance() {
  static UdpClient instance;
  return instance;
}

UdpClient::UdpClient() : resolver_(ioc_), timer_(ioc_) {}

UdpClient::~UdpClient() { StopWorker(); }

void UdpClient::StopWorker() {
  closing_ = true;
  work_.reset();
  ioc_.stop();
  boost::system::error_code ec;
  timer_.cancel();
  if (worker_.joinable()) {
    worker_.join();
  }
  running_.store(false);
}

void UdpClient::Fail(const std::string& reason) {
  if (!closing_) {
    closing_ = true;
    timer_.cancel();
    if (!reason.empty()) {
      LOG_INFO("{} udp close: {}", remote_.empty() ? host_ : remote_, reason);
    }
  }
}

void UdpClient::Start(const std::string& host) {
  if (running_.exchange(true)) {
    return;
  }
  if (host.empty()) {
    running_.store(false);
    throw std::runtime_error("invalid udp host");
  }

  host_ = host;
  port_ = 0;
  remote_.clear();
  closing_ = false;
  ioc_.restart();
  work_ = std::make_unique<boost::asio::executor_work_guard<boost::asio::io_context::executor_type>>(
      ioc_.get_executor());
  worker_ = std::thread([this] { ioc_.run(); });
}

void UdpClient::SetPort(unsigned short port) {
  if (port == 0 || !running_.load()) {
    return;
  }
  boost::asio::post(ioc_, [this, port] {
    if (closing_ || port_ != 0) {
      return;
    }
    port_ = port;
    DoResolve();
  });
}

void UdpClient::SendTo(const std::string& ip, unsigned short port, std::string bytes) {
  if (!running_.load() || ip.empty() || port == 0 || bytes.empty()) {
    return;
  }
  UdpServer::GetInstance().SendTo(ip, port, bytes);
}

void UdpClient::OnDatagram(const std::string& ip, unsigned short port,
                           const std::string& bytes) {
  if (IsServer(ip, port)) {
    OnServerPacket(bytes);
    return;
  }
  UdpServer::GetInstance().Dispatch(ip, port, bytes);
}

bool UdpClient::IsServer(const std::string& ip, unsigned short port) const {
  std::lock_guard<std::mutex> lock(server_mu_);
  return !remote_.empty() && EndpointIp(server_) == ip && server_.port() == port;
}

void UdpClient::OnServerPacket(const std::string& bytes) {
  hybrid::udp::Datagram datagram;
  hybrid::udp::HeartbeatAck ack;
  if (!bytes.empty() &&
      bytes.size() <= static_cast<std::size_t>(std::numeric_limits<int>::max()) &&
      datagram.ParseFromArray(bytes.data(), static_cast<int>(bytes.size())) &&
      datagram.type() == hybrid::udp::DATAGRAM_TYPE_HEARTBEAT_ACK &&
      ack.ParseFromString(datagram.payload()) && !ack.public_ip().empty() &&
      ack.public_port() > 0 && ack.public_port() <= 65535) {
    LOG_INFO("{} mapped {}:{}", remote_, ack.public_ip(), ack.public_port());
    WssClient::GetInstance().SetPublicAddress(
        ack.public_ip(), static_cast<unsigned short>(ack.public_port()));
  }
}

void UdpClient::DoResolve() {
  resolver_.async_resolve(
      host_, std::to_string(port_),
      [this](const boost::system::error_code& ec, boost::asio::ip::udp::resolver::results_type results) {
        OnResolve(ec, std::move(results));
      });
}

void UdpClient::OnResolve(const boost::system::error_code& ec,
                           boost::asio::ip::udp::resolver::results_type results) {
  if (closing_) {
    return;
  }
  if (ec) {
    Fail(ec.message());
    return;
  }
  const auto it = results.begin();
  if (it == results.end()) {
    Fail("udp resolve failed");
    return;
  }

  {
    std::lock_guard<std::mutex> lock(server_mu_);
    server_ = it->endpoint();
    remote_ = EndpointIp(server_) + ":" + std::to_string(server_.port());
  }
  SendHeartbeat();
}

void UdpClient::SendHeartbeat() {
  if (closing_ || port_ == 0) {
    return;
  }
  hybrid::udp::Heartbeat heartbeat;
  heartbeat.set_client_time_ms(NowMs());
  auto outbound = EncodeDatagram(hybrid::udp::DATAGRAM_TYPE_HEARTBEAT, heartbeat);
  if (outbound.empty()) {
    LOG_INFO("{} udp: encode heartbeat failed", remote_.empty() ? host_ : remote_);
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
  UdpServer::GetInstance().SendTo(ip, port, outbound);
  LOG_INFO("{} heartbeat", remote_);
  ArmTimer();
}

void UdpClient::ArmTimer() {
  if (closing_) {
    return;
  }
  timer_.expires_after(kHeartbeatInterval);
  timer_.async_wait([this](const boost::system::error_code& ec) { OnTimer(ec); });
}

void UdpClient::OnTimer(const boost::system::error_code& ec) {
  if (ec || closing_) {
    return;
  }
  SendHeartbeat();
}
