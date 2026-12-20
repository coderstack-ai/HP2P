#include "ws_session.h"

#include "codec.h"
#include "logger.h"
#include "ws_server.h"

#include <boost/asio/dispatch.hpp>

#include <chrono>
#include <limits>
#include <utility>

namespace {

constexpr std::size_t kMaxMessageBytes = 64 * 1024 * 1024;
constexpr std::size_t kMaxIdBytes = 128;
constexpr auto kLoginTimeout = std::chrono::seconds(5);
constexpr std::int64_t kMaxClockSkewMs = 5000;

std::int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

} // namespace

WsSession::WsSession(tcp::socket &&socket,
                     std::shared_ptr<ClientRegistry> registry,
                     int heartbeat_timeout_ms, std::string remote_endpoint,
                     unsigned short udp_port)
    : ws_(std::move(socket)), timer_(ws_.get_executor()),
      registry_(std::move(registry)),
      remote_endpoint_(std::move(remote_endpoint)),
      heartbeat_timeout_ms_(heartbeat_timeout_ms), udp_port_(udp_port) {}

void WsSession::Run() {
  net::dispatch(ws_.get_executor(), beast::bind_front_handler(
                                        &WsSession::OnRun, shared_from_this()));
}

void WsSession::RequestClose(std::string reason) {
  net::post(ws_.get_executor(),
            [self = shared_from_this(), reason = std::move(reason)] {
              self->BeginClose(reason);
            });
}

void WsSession::OnRun() {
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
      beast::bind_front_handler(&WsSession::OnAccept, shared_from_this()));
}

void WsSession::OnAccept(beast::error_code ec) {
  if (ec) {
    LOG_INFO("websocket accept: {}", ec.message());
    return;
  }
  timer_.expires_after(kLoginTimeout);
  timer_.async_wait(
      beast::bind_front_handler(&WsSession::OnTimer, shared_from_this()));
  DoRead();
}

void WsSession::DoRead() {
  ws_.async_read(buffer_, beast::bind_front_handler(&WsSession::OnRead,
                                                    shared_from_this()));
}

void WsSession::OnRead(beast::error_code ec, std::size_t) {
  if (closing_) {
    return;
  }
  if (ec) {
    if (ec != websocket::error::closed && ec != net::error::operation_aborted) {
      LOG_INFO("{} read: {}", remote_endpoint_, ec.message());
    }
    BeginClose("connection closed");
    return;
  }
  if (ws_.got_text()) {
    BeginClose("binary frames only");
    return;
  }

  const auto data = buffer_.data();
  HandleMessage(static_cast<const char *>(data.data()), data.size());
  buffer_.consume(buffer_.size());
  if (!closing_) {
    if (identified_) {
      ArmTimer();
    }
    DoRead();
  }
}

void WsSession::HandleMessage(const char *data, std::size_t size) {
  if (size > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
    BeginClose("message too large");
    return;
  }

  hybrid::p2p::Envelope envelope;
  if (!envelope.ParseFromArray(data, static_cast<int>(size))) {
    BeginClose("invalid protobuf");
    return;
  }

  const auto now = NowMs();
  const auto client_ms = envelope.time_ms();
  const auto skew_ms = client_ms > now ? client_ms - now : now - client_ms;
  if (skew_ms > kMaxClockSkewMs) {
    hybrid::p2p::Error error;
    error.set_message("invalid client time");
    Enqueue(EncodeMessage(hybrid::p2p::MESSAGE_TYPE_ERROR, error));
    BeginClose("invalid client time");
    return;
  }

  switch (envelope.type()) {
  case hybrid::p2p::MESSAGE_TYPE_LOGIN: {
    if (identified_) {
      BeginClose("duplicate login");
      return;
    }
    hybrid::p2p::Login login;
    if (!login.ParseFromString(envelope.payload())) {
      BeginClose("invalid login");
      return;
    }
    if (login.client_id().empty() || login.client_id().size() > kMaxIdBytes ||
        login.display_name().size() > kMaxIdBytes) {
      hybrid::p2p::LoginAck ack;
      ack.set_accepted(false);
      ack.set_message("invalid client id");
      Enqueue(EncodeMessage(hybrid::p2p::MESSAGE_TYPE_LOGIN_ACK, ack));
      BeginClose("invalid client id");
      return;
    }

    ClientInfo info;
    info.client_id = login.client_id();
    info.display_name = login.display_name();
    info.remote_endpoint = remote_endpoint_;
    info.connected_at_ms = NowMs();
    info.last_seen_ms = info.connected_at_ms;

    const auto token =
        registry_->Add(info, [weak = weak_from_this()](std::string reason) {
          if (const auto self = weak.lock()) {
            self->RequestClose(std::move(reason));
          }
        }, [weak = weak_from_this()](std::string message) {
          if (const auto self = weak.lock()) {
            self->Send(std::move(message));
          }
        });
    if (token == 0) {
      hybrid::p2p::LoginAck ack;
      ack.set_accepted(false);
      ack.set_client_id(login.client_id());
      ack.set_message("client id occupied");
      Enqueue(EncodeMessage(hybrid::p2p::MESSAGE_TYPE_LOGIN_ACK, ack));
      BeginClose("client id occupied");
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
    Enqueue(EncodeMessage(hybrid::p2p::MESSAGE_TYPE_LOGIN_ACK, ack));
    return;
  }
  case hybrid::p2p::MESSAGE_TYPE_HEARTBEAT: {
    if (!identified_) {
      BeginClose("login required");
      return;
    }
    hybrid::p2p::Heartbeat heartbeat;
    if (!heartbeat.ParseFromString(envelope.payload())) {
      BeginClose("invalid heartbeat");
      return;
    }
    const auto ipv4_port =
        heartbeat.public_port() <= 65535
            ? static_cast<std::uint16_t>(heartbeat.public_port())
            : static_cast<std::uint16_t>(0);
    const auto ipv6_port =
        heartbeat.ipv6_port() <= 65535
            ? static_cast<std::uint16_t>(heartbeat.ipv6_port())
            : static_cast<std::uint16_t>(0);
    registry_->Touch(client_id_, token_, NowMs(), heartbeat.public_ip(),
                     ipv4_port, heartbeat.ipv6(), ipv6_port);
    LOG_INFO("{} heartbeat {}:{} [{}]:{}", client_id_, heartbeat.public_ip(),
             ipv4_port, heartbeat.ipv6(), ipv6_port);
    hybrid::p2p::HeartbeatAck ack;
    ack.set_server_time_ms(NowMs());
    Enqueue(EncodeMessage(hybrid::p2p::MESSAGE_TYPE_HEARTBEAT_ACK, ack));
    return;
  }
  case hybrid::p2p::MESSAGE_TYPE_BUSINESS: {
    if (!identified_) {
      BeginClose("login required");
      return;
    }
    WsServer::GetInstance().DeliverBusiness(client_id_, envelope.payload());
    return;
  }
  case hybrid::p2p::MESSAGE_TYPE_PEER_QUERY: {
    if (!identified_) {
      BeginClose("login required");
      return;
    }
    hybrid::p2p::PeerQuery query;
    if (!query.ParseFromString(envelope.payload()) || query.client_id().empty()) {
      BeginClose("invalid peer query");
      return;
    }
    hybrid::p2p::PeerInfo info;
    info.set_client_id(query.client_id());
    ClientInfo peer;
    if (registry_->Find(query.client_id(), &peer) && peer.online) {
      info.set_online(true);
      info.set_ipv4(peer.ipv4);
      info.set_ipv4_port(peer.ipv4_port);
      info.set_ipv6(peer.ipv6);
      info.set_ipv6_port(peer.ipv6_port);
      ClientInfo self;
      if (registry_->Find(client_id_, &self)) {
        hybrid::p2p::PeerInfo notify;
        notify.set_client_id(client_id_);
        notify.set_online(true);
        notify.set_ipv4(self.ipv4);
        notify.set_ipv4_port(self.ipv4_port);
        notify.set_ipv6(self.ipv6);
        notify.set_ipv6_port(self.ipv6_port);
        registry_->Send(query.client_id(),
                        EncodeMessage(hybrid::p2p::MESSAGE_TYPE_PEER_INFO, notify));
      }
    }
    Enqueue(EncodeMessage(hybrid::p2p::MESSAGE_TYPE_PEER_INFO, info));
    return;
  }
  case hybrid::p2p::MESSAGE_TYPE_RELAY: {
    if (!identified_) {
      BeginClose("login required");
      return;
    }
    hybrid::p2p::Relay relay;
    if (!relay.ParseFromString(envelope.payload()) || relay.target_id().empty()) {
      BeginClose("invalid relay");
      return;
    }
    registry_->Send(relay.target_id(),
                    EncodePayload(hybrid::p2p::MESSAGE_TYPE_BUSINESS, relay.payload()));
    return;
  }
  default:
    BeginClose("unsupported message");
    return;
  }
}

void WsSession::Send(std::string message) {
  net::post(ws_.get_executor(),
            [self = shared_from_this(), message = std::move(message)] {
              if (!self->closing_) {
                self->Enqueue(std::move(message));
              }
            });
}

void WsSession::Enqueue(std::string message) {
  queue_.push_back(std::move(message));
  if (!writing_) {
    StartWrite();
  }
}

void WsSession::StartWrite() {
  writing_ = true;
  ws_.binary(true);
  ws_.async_write(
      net::buffer(queue_.front()),
      beast::bind_front_handler(&WsSession::OnWrite, shared_from_this()));
}

void WsSession::OnWrite(beast::error_code ec, std::size_t) {
  if (ec) {
    if (ec != net::error::operation_aborted) {
      LOG_INFO("{} write: {}", remote_endpoint_, ec.message());
    }
    Unregister();
    closing_ = true;
    return;
  }

  queue_.pop_front();
  if (!queue_.empty()) {
    StartWrite();
    return;
  }
  writing_ = false;
  if (close_after_drain_ && ws_.is_open()) {
    ws_.async_close(
        websocket::close_code::normal,
        beast::bind_front_handler(&WsSession::OnClose, shared_from_this()));
  }
}

void WsSession::BeginClose(const std::string &reason) {
  if (closing_) {
    return;
  }
  closing_ = true;
  timer_.cancel();
  Unregister();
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
      beast::bind_front_handler(&WsSession::OnClose, shared_from_this()));
}

void WsSession::OnClose(beast::error_code ec) {
  if (ec && ec != net::error::operation_aborted) {
    LOG_INFO("{} close: {}", remote_endpoint_, ec.message());
  }
}

void WsSession::ArmTimer() {
  if (heartbeat_timeout_ms_ <= 0 || closing_) {
    return;
  }
  timer_.expires_after(std::chrono::milliseconds(heartbeat_timeout_ms_));
  timer_.async_wait(
      beast::bind_front_handler(&WsSession::OnTimer, shared_from_this()));
}

void WsSession::OnTimer(beast::error_code ec) {
  if (ec || closing_) {
    return;
  }
  if (!identified_) {
    BeginClose("login timeout");
    return;
  }
  BeginClose("heartbeat timeout");
}

void WsSession::Unregister() {
  if (token_ == 0) {
    return;
  }
  registry_->Remove(client_id_, token_);
  token_ = 0;
}
