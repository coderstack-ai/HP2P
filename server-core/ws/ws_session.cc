#include "ws_session.h"

#include "codec.h"
#include "logger.h"
#include "WSServer.h"

#include <boost/asio/dispatch.hpp>

#include <chrono>
#include <limits>
#include <utility>

namespace {

constexpr std::size_t kMaxMessageBytes = 1024 * 1024;
constexpr std::size_t kMaxIdBytes = 128;
constexpr auto kLoginTimeout = std::chrono::seconds(5);
constexpr std::int64_t kMaxClockSkewMs = 5000;

std::int64_t now_ms() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

} // namespace

WSSession::WSSession(tcp::socket &&socket,
                     std::shared_ptr<ClientRegistry> registry,
                     int heartbeat_timeout_ms, std::string remote_endpoint,
                     unsigned short udp_port)
    : ws_(std::move(socket)), timer_(ws_.get_executor()),
      registry_(std::move(registry)),
      remote_endpoint_(std::move(remote_endpoint)),
      heartbeat_timeout_ms_(heartbeat_timeout_ms), udp_port_(udp_port) {}

void WSSession::run() {
  net::dispatch(
      ws_.get_executor(),
      beast::bind_front_handler(&WSSession::on_run, shared_from_this()));
}

void WSSession::request_close(std::string reason) {
  net::post(ws_.get_executor(),
            [self = shared_from_this(), reason = std::move(reason)] {
              self->begin_close(reason);
            });
}

void WSSession::on_run() {
  ws_.read_message_max(kMaxMessageBytes);

  websocket::stream_base::timeout timeout;
  timeout.handshake_timeout = std::chrono::seconds(30);
  timeout.idle_timeout = websocket::stream_base::none();
  timeout.keep_alive_pings = false;
  ws_.set_option(timeout);
  ws_.set_option(
      websocket::stream_base::decorator([](websocket::response_type &response) {
        response.set(http::field::server, "hybrid-p2p");
      }));

  ws_.async_accept(
      beast::bind_front_handler(&WSSession::on_accept, shared_from_this()));
}

void WSSession::on_accept(beast::error_code ec) {
  if (ec) {
    LOG_INFO("websocket accept: {}", ec.message());
    return;
  }
  timer_.expires_after(kLoginTimeout);
  timer_.async_wait(
      beast::bind_front_handler(&WSSession::on_timer, shared_from_this()));
  do_read();
}

void WSSession::do_read() {
  ws_.async_read(buffer_, beast::bind_front_handler(&WSSession::on_read,
                                                    shared_from_this()));
}

void WSSession::on_read(beast::error_code ec, std::size_t) {
  if (closing_) {
    return;
  }
  if (ec) {
    if (ec != websocket::error::closed && ec != net::error::operation_aborted) {
      LOG_INFO("{} read: {}", remote_endpoint_, ec.message());
    }
    begin_close("connection closed");
    return;
  }
  if (ws_.got_text()) {
    begin_close("binary frames only");
    return;
  }

  const auto data = buffer_.data();
  handle_message(static_cast<const char *>(data.data()), data.size());
  buffer_.consume(buffer_.size());
  if (!closing_) {
    if (identified_) {
      arm_timer();
    }
    do_read();
  }
}

void WSSession::handle_message(const char *data, std::size_t size) {
  if (size > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
    begin_close("message too large");
    return;
  }

  hybrid::p2p::Envelope envelope;
  if (!envelope.ParseFromArray(data, static_cast<int>(size))) {
    begin_close("invalid protobuf");
    return;
  }

  const auto now = now_ms();
  const auto client_ms = envelope.time_ms();
  const auto skew_ms = client_ms > now ? client_ms - now : now - client_ms;
  if (skew_ms > kMaxClockSkewMs) {
    hybrid::p2p::Error error;
    error.set_message("invalid client time");
    enqueue(encode_message(hybrid::p2p::MESSAGE_TYPE_ERROR, error));
    begin_close("invalid client time");
    return;
  }

  switch (envelope.type()) {
  case hybrid::p2p::MESSAGE_TYPE_LOGIN: {
    if (identified_) {
      begin_close("duplicate login");
      return;
    }
    hybrid::p2p::Login login;
    if (!login.ParseFromString(envelope.payload())) {
      begin_close("invalid login");
      return;
    }
    if (login.client_id().empty() || login.client_id().size() > kMaxIdBytes ||
        login.display_name().size() > kMaxIdBytes) {
      hybrid::p2p::LoginAck ack;
      ack.set_accepted(false);
      ack.set_message("invalid client id");
      enqueue(encode_message(hybrid::p2p::MESSAGE_TYPE_LOGIN_ACK, ack));
      begin_close("invalid client id");
      return;
    }

    ClientInfo info;
    info.client_id = login.client_id();
    info.display_name = login.display_name();
    info.remote_endpoint = remote_endpoint_;
    info.connected_at_ms = now_ms();
    info.last_seen_ms = info.connected_at_ms;

    const auto token =
        registry_->add(info, [weak = weak_from_this()](std::string reason) {
          if (const auto self = weak.lock()) {
            self->request_close(std::move(reason));
          }
        });
    if (token == 0) {
      begin_close("register failed");
      return;
    }

    token_ = token;
    client_id_ = info.client_id;
    display_name_ = info.display_name;
    identified_ = true;
    LOG_INFO("{} login", client_id_);

    hybrid::p2p::LoginAck ack;
    ack.set_accepted(true);
    ack.set_client_id(client_id_);
    ack.set_message("online");
    ack.set_udp_port(udp_port_);
    enqueue(encode_message(hybrid::p2p::MESSAGE_TYPE_LOGIN_ACK, ack));
    return;
  }
  case hybrid::p2p::MESSAGE_TYPE_HEARTBEAT: {
    if (!identified_) {
      begin_close("login required");
      return;
    }
    hybrid::p2p::Heartbeat heartbeat;
    if (!heartbeat.ParseFromString(envelope.payload())) {
      begin_close("invalid heartbeat");
      return;
    }
    const auto ipv4_port = heartbeat.public_port() <= 65535
                               ? static_cast<std::uint16_t>(heartbeat.public_port())
                               : static_cast<std::uint16_t>(0);
    const auto ipv6_port = heartbeat.ipv6_port() <= 65535
                               ? static_cast<std::uint16_t>(heartbeat.ipv6_port())
                               : static_cast<std::uint16_t>(0);
    registry_->touch(client_id_, token_, now_ms(), heartbeat.public_ip(), ipv4_port, heartbeat.ipv6(),
                     ipv6_port);
    LOG_INFO("{} heartbeat {}:{} [{}]:{}", client_id_, heartbeat.public_ip(), ipv4_port,
             heartbeat.ipv6(), ipv6_port);
    hybrid::p2p::HeartbeatAck ack;
    ack.set_server_time_ms(now_ms());
    enqueue(encode_message(hybrid::p2p::MESSAGE_TYPE_HEARTBEAT_ACK, ack));
    return;
  }
  case hybrid::p2p::MESSAGE_TYPE_BUSINESS: {
    if (!identified_) {
      begin_close("login required");
      return;
    }
    WSServer::GetInstance().deliver_business(client_id_, envelope.payload());
    return;
  }
  default:
    begin_close("unsupported message");
    return;
  }
}

void WSSession::enqueue(std::string message) {
  queue_.push_back(std::move(message));
  if (!writing_) {
    start_write();
  }
}

void WSSession::start_write() {
  writing_ = true;
  ws_.binary(true);
  ws_.async_write(
      net::buffer(queue_.front()),
      beast::bind_front_handler(&WSSession::on_write, shared_from_this()));
}

void WSSession::on_write(beast::error_code ec, std::size_t) {
  if (ec) {
    if (ec != net::error::operation_aborted) {
      LOG_INFO("{} write: {}", remote_endpoint_, ec.message());
    }
    unregister();
    closing_ = true;
    return;
  }

  queue_.pop_front();
  if (!queue_.empty()) {
    start_write();
    return;
  }
  writing_ = false;
  if (close_after_drain_ && ws_.is_open()) {
    ws_.async_close(
        websocket::close_code::normal,
        beast::bind_front_handler(&WSSession::on_close, shared_from_this()));
  }
}

void WSSession::begin_close(const std::string &reason) {
  if (closing_) {
    return;
  }
  closing_ = true;
  timer_.cancel();
  unregister();
  if (!reason.empty()) {
    LOG_INFO("{} close: {}", remote_endpoint_, reason);
  }
  if (!ws_.is_open()) {
    return;
  }
  if (writing_) {
    close_after_drain_ = true;
    return;
  }
  ws_.async_close(
      websocket::close_code::normal,
      beast::bind_front_handler(&WSSession::on_close, shared_from_this()));
}

void WSSession::on_close(beast::error_code ec) {
  if (ec && ec != net::error::operation_aborted) {
    LOG_INFO("{} close: {}", remote_endpoint_, ec.message());
  }
}

void WSSession::arm_timer() {
  if (heartbeat_timeout_ms_ <= 0 || closing_) {
    return;
  }
  timer_.expires_after(std::chrono::milliseconds(heartbeat_timeout_ms_));
  timer_.async_wait(
      beast::bind_front_handler(&WSSession::on_timer, shared_from_this()));
}

void WSSession::on_timer(beast::error_code ec) {
  if (ec || closing_) {
    return;
  }
  if (!identified_) {
    begin_close("login timeout");
    return;
  }
  begin_close("heartbeat timeout");
}

void WSSession::unregister() {
  if (token_ == 0) {
    return;
  }
  registry_->remove(client_id_, token_);
  token_ = 0;
}
