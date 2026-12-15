#include "server-core.h"

#include "client_registry.h"
#include "ws_listener.h"

#include <boost/asio/io_context.hpp>

#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>

namespace hybrid::server {

struct Server::Impl {
  Config config;
  net::io_context ioc;
  std::shared_ptr<ClientRegistry> registry = std::make_shared<ClientRegistry>();
  std::shared_ptr<Listener> listener;
  std::vector<std::thread> threads;
  std::mutex control_mu;
  bool running = false;
  std::string listen_endpoint;
};

Server::Server(Config config) : impl_(std::make_unique<Impl>()) {
  impl_->config = std::move(config);
}

Server::~Server() { stop(); }

void Server::set_on_online(ClientCallback callback) {
  impl_->registry->set_on_online(std::move(callback));
}

void Server::set_on_offline(ClientCallback callback) {
  impl_->registry->set_on_offline(std::move(callback));
}

void Server::start() {
  std::lock_guard<std::mutex> lock(impl_->control_mu);
  if (impl_->running) {
    throw std::runtime_error("server already running");
  }

  net::ip::address address;
  try {
    address = net::ip::make_address(impl_->config.address);
  } catch (const std::exception& ex) {
    throw std::runtime_error(std::string("invalid listen address: ") + ex.what());
  }

  impl_->ioc.restart();
  try {
    impl_->listener = std::make_shared<Listener>(
        impl_->ioc, tcp::endpoint(address, impl_->config.port), impl_->registry,
        impl_->config.heartbeat_timeout_ms);
  } catch (const std::exception& ex) {
    impl_->listener.reset();
    throw std::runtime_error(std::string("listen failed: ") + ex.what());
  }

  impl_->listen_endpoint = impl_->listener->local_endpoint();
  impl_->listener->run();

  int thread_count = impl_->config.threads;
  if (thread_count <= 0) {
    thread_count = static_cast<int>(std::thread::hardware_concurrency());
  }
  if (thread_count <= 0) {
    thread_count = 1;
  }

  try {
    impl_->threads.reserve(static_cast<std::size_t>(thread_count));
    for (int i = 0; i < thread_count; ++i) {
      impl_->threads.emplace_back([ioc = &impl_->ioc] { ioc->run(); });
    }
  } catch (...) {
    impl_->ioc.stop();
    for (auto& thread : impl_->threads) {
      if (thread.joinable()) {
        thread.join();
      }
    }
    impl_->threads.clear();
    impl_->listener.reset();
    impl_->listen_endpoint.clear();
    throw;
  }

  impl_->running = true;
}

void Server::stop() {
  std::lock_guard<std::mutex> lock(impl_->control_mu);
  if (!impl_->running) {
    return;
  }
  impl_->running = false;
  if (impl_->listener) {
    impl_->listener->close();
  }
  impl_->registry->close_all();
  for (auto& thread : impl_->threads) {
    if (thread.joinable()) {
      thread.join();
    }
  }
  impl_->threads.clear();
  impl_->listener.reset();
  impl_->listen_endpoint.clear();
}

std::string Server::listen_endpoint() const {
  std::lock_guard<std::mutex> lock(impl_->control_mu);
  return impl_->listen_endpoint;
}

std::vector<ClientInfo> Server::online_clients() const { return impl_->registry->list(); }

bool Server::is_online(const std::string& client_id) const {
  return impl_->registry->contains(client_id);
}

}  // namespace hybrid::server
