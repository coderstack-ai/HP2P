#include "WSServer.h"

#include <boost/asio/ip/address.hpp>
#include <boost/asio/ip/tcp.hpp>

WSServer& WSServer::GetInstance() {
  static WSServer instance;
  return instance;
}

WSServer::~WSServer() {
  ioc_.stop();
  if (listener_) {
    listener_->close();
  }
  for (auto& thread : workers_) {
    if (thread.joinable()) {
      thread.join();
    }
  }
}

void WSServer::start(std::uint16_t port, std::uint16_t udp_port) { listen(port, udp_port); }

void WSServer::set_business_handler(
    std::function<void(const std::string& client_id, const std::string& payload)> handler) {
  std::lock_guard<std::mutex> lock(business_mu_);
  business_handler_ = std::move(handler);
}

void WSServer::deliver_business(const std::string& client_id, const std::string& payload) {
  std::function<void(const std::string&, const std::string&)> handler;
  {
    std::lock_guard<std::mutex> lock(business_mu_);
    handler = business_handler_;
  }
  if (handler) {
    handler(client_id, payload);
  }
}

void WSServer::listen(std::uint16_t port, std::uint16_t udp_port) {
  if (running_) {
    return;
  }
  port_ = port;
  udp_port_ = udp_port;

  const auto address = boost::asio::ip::make_address(address_);
  ioc_.restart();
  listener_ = std::make_shared<WSListener>(
      ioc_, boost::asio::ip::tcp::endpoint(address, port_), registry_, heartbeat_timeout_ms_, udp_port_);
  listener_->run();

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
