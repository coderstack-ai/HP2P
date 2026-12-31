#include "ws_listener.h"

#include "logger.h"

#include <boost/asio/strand.hpp>

#include <system_error>
#include <utility>

namespace {

void ThrowOnError(beast::error_code ec, const char *what) {
  if (ec) {
    throw std::system_error(ec, what);
  }
}

} // namespace

WsListener::WsListener(net::io_context &ioc, tcp::endpoint endpoint,
                       std::shared_ptr<ClientRegistry> registry,
                       int heartbeat_timeout_ms, unsigned short udp_port,
                       std::string host)
    : ioc_(ioc), acceptor_(ioc), registry_(std::move(registry)),
      heartbeat_timeout_ms_(heartbeat_timeout_ms), udp_port_(udp_port),
      host_(std::move(host)) {
  beast::error_code ec;
  acceptor_.open(endpoint.protocol(), ec);
  ThrowOnError(ec, "open");
  acceptor_.set_option(net::socket_base::reuse_address(true), ec);
  ThrowOnError(ec, "set_option");
  acceptor_.bind(endpoint, ec);
  ThrowOnError(ec, "bind");
  acceptor_.listen(net::socket_base::max_listen_connections, ec);
  ThrowOnError(ec, "listen");
}

void WsListener::Run() { DoAccept(); }

void WsListener::Close() {
  beast::error_code ec;
  acceptor_.cancel(ec);
  acceptor_.close(ec);
}

void WsListener::DoAccept() {
  acceptor_.async_accept(
      net::make_strand(ioc_),
      beast::bind_front_handler(&WsListener::OnAccept, shared_from_this()));
}

void WsListener::OnAccept(beast::error_code ec, tcp::socket socket) {
  if (ec) {
    if (ec != net::error::operation_aborted) {
      LOG_INFO("accept: {}", ec.message());
    }
    return;
  }

  std::string remote = "unknown";
  beast::error_code endpoint_error;
  const auto endpoint = socket.remote_endpoint(endpoint_error);
  if (!endpoint_error) {
    remote =
        endpoint.address().to_string() + ":" + std::to_string(endpoint.port());
  }

  std::make_shared<WsSession>(std::move(socket), registry_,
                              heartbeat_timeout_ms_, std::move(remote), udp_port_,
                              host_)
      ->Run();
  DoAccept();
}
