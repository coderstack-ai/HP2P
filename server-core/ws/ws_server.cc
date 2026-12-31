#include "ws_server.h"

#include <boost/asio/ip/address.hpp>
#include <boost/asio/ip/tcp.hpp>

WsServer& WsServer::GetInstance() {
  static WsServer instance;
  return instance;
}

WsServer::~WsServer() {
  ioc_.stop();
  if (listener_) {
    listener_->Close();
  }
  for (auto& thread : workers_) {
    if (thread.joinable()) {
      thread.join();
    }
  }
}

void WsServer::Start(std::uint16_t port, std::uint16_t udp_port, std::string host) { Listen(port, udp_port, std::move(host)); }

void WsServer::Listen(std::uint16_t port, std::uint16_t udp_port, std::string host) {
  if (running_) {
    return;
  }
  port_ = port;
  udp_port_ = udp_port;
  host_ = std::move(host);

  const auto address = boost::asio::ip::make_address(address_);
  ioc_.restart();
  listener_ = std::make_shared<WsListener>(
      ioc_, boost::asio::ip::tcp::endpoint(address, port_), registry_, heartbeat_timeout_ms_, udp_port_, host_);
  listener_->Run();

  int thread_count = threads_;
  if (thread_count <= 0) {
    thread_count = static_cast<int>(std::thread::hardware_concurrency());
  }
  if (thread_count <= 0) {
    thread_count = 1;
  }
  workers_.reserve(static_cast<std::size_t>(thread_count));
  for (int i = 0; i < thread_count; ++i) {
    workers_.emplace_back([this] { ioc_.run(); });
  }
  running_ = true;
}
