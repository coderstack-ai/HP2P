#include "UDPClient.h"

#include "WSSClient.h"
#include "logger.h"
#include "udp/udp.pb.h"

#include <chrono>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

namespace {

constexpr auto kHeartbeatInterval = std::chrono::seconds(10);

std::int64_t now_ms() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

template <typename Message>
std::string encode_datagram(hybrid::udp::DatagramType type, const Message& message) {
  hybrid::udp::Datagram datagram;
  datagram.set_type(type);
  datagram.set_time_ms(now_ms());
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

UDPClient& UDPClient::GetInstance() {
  static UDPClient instance;
  return instance;
}

UDPClient::UDPClient() : resolver_(ioc_), socket_(ioc_), timer_(ioc_) {}

UDPClient::~UDPClient() { stop_worker(); }

void UDPClient::stop_worker() {
  closing_ = true;
  work_.reset();
  ioc_.stop();
  boost::system::error_code ec;
  timer_.cancel();
  if (socket_.is_open()) {
    socket_.close(ec);
  }
  if (worker_.joinable()) {
    worker_.join();
  }
  running_.store(false);
}

void UDPClient::fail(const std::string& reason) {
  if (!closing_) {
    closing_ = true;
    timer_.cancel();
    if (!reason.empty()) {
      LOG_INFO("{} udp close: {}", remote_.empty() ? host_ : remote_, reason);
    }
    boost::system::error_code ec;
    if (socket_.is_open()) {
      socket_.close(ec);
    }
  }
}

void UDPClient::start(const std::string& host) {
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
  writing_ = false;
  ioc_.restart();
  work_ = std::make_unique<boost::asio::executor_work_guard<boost::asio::io_context::executor_type>>(
      ioc_.get_executor());
  worker_ = std::thread([this] { ioc_.run(); });
}

void UDPClient::set_port(unsigned short port) {
  if (port == 0 || !running_.load()) {
    return;
  }
  boost::asio::post(ioc_, [this, port] {
    if (closing_ || port_ != 0) {
      return;
    }
    port_ = port;
    do_resolve();
  });
}

void UDPClient::do_resolve() {
  resolver_.async_resolve(
      host_, std::to_string(port_),
      [this](const boost::system::error_code& ec, boost::asio::ip::udp::resolver::results_type results) {
        on_resolve(ec, std::move(results));
      });
}

void UDPClient::on_resolve(const boost::system::error_code& ec,
                           boost::asio::ip::udp::resolver::results_type results) {
  if (closing_) {
    return;
  }
  if (ec) {
    fail(ec.message());
    return;
  }
  const auto it = results.begin();
  if (it == results.end()) {
    fail("udp resolve failed");
    return;
  }

  const auto endpoint = it->endpoint();
  remote_ = endpoint.address().to_string() + ":" + std::to_string(endpoint.port());
  boost::system::error_code open_ec;
  socket_.open(endpoint.protocol(), open_ec);
  if (open_ec) {
    fail(open_ec.message());
    return;
  }
  socket_.async_connect(endpoint, [this](const boost::system::error_code& connect_ec) { on_connect(connect_ec); });
}

void UDPClient::on_connect(const boost::system::error_code& ec) {
  if (closing_) {
    return;
  }
  if (ec) {
    fail(ec.message());
    return;
  }
  do_receive();
  send_heartbeat();
}

void UDPClient::send_heartbeat() {
  if (closing_ || writing_) {
    return;
  }
  hybrid::udp::Heartbeat heartbeat;
  heartbeat.set_client_time_ms(now_ms());
  outbound_ = encode_datagram(hybrid::udp::DATAGRAM_TYPE_HEARTBEAT, heartbeat);
  if (outbound_.empty()) {
    LOG_INFO("{} udp: encode heartbeat failed", remote_.empty() ? host_ : remote_);
    arm_timer();
    return;
  }
  writing_ = true;
  socket_.async_send(boost::asio::buffer(outbound_),
                     [this](const boost::system::error_code& ec, std::size_t) { on_send(ec); });
}

void UDPClient::on_send(const boost::system::error_code& ec) {
  writing_ = false;
  if (closing_) {
    return;
  }
  if (ec) {
    LOG_INFO("{} udp: {}", remote_, ec.message());
    return;
  }
  LOG_INFO("{} heartbeat", remote_);
  arm_timer();
}

void UDPClient::arm_timer() {
  if (closing_) {
    return;
  }
  timer_.expires_after(kHeartbeatInterval);
  timer_.async_wait([this](const boost::system::error_code& ec) { on_timer(ec); });
}

void UDPClient::on_timer(const boost::system::error_code& ec) {
  if (ec || closing_) {
    return;
  }
  send_heartbeat();
}

void UDPClient::do_receive() {
  if (closing_) {
    return;
  }
  socket_.async_receive(boost::asio::buffer(inbound_),
                        [this](const boost::system::error_code& ec, std::size_t bytes) { on_receive(ec, bytes); });
}

void UDPClient::on_receive(const boost::system::error_code& ec, std::size_t bytes) {
  if (closing_) {
    return;
  }
  if (ec) {
    if (ec != boost::asio::error::operation_aborted) {
      LOG_INFO("{} udp: {}", remote_, ec.message());
      do_receive();
    }
    return;
  }

  hybrid::udp::Datagram datagram;
  hybrid::udp::HeartbeatAck ack;
  if (bytes > 0 && bytes <= static_cast<std::size_t>(std::numeric_limits<int>::max()) &&
      datagram.ParseFromArray(inbound_.data(), static_cast<int>(bytes)) &&
      datagram.type() == hybrid::udp::DATAGRAM_TYPE_HEARTBEAT_ACK &&
      ack.ParseFromString(datagram.payload()) && !ack.public_ip().empty() && ack.public_port() > 0 &&
      ack.public_port() <= 65535) {
    LOG_INFO("{} mapped {}:{}", remote_, ack.public_ip(), ack.public_port());
    WSSClient::GetInstance().set_public_address(ack.public_ip(),
                                                static_cast<unsigned short>(ack.public_port()));
  }
  do_receive();
}
