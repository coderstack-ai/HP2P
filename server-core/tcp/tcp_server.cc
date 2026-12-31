#include "tcp_server.h"

#include "logger.h"
#include "udp/udp.pb.h"

#include <boost/asio/read.hpp>
#include <boost/asio/write.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

class TcpSession : public std::enable_shared_from_this<TcpSession> {
public:
  explicit TcpSession(boost::asio::ip::tcp::socket socket) : socket_(std::move(socket)) {}

  void Start() {
    boost::system::error_code ec;
    const auto remote = socket_.remote_endpoint(ec);
    if (ec) {
      LOG_INFO("tcp remote: {}", ec.message());
      return;
    }
    mapped_ip_ = remote.address().to_string();
    mapped_port_ = remote.port();
    LOG_INFO("tcp connect {}:{}", mapped_ip_, mapped_port_);
    DoReadLength();
  }

private:
  std::int64_t NowMs() const { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }

  template <typename Message> std::string EncodeDatagram(hybrid::udp::DatagramType type, const Message &message) const {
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

  std::uint32_t ReadLength(const unsigned char *data) const {
    return (static_cast<std::uint32_t>(data[0]) << 24) | (static_cast<std::uint32_t>(data[1]) << 16) |
           (static_cast<std::uint32_t>(data[2]) << 8) | static_cast<std::uint32_t>(data[3]);
  }

  void WriteLength(std::uint32_t length, unsigned char *data) const {
    data[0] = static_cast<unsigned char>((length >> 24) & 0xff);
    data[1] = static_cast<unsigned char>((length >> 16) & 0xff);
    data[2] = static_cast<unsigned char>((length >> 8) & 0xff);
    data[3] = static_cast<unsigned char>(length & 0xff);
  }

  void DoReadLength() {
    auto self = shared_from_this();
    boost::asio::async_read(socket_, boost::asio::buffer(length_bytes_), [this, self](const boost::system::error_code &ec, std::size_t) { OnReadLength(ec); });
  }

  void OnReadLength(const boost::system::error_code &ec) {
    if (ec) {
      if (ec != boost::asio::error::operation_aborted && ec != boost::asio::error::eof) {
        LOG_INFO("{} tcp: {}", mapped_ip_, ec.message());
      }
      return;
    }
    const auto length = ReadLength(length_bytes_.data());
    if (length == 0 || length > max_frame_bytes_) {
      LOG_INFO("{} tcp: invalid frame {}", mapped_ip_, length);
      return;
    }
    payload_.assign(length, 0);
    DoReadPayload();
  }

  void DoReadPayload() {
    auto self = shared_from_this();
    boost::asio::async_read(socket_, boost::asio::buffer(payload_), [this, self](const boost::system::error_code &ec, std::size_t) { OnReadPayload(ec); });
  }

  void OnReadPayload(const boost::system::error_code &ec) {
    if (ec) {
      if (ec != boost::asio::error::operation_aborted && ec != boost::asio::error::eof) {
        LOG_INFO("{} tcp: {}", mapped_ip_, ec.message());
      }
      return;
    }
    HandleHeartbeat();
  }

  void HandleHeartbeat() {
    if (payload_.empty() || payload_.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
      DoReadLength();
      return;
    }

    hybrid::udp::Datagram datagram;
    hybrid::udp::Heartbeat heartbeat;
    if (!datagram.ParseFromArray(payload_.data(), static_cast<int>(payload_.size())) || datagram.type() != hybrid::udp::DATAGRAM_TYPE_HEARTBEAT ||
        !heartbeat.ParseFromString(datagram.payload())) {
      DoReadLength();
      return;
    }

    const auto now = NowMs();
    const auto client_ms = datagram.time_ms();
    const auto skew_ms = client_ms > now ? client_ms - now : now - client_ms;
    if (skew_ms > max_clock_skew_ms_) {
      DoReadLength();
      return;
    }
    if (last_heartbeat_ms_ != 0 && now - last_heartbeat_ms_ < min_heartbeat_interval_ms_) {
      LOG_INFO("{} tcp: heartbeat too frequent {}ms", mapped_ip_, now - last_heartbeat_ms_);
      boost::system::error_code close_ec;
      socket_.close(close_ec);
      return;
    }
    last_heartbeat_ms_ = now;

    hybrid::udp::HeartbeatAck ack;
    ack.set_server_time_ms(now);
    ack.set_public_ip(mapped_ip_);
    ack.set_public_port(mapped_port_);
    const auto reply = EncodeDatagram(hybrid::udp::DATAGRAM_TYPE_HEARTBEAT_ACK, ack);
    if (reply.empty() || reply.size() > max_frame_bytes_) {
      DoReadLength();
      return;
    }

    write_buffer_.assign(4 + reply.size(), 0);
    WriteLength(static_cast<std::uint32_t>(reply.size()), write_buffer_.data());
    std::copy(reply.begin(), reply.end(), write_buffer_.begin() + 4);
    auto self = shared_from_this();
    boost::asio::async_write(socket_, boost::asio::buffer(write_buffer_), [this, self](const boost::system::error_code &send_ec, std::size_t) {
      if (send_ec) {
        LOG_INFO("{} tcp: {}", mapped_ip_, send_ec.message());
        return;
      }
      DoReadLength();
    });
  }

  boost::asio::ip::tcp::socket socket_;
  std::array<unsigned char, 4> length_bytes_{};
  std::vector<char> payload_;
  std::vector<unsigned char> write_buffer_;
  std::string mapped_ip_;
  unsigned short mapped_port_ = 0;
  std::int64_t last_heartbeat_ms_ = 0;
  std::int64_t max_clock_skew_ms_ = 5000;
  std::int64_t min_heartbeat_interval_ms_ = 8000;
  std::uint32_t max_frame_bytes_ = 2048;
};

TcpServer &TcpServer::GetInstance() {
  static TcpServer instance;
  return instance;
}

TcpServer::TcpServer() : acceptor_(ioc_) {}

TcpServer::~TcpServer() {
  ioc_.stop();
  boost::system::error_code ec;
  if (acceptor_.is_open()) {
    acceptor_.close(ec);
  }
  if (worker_.joinable()) {
    worker_.join();
  }
}

void TcpServer::FailStart(const char *what, unsigned short port, const boost::system::error_code &ec) {
  throw std::runtime_error(std::string(what) + " " + std::to_string(port) + ": " + ec.message());
}

void TcpServer::Start(unsigned short port) {
  if (running_) {
    return;
  }
  port_ = port;

  boost::system::error_code ec;
  const auto endpoint = boost::asio::ip::tcp::endpoint(boost::asio::ip::tcp::v4(), port_);
  acceptor_.open(endpoint.protocol(), ec);
  if (ec) {
    FailStart("tcp open", port_, ec);
  }
  acceptor_.set_option(boost::asio::socket_base::reuse_address(true), ec);
  if (ec) {
    const auto option_ec = ec;
    acceptor_.close(ec);
    FailStart("tcp set_option", port_, option_ec);
  }
  acceptor_.bind(endpoint, ec);
  if (ec) {
    const auto bind_ec = ec;
    acceptor_.close(ec);
    FailStart("tcp bind", port_, bind_ec);
  }
  acceptor_.listen(boost::asio::socket_base::max_listen_connections, ec);
  if (ec) {
    const auto listen_ec = ec;
    acceptor_.close(ec);
    FailStart("tcp listen", port_, listen_ec);
  }

  LOG_INFO("tcp listen: {}", port_);
  ioc_.restart();
  DoAccept();
  worker_ = std::thread([this] { ioc_.run(); });
  running_ = true;
}

void TcpServer::DoAccept() {
  acceptor_.async_accept([this](const boost::system::error_code &ec, boost::asio::ip::tcp::socket socket) { OnAccept(ec, std::move(socket)); });
}

void TcpServer::OnAccept(const boost::system::error_code &ec, boost::asio::ip::tcp::socket socket) {
  if (ec) {
    if (ec != boost::asio::error::operation_aborted) {
      LOG_INFO("tcp: {}", ec.message());
    }
    return;
  }
  std::make_shared<TcpSession>(std::move(socket))->Start();
  DoAccept();
}
