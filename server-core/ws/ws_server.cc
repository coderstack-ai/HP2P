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

void WsServer::Start(std::uint16_t port, std::uint16_t udp_port) { Listen(port, udp_port); }

void WsServer::SetBusinessHandler(
    std::function<void(const std::string& client_id, const std::string& payload)> handler) {
  std::lock_guard<std::mutex> lock(business_mu_);
  business_handler_ = std::move(handler);
}

void WsServer::DeliverBusiness(const std::string& client_id, const std::string& payload) {
  std::function<void(const std::string&, const std::string&)> handler;
  {
    std::lock_guard<std::mutex> lock(business_mu_);
    handler = business_handler_;
  }
  if (handler) {
    handler(client_id, payload);
  }
}

void WsServer::Listen(std::uint16_t port, std::uint16_t udp_port) {
  if (running_) {
    return;
  }
  port_ = port;
  udp_port_ = udp_port;

  const auto address = boost::asio::ip::make_address(address_);
  ioc_.restart();
  listener_ = std::make_shared<WsListener>(
      ioc_, boost::asio::ip::tcp::endpoint(address, port_), registry_, heartbeat_timeout_ms_, udp_port_);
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
