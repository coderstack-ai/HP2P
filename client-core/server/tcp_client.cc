#include "tcp_client.h"

#include "logger.h"
#include "udp/udp.pb.h"
#include "wss_client.h"

#include <boost/asio/buffer.hpp>
#include <boost/asio/error.hpp>
#include <boost/asio/ip/address.hpp>
#include <boost/asio/post.hpp>
#include <boost/asio/read.hpp>
#include <boost/asio/write.hpp>

#include <algorithm>
#include <chrono>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

namespace {

constexpr std::uint32_t kMaxFrameBytes = 2048;

std::uint32_t ReadLength(const unsigned char *data) {
  return (static_cast<std::uint32_t>(data[0]) << 24) | (static_cast<std::uint32_t>(data[1]) << 16) |
         (static_cast<std::uint32_t>(data[2]) << 8) | static_cast<std::uint32_t>(data[3]);
}

void WriteLength(std::uint32_t length, unsigned char *data) {
  data[0] = static_cast<unsigned char>((length >> 24) & 0xff);
  data[1] = static_cast<unsigned char>((length >> 16) & 0xff);
  data[2] = static_cast<unsigned char>((length >> 8) & 0xff);
  data[3] = static_cast<unsigned char>(length & 0xff);
}

} // namespace

std::int64_t TcpClient::NowMs() const { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }

std::string TcpClient::EndpointIp(const boost::asio::ip::tcp::endpoint &endpoint) const {
  const auto address = endpoint.address();
  if (address.is_v6() && address.to_v6().is_v4_mapped()) {
    return boost::asio::ip::make_address_v4(boost::asio::ip::v4_mapped, address.to_v6()).to_string();
  }
  return address.to_string();
}

bool TcpClient::IsIpv4Endpoint(const boost::asio::ip::tcp::endpoint &endpoint) const {
  const auto address = endpoint.address();
  return address.is_v4() || (address.is_v6() && address.to_v6().is_v4_mapped());
}

TcpClient &TcpClient::GetInstance() {
  static TcpClient instance;
  return instance;
}

TcpClient::TcpClient() : resolver_(ioc_), socket_(ioc_), timer_(ioc_) { Start(); }

TcpClient::~TcpClient() { StopWorker(); }

void TcpClient::Start() {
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

void TcpClient::Shutdown() { StopWorker(); }

void TcpClient::Run() {
  {
    std::unique_lock<std::mutex> lock(server_mu_);
    ready_cv_.wait(lock, [this] { return stopping_.load() || (!server_host_.empty() && server_port_ != 0); });
    if (stopping_.load()) {
      return;
    }
  }
  loop_started_.store(true);
  BeginConnect();
  ioc_.run();
}

void TcpClient::StopWorker() {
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
  if (worker_.joinable()) {
    worker_.join();
  }
  running_.store(false);
}

void TcpClient::Fail(const std::string &reason) {
  if (stopping_.load()) {
    return;
  }
  if (closing_.exchange(true)) {
    return;
  }
  timer_.cancel();
  ++resolve_id_;
  boost::system::error_code ec;
  if (socket_.is_open()) {
    socket_.close(ec);
  }
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    local_port_ = 0;
  }
  if (!reason.empty()) {
    LOG_INFO("{} tcp close: {}", remote_.empty() ? server_host_ : remote_, reason);
  }
  ArmReconnect();
}

void TcpClient::ArmReconnect() {
  if (stopping_.load()) {
    return;
  }
  std::string host;
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    host = server_host_;
  }
  LOG_INFO("{} tcp reconnect after {}s", host, reconnect_interval_.count());
  timer_.expires_after(reconnect_interval_);
  timer_.async_wait([this](const boost::system::error_code &ec) { OnReconnect(ec); });
}

void TcpClient::OnReconnect(const boost::system::error_code &ec) {
  if (ec || stopping_.load()) {
    return;
  }
  BeginConnect();
}

void TcpClient::BeginConnect() {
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

void TcpClient::Restart() {
  if (stopping_.load()) {
    return;
  }
  timer_.cancel();
  ++resolve_id_;
  boost::system::error_code ec;
  if (socket_.is_open()) {
    socket_.close(ec);
  }
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    remote_.clear();
    server_ = {};
    local_port_ = 0;
  }
  LOG_INFO("tcp reconnect with new host or port");
  BeginConnect();
}

void TcpClient::SetServerHost(const std::string &host) {
  if (host.empty()) {
    throw std::runtime_error("invalid tcp host");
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

void TcpClient::SetServerPort(unsigned short port) {
  if (port == 0) {
    throw std::runtime_error("invalid tcp port");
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

unsigned short TcpClient::LocalPort() const {
  std::lock_guard<std::mutex> lock(server_mu_);
  return local_port_;
}

void TcpClient::OpenSocket() {
  if (socket_.is_open()) {
    return;
  }
  boost::system::error_code ec;
  socket_.open(boost::asio::ip::tcp::v4(), ec);
  if (ec) {
    Fail(ec.message());
    return;
  }
  socket_.bind(boost::asio::ip::tcp::endpoint(boost::asio::ip::tcp::v4(), 0), ec);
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
    LOG_INFO("tcp local {}:{}", EndpointIp(local), local.port());
  }
}

void TcpClient::DoResolve() {
  const auto resolve_id = ++resolve_id_;
  std::string host;
  unsigned short port = 0;
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    host = server_host_;
    port = server_port_;
  }
  resolver_.async_resolve(host, std::to_string(port), [this, resolve_id](const boost::system::error_code &ec, boost::asio::ip::tcp::resolver::results_type results) {
    OnResolve(resolve_id, ec, std::move(results));
  });
}

void TcpClient::OnResolve(std::uint64_t id, const boost::system::error_code &ec, boost::asio::ip::tcp::resolver::results_type results) {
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
    Fail("tcp resolve failed");
    return;
  }

  {
    std::lock_guard<std::mutex> lock(server_mu_);
    server_ = chosen->endpoint();
    remote_ = EndpointIp(server_) + ":" + std::to_string(server_.port());
  }
  DoConnect();
}

void TcpClient::DoConnect() {
  OpenSocket();
  if (!socket_.is_open()) {
    return;
  }
  boost::asio::ip::tcp::endpoint server;
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    server = server_;
  }
  const auto resolve_id = resolve_id_;
  socket_.async_connect(server, [this, resolve_id](const boost::system::error_code &ec) { OnConnect(resolve_id, ec); });
}

void TcpClient::OnConnect(std::uint64_t id, const boost::system::error_code &ec) {
  if (closing_.load() || stopping_.load() || id != resolve_id_) {
    return;
  }
  if (ec) {
    Fail(ec.message());
    return;
  }
  LOG_INFO("tcp connect {}", remote_);
  DoReadLength();
  SendHeartbeat();
}

void TcpClient::DoReadLength() {
  if (closing_.load() || stopping_.load() || !socket_.is_open()) {
    return;
  }
  const auto resolve_id = resolve_id_;
  boost::asio::async_read(socket_, boost::asio::buffer(length_bytes_),
                          [this, resolve_id](const boost::system::error_code &ec, std::size_t) { OnReadLength(resolve_id, ec); });
}

void TcpClient::OnReadLength(std::uint64_t id, const boost::system::error_code &ec) {
  if (stopping_.load() || id != resolve_id_) {
    return;
  }
  if (ec) {
    if (ec != boost::asio::error::operation_aborted && !closing_.load()) {
      Fail(ec.message());
    }
    return;
  }
  const auto length = ReadLength(length_bytes_.data());
  if (length == 0 || length > kMaxFrameBytes) {
    Fail("invalid tcp frame");
    return;
  }
  recv_buffer_.assign(length, 0);
  DoReadPayload();
}

void TcpClient::DoReadPayload() {
  const auto resolve_id = resolve_id_;
  boost::asio::async_read(socket_, boost::asio::buffer(recv_buffer_),
                          [this, resolve_id](const boost::system::error_code &ec, std::size_t) { OnReadPayload(resolve_id, ec); });
}

void TcpClient::OnReadPayload(std::uint64_t id, const boost::system::error_code &ec) {
  if (stopping_.load() || id != resolve_id_) {
    return;
  }
  if (ec) {
    if (ec != boost::asio::error::operation_aborted && !closing_.load()) {
      Fail(ec.message());
    }
    return;
  }
  OnServerPacket(std::string(recv_buffer_.data(), recv_buffer_.size()));
  DoReadLength();
}

void TcpClient::OnServerPacket(const std::string &bytes) {
  std::string remote;
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    remote = remote_;
  }
  hybrid::udp::Datagram datagram;
  hybrid::udp::HeartbeatAck ack;
  if (bytes.empty() || bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()) || !datagram.ParseFromArray(bytes.data(), static_cast<int>(bytes.size()))) {
    LOG_INFO("{} tcp: invalid server packet", remote);
    return;
  }
  if (datagram.type() != hybrid::udp::DATAGRAM_TYPE_HEARTBEAT_ACK) {
    LOG_INFO("{} tcp: unexpected server packet {}", remote, static_cast<int>(datagram.type()));
    return;
  }
  if (!ack.ParseFromString(datagram.payload()) || ack.public_ip().empty() || ack.public_port() == 0 || ack.public_port() > 65535) {
    LOG_INFO("{} tcp: invalid heartbeat ack", remote);
    return;
  }
  LOG_INFO("{} tcp mapped {}:{}", remote, ack.public_ip(), ack.public_port());
  WssClient::GetInstance().SetPublicTcpAddress(ack.public_ip(), static_cast<unsigned short>(ack.public_port()));
}

void TcpClient::SendHeartbeat() {
  if (closing_.load() || server_port_ == 0 || !socket_.is_open()) {
    return;
  }
  hybrid::udp::Heartbeat heartbeat;
  heartbeat.set_client_time_ms(NowMs());
  auto outbound = EncodeDatagram(hybrid::udp::DATAGRAM_TYPE_HEARTBEAT, heartbeat);
  if (outbound.empty() || outbound.size() > kMaxFrameBytes) {
    std::string host;
    {
      std::lock_guard<std::mutex> lock(server_mu_);
      host = server_host_;
    }
    LOG_INFO("{} tcp: encode heartbeat failed", remote_.empty() ? host : remote_);
    ArmTimer();
    return;
  }
  write_buffer_.assign(4 + outbound.size(), 0);
  WriteLength(static_cast<std::uint32_t>(outbound.size()), write_buffer_.data());
  std::copy(outbound.begin(), outbound.end(), write_buffer_.begin() + 4);
  boost::system::error_code send_ec;
  boost::asio::write(socket_, boost::asio::buffer(write_buffer_), send_ec);
  if (send_ec) {
    Fail(send_ec.message());
    return;
  }
  ArmTimer();
}

void TcpClient::ArmTimer() {
  if (closing_.load()) {
    return;
  }
  timer_.expires_after(heartbeat_interval_);
  timer_.async_wait([this](const boost::system::error_code &ec) { OnTimer(ec); });
}

void TcpClient::OnTimer(const boost::system::error_code &ec) {
  if (ec || closing_.load()) {
    return;
  }
  SendHeartbeat();
}
