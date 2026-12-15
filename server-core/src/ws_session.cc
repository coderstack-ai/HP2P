#include "ws_session.h"

#include "codec.h"
#include "log.h"

#include <boost/asio/dispatch.hpp>

#include <chrono>
#include <limits>
#include <utility>

namespace hybrid::server {
namespace {

constexpr std::size_t kMaxMessageBytes = 1024 * 1024;
constexpr std::size_t kMaxIdBytes = 128;

std::int64_t now_ms() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

}  // namespace

WsSession::WsSession(tcp::socket&& socket,
                     std::shared_ptr<ClientRegistry> registry,
                     int heartbeat_timeout_ms,
                     std::string remote_endpoint)
    : ws_(std::move(socket)),
      timer_(ws_.get_executor()),
      registry_(std::move(registry)),
      remote_endpoint_(std::move(remote_endpoint)),
      heartbeat_timeout_ms_(heartbeat_timeout_ms) {}

void WsSession::run() {
  net::dispatch(ws_.get_executor(), beast::bind_front_handler(&WsSession::on_run, shared_from_this()));
}

void WsSession::request_close(std::string reason) {
  net::post(ws_.get_executor(), [self = shared_from_this(), reason = std::move(reason)] {
    self->begin_close(reason);
  });
}

void WsSession::on_run() {
  ws_.read_message_max(kMaxMessageBytes);

  websocket::stream_base::timeout timeout;
  timeout.handshake_timeout = std::chrono::seconds(30);
  timeout.idle_timeout = websocket::stream_base::none();
  timeout.keep_alive_pings = false;
  ws_.set_option(timeout);
  ws_.set_option(websocket::stream_base::decorator([](websocket::response_type& response) {
    response.set(http::field::server, "hybrid-p2p");
  }));

  ws_.async_accept(beast::bind_front_handler(&WsSession::on_accept, shared_from_this()));
}

void WsSession::on_accept(beast::error_code ec) {
  if (ec) {
    log_msg(std::string("websocket accept: ") + ec.message());
    return;
  }
  arm_timer();
  do_read();
}

void WsSession::do_read() {
  ws_.async_read(buffer_, beast::bind_front_handler(&WsSession::on_read, shared_from_this()));
}

void WsSession::on_read(beast::error_code ec, std::size_t) {
  if (closing_) {
    return;
  }
  if (ec) {
    if (ec != websocket::error::closed && ec != net::error::operation_aborted) {
      log_msg(remote_endpoint_ + " read: " + ec.message());
    }
    begin_close("connection closed");
    return;
  }
  if (ws_.got_text()) {
    begin_close("binary frames only");
    return;
  }

  const auto data = buffer_.data();
  handle_message(static_cast<const char*>(data.data()), data.size());
  buffer_.consume(buffer_.size());
  if (!closing_) {
    arm_timer();
    do_read();
  }
}

void WsSession::handle_message(const char* data, std::size_t size) {
  if (size > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
    begin_close("message too large");
    return;
  }

  hybrid::p2p::Envelope envelope;
  if (!envelope.ParseFromArray(data, static_cast<int>(size))) {
    begin_close("invalid protobuf");
    return;
  }

  switch (envelope.type()) {
    case hybrid::p2p::MESSAGE_TYPE_HELLO: {
      if (identified_) {
        begin_close("duplicate hello");
        return;
      }
      hybrid::p2p::Hello hello;
      if (!hello.ParseFromString(envelope.payload())) {
        begin_close("invalid hello");
        return;
      }
      if (hello.client_id().empty() || hello.client_id().size() > kMaxIdBytes ||
          hello.display_name().size() > kMaxIdBytes) {
        hybrid::p2p::HelloAck ack;
        ack.set_accepted(false);
        ack.set_message("invalid client id");
        enqueue(encode_message(hybrid::p2p::MESSAGE_TYPE_HELLO_ACK, ack));
        begin_close("invalid client id");
        return;
      }

      ClientInfo info;
      info.client_id = hello.client_id();
      info.display_name = hello.display_name();
      info.remote_endpoint = remote_endpoint_;
      info.connected_at_ms = now_ms();
      info.last_seen_ms = info.connected_at_ms;

      const auto token = registry_->add(info, [weak = weak_from_this()](std::string reason) {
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

      hybrid::p2p::HelloAck ack;
      ack.set_accepted(true);
      ack.set_client_id(client_id_);
      ack.set_message("online");
      enqueue(encode_message(hybrid::p2p::MESSAGE_TYPE_HELLO_ACK, ack));
      return;
    }
    case hybrid::p2p::MESSAGE_TYPE_HEARTBEAT: {
      if (!identified_) {
        begin_close("hello required");
        return;
      }
      hybrid::p2p::Heartbeat heartbeat;
      if (!heartbeat.ParseFromString(envelope.payload())) {
        begin_close("invalid heartbeat");
        return;
      }
      registry_->touch(client_id_, token_, now_ms());
      hybrid::p2p::HeartbeatAck ack;
      ack.set_server_time_ms(now_ms());
      enqueue(encode_message(hybrid::p2p::MESSAGE_TYPE_HEARTBEAT_ACK, ack));
      return;
    }
    case hybrid::p2p::MESSAGE_TYPE_GOODBYE: {
      hybrid::p2p::Goodbye goodbye;
      if (!goodbye.ParseFromString(envelope.payload())) {
        begin_close("invalid goodbye");
        return;
      }
      begin_close(goodbye.reason().empty() ? "client goodbye" : goodbye.reason());
      return;
    }
    default:
      begin_close("unsupported message");
      return;
  }
}

void WsSession::enqueue(std::string message) {
  queue_.push_back(std::move(message));
  if (!writing_) {
    start_write();
  }
}

void WsSession::start_write() {
  writing_ = true;
  ws_.binary(true);
  ws_.async_write(net::buffer(queue_.front()),
                  beast::bind_front_handler(&WsSession::on_write, shared_from_this()));
}

void WsSession::on_write(beast::error_code ec, std::size_t) {
  if (ec) {
    if (ec != net::error::operation_aborted) {
      log_msg(remote_endpoint_ + " write: " + ec.message());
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
    ws_.async_close(websocket::close_code::normal,
                    beast::bind_front_handler(&WsSession::on_close, shared_from_this()));
  }
}

void WsSession::begin_close(const std::string& reason) {
  if (closing_) {
    return;
  }
  closing_ = true;
  timer_.cancel();
  unregister();
  if (!ws_.is_open()) {
    return;
  }

  hybrid::p2p::Goodbye goodbye;
  goodbye.set_reason(reason);
  enqueue(encode_message(hybrid::p2p::MESSAGE_TYPE_GOODBYE, goodbye));
  close_after_drain_ = true;
}

void WsSession::on_close(beast::error_code ec) {
  if (ec && ec != net::error::operation_aborted) {
    log_msg(remote_endpoint_ + " close: " + ec.message());
  }
}

void WsSession::arm_timer() {
  if (heartbeat_timeout_ms_ <= 0 || closing_) {
    return;
  }
  timer_.expires_after(std::chrono::milliseconds(heartbeat_timeout_ms_));
  timer_.async_wait(beast::bind_front_handler(&WsSession::on_timer, shared_from_this()));
}

void WsSession::on_timer(beast::error_code ec) {
  if (ec || closing_) {
    return;
  }
  begin_close("heartbeat timeout");
}

void WsSession::unregister() {
  if (token_ == 0) {
    return;
  }
  registry_->remove(client_id_, token_);
  token_ = 0;
}

}  // namespace hybrid::server
