#include "ws_listener.h"

#include "logger.h"

#include <boost/asio/strand.hpp>

#include <system_error>
#include <utility>

namespace {

void throw_on_error(beast::error_code ec, const char *what) {
  if (ec) {
    throw std::system_error(ec, what);
  }
}

} // namespace

WSListener::WSListener(net::io_context &ioc, tcp::endpoint endpoint,
                       std::shared_ptr<ClientRegistry> registry,
                       int heartbeat_timeout_ms, unsigned short udp_port)
    : ioc_(ioc), acceptor_(ioc), registry_(std::move(registry)),
      heartbeat_timeout_ms_(heartbeat_timeout_ms), udp_port_(udp_port) {
  beast::error_code ec;
  acceptor_.open(endpoint.protocol(), ec);
  throw_on_error(ec, "open");
  acceptor_.set_option(net::socket_base::reuse_address(true), ec);
  throw_on_error(ec, "set_option");
  acceptor_.bind(endpoint, ec);
  throw_on_error(ec, "bind");
  acceptor_.listen(net::socket_base::max_listen_connections, ec);
  throw_on_error(ec, "listen");
}

void WSListener::run() { do_accept(); }

void WSListener::close() {
  beast::error_code ec;
  acceptor_.cancel(ec);
  acceptor_.close(ec);
}

void WSListener::do_accept() {
  acceptor_.async_accept(
      net::make_strand(ioc_),
      beast::bind_front_handler(&WSListener::on_accept, shared_from_this()));
}

void WSListener::on_accept(beast::error_code ec, tcp::socket socket) {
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

  std::make_shared<WSSession>(std::move(socket), registry_,
                              heartbeat_timeout_ms_, std::move(remote), udp_port_)
      ->run();
  do_accept();
}
