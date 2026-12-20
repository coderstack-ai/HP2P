#include "udp_client.h"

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

} // namespace

UdpClient& UdpClient::GetInstance() {
  static UdpClient instance;
  return instance;
}

UdpClient::UdpClient() : resolver_(ioc_), socket_(ioc_), timer_(ioc_) {}

UdpClient::~UdpClient() { StopWorker(); }

void UdpClient::StopWorker() {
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

void UdpClient::Fail(const std::string& reason) {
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
  writing_ = false;
  queue_.clear();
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

void UdpClient::SetPeerHandler(
    std::function<void(const std::string& ip, unsigned short port, const std::string& bytes)> handler) {
  std::lock_guard<std::mutex> lock(handler_mu_);
  peer_handler_ = std::move(handler);
}

void UdpClient::SendTo(const std::string& ip, unsigned short port, std::string bytes) {
  if (!running_.load() || ip.empty() || port == 0 || bytes.empty()) {
    return;
  }
  boost::system::error_code ec;
  const auto address = boost::asio::ip::make_address(ip, ec);
  if (ec) {
    return;
  }
  boost::asio::post(ioc_, [this, target = boost::asio::ip::udp::endpoint(address, port),
                           bytes = std::move(bytes)]() mutable {
    Enqueue(target, std::move(bytes));
  });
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

  server_ = it->endpoint();
  remote_ = server_.address().to_string() + ":" + std::to_string(server_.port());
  boost::system::error_code open_ec;
  socket_.open(server_.protocol(), open_ec);
  if (open_ec) {
    Fail(open_ec.message());
    return;
  }
  DoReceive();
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
  Enqueue(server_, std::move(outbound));
}

void UdpClient::Enqueue(boost::asio::ip::udp::endpoint target, std::string bytes) {
  if (closing_ || !socket_.is_open()) {
    return;
  }
  queue_.emplace_back(std::move(target), std::move(bytes));
  if (!writing_) {
    StartWrite();
  }
}

void UdpClient::StartWrite() {
  writing_ = true;
  socket_.async_send_to(boost::asio::buffer(queue_.front().second), queue_.front().first,
                        [this](const boost::system::error_code& ec, std::size_t) { OnSend(ec); });
}

void UdpClient::OnSend(const boost::system::error_code& ec) {
  const bool heartbeat = !queue_.empty() && queue_.front().first == server_;
  if (!queue_.empty()) {
    queue_.pop_front();
  }
  if (closing_) {
    writing_ = false;
    return;
  }
  if (ec) {
    LOG_INFO("{} udp: {}", remote_, ec.message());
  } else if (heartbeat) {
    LOG_INFO("{} heartbeat", remote_);
    ArmTimer();
  }
  if (!queue_.empty()) {
    StartWrite();
    return;
  }
  writing_ = false;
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

void UdpClient::DoReceive() {
  if (closing_) {
    return;
  }
  socket_.async_receive_from(boost::asio::buffer(inbound_), remote_endpoint_,
                             [this](const boost::system::error_code& ec, std::size_t bytes) {
                               OnReceive(ec, bytes);
                             });
}

void UdpClient::OnReceive(const boost::system::error_code& ec, std::size_t bytes) {
  if (closing_) {
    return;
  }
  if (ec) {
    if (ec != boost::asio::error::operation_aborted) {
      LOG_INFO("{} udp: {}", remote_, ec.message());
      DoReceive();
    }
    return;
  }

  if (remote_endpoint_ == server_) {
    hybrid::udp::Datagram datagram;
    hybrid::udp::HeartbeatAck ack;
    if (bytes > 0 && bytes <= static_cast<std::size_t>(std::numeric_limits<int>::max()) &&
        datagram.ParseFromArray(inbound_.data(), static_cast<int>(bytes)) &&
        datagram.type() == hybrid::udp::DATAGRAM_TYPE_HEARTBEAT_ACK &&
        ack.ParseFromString(datagram.payload()) && !ack.public_ip().empty() && ack.public_port() > 0 &&
        ack.public_port() <= 65535) {
      LOG_INFO("{} mapped {}:{}", remote_, ack.public_ip(), ack.public_port());
      WssClient::GetInstance().SetPublicAddress(ack.public_ip(),
                                                static_cast<unsigned short>(ack.public_port()));
    }
  } else {
    std::function<void(const std::string&, unsigned short, const std::string&)> handler;
    {
      std::lock_guard<std::mutex> lock(handler_mu_);
      handler = peer_handler_;
    }
    if (handler) {
      handler(remote_endpoint_.address().to_string(), remote_endpoint_.port(),
              std::string(inbound_.data(), bytes));
    }
  }
  DoReceive();
}
