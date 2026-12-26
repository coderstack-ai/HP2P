#include "udp_server.h"

#include "logger.h"
#include "udp/udp.pb.h"

#include <chrono>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <system_error>

namespace {

constexpr std::int64_t kMaxClockSkewMs = 5000;

void FailStart(const char *what, unsigned short port, const boost::system::error_code &ec) {
  throw std::runtime_error(std::string(what) + " " + std::to_string(port) + ": " + ec.message());
}

std::int64_t NowMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }

template <typename Message> std::string EncodeDatagram(hybrid::udp::DatagramType type, const Message &message) {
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

} // namespace

UdpServer &UdpServer::GetInstance() {
  static UdpServer instance;
  return instance;
}

UdpServer::UdpServer() : socket_(ioc_) {}

UdpServer::~UdpServer() {
  ioc_.stop();
  boost::system::error_code ec;
  if (socket_.is_open()) {
    socket_.close(ec);
  }
  if (worker_.joinable()) {
    worker_.join();
  }
}

void UdpServer::Start(unsigned short port) {
  if (running_) {
    return;
  }
  port_ = port;

  boost::system::error_code ec;
  const auto endpoint = boost::asio::ip::udp::endpoint(boost::asio::ip::udp::v4(), port_);
  socket_.open(endpoint.protocol(), ec);
  if (ec) {
    FailStart("udp open", port_, ec);
  }
  socket_.set_option(boost::asio::socket_base::reuse_address(true), ec);
  if (ec) {
    const auto option_ec = ec;
    socket_.close(ec);
    FailStart("udp set_option", port_, option_ec);
  }
  socket_.bind(endpoint, ec);
  if (ec) {
    const auto bind_ec = ec;
    socket_.close(ec);
    FailStart("udp bind", port_, bind_ec);
  }

  LOG_INFO("udp listen: {}", port_);
  ioc_.restart();
  DoReceive();
  worker_ = std::thread([this] { ioc_.run(); });
  running_ = true;
}

void UdpServer::DoReceive() {
  socket_.async_receive_from(boost::asio::buffer(buffer_), remote_, [this](const boost::system::error_code &ec, std::size_t bytes) { OnReceive(ec, bytes); });
}

void UdpServer::OnReceive(const boost::system::error_code &ec, std::size_t bytes) {
  if (ec) {
    if (ec != boost::asio::error::operation_aborted) {
      LOG_INFO("udp: {}", ec.message());
    }
    return;
  }

  if (bytes == 0 || bytes > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
    DoReceive();
    return;
  }

  hybrid::udp::Datagram datagram;
  hybrid::udp::Heartbeat heartbeat;
  if (!datagram.ParseFromArray(buffer_.data(), static_cast<int>(bytes)) || datagram.type() != hybrid::udp::DATAGRAM_TYPE_HEARTBEAT ||
      !heartbeat.ParseFromString(datagram.payload())) {
    DoReceive();
    return;
  }

  const auto now = NowMs();
  const auto client_ms = datagram.time_ms();
  const auto skew_ms = client_ms > now ? client_ms - now : now - client_ms;
  if (skew_ms > kMaxClockSkewMs) {
    DoReceive();
    return;
  }

  const auto mapped_ip = remote_.address().to_string();
  const auto mapped_port = remote_.port();
  const auto peer = mapped_ip + ":" + std::to_string(mapped_port);
  if (peers_.insert(peer).second) {
    LOG_INFO("udp connect {}:{}", mapped_ip, mapped_port);
  }

  hybrid::udp::HeartbeatAck ack;
  ack.set_server_time_ms(now);
  ack.set_public_ip(mapped_ip);
  ack.set_public_port(mapped_port);
  const auto reply = EncodeDatagram(hybrid::udp::DATAGRAM_TYPE_HEARTBEAT_ACK, ack);
  if (reply.empty()) {
    DoReceive();
    return;
  }

  boost::system::error_code send_ec;
  socket_.send_to(boost::asio::buffer(reply), remote_, 0, send_ec);
  if (send_ec) {
    LOG_INFO("{} udp: {}", mapped_ip, send_ec.message());
  }
  DoReceive();
}
