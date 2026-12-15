#include "client_registry.h"

#include <utility>
#include <vector>

namespace hybrid::server {

void ClientRegistry::set_on_online(Server::ClientCallback callback) {
  std::lock_guard<std::mutex> lock(mutex_);
  on_online_ = std::move(callback);
}

void ClientRegistry::set_on_offline(Server::ClientCallback callback) {
  std::lock_guard<std::mutex> lock(mutex_);
  on_offline_ = std::move(callback);
}

std::uint64_t ClientRegistry::add(ClientInfo info, std::function<void(std::string)> request_close) {
  if (info.client_id.empty()) {
    return 0;
  }

  ClientInfo replaced_info;
  std::function<void(std::string)> replaced_close;
  bool replaced = false;
  Server::ClientCallback online_callback;
  Server::ClientCallback offline_callback;
  std::uint64_t token = 0;

  {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto found = clients_.find(info.client_id);
    if (found != clients_.end()) {
      replaced = true;
      replaced_info = found->second.info;
      replaced_close = std::move(found->second.request_close);
      clients_.erase(found);
    }

    token = next_token_++;
    Record record;
    record.info = info;
    record.token = token;
    record.request_close = std::move(request_close);
    clients_.emplace(info.client_id, std::move(record));
    online_callback = on_online_;
    if (replaced) {
      offline_callback = on_offline_;
    }
  }

  if (replaced) {
    if (offline_callback) {
      offline_callback(replaced_info);
    }
    if (replaced_close) {
      replaced_close("replaced by a new connection");
    }
  }
  if (online_callback) {
    online_callback(info);
  }
  return token;
}

void ClientRegistry::touch(const std::string& client_id, std::uint64_t token, std::int64_t now_ms) {
  std::lock_guard<std::mutex> lock(mutex_);
  const auto found = clients_.find(client_id);
  if (found == clients_.end() || found->second.token != token) {
    return;
  }
  found->second.info.last_seen_ms = now_ms;
}

void ClientRegistry::remove(const std::string& client_id, std::uint64_t token) {
  ClientInfo info;
  Server::ClientCallback offline_callback;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto found = clients_.find(client_id);
    if (found == clients_.end() || found->second.token != token) {
      return;
    }
    info = found->second.info;
    clients_.erase(found);
    offline_callback = on_offline_;
  }
  if (offline_callback) {
    offline_callback(info);
  }
}

void ClientRegistry::close_all() {
  std::vector<std::function<void(std::string)>> closers;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    closers.reserve(clients_.size());
    for (const auto& entry : clients_) {
      if (entry.second.request_close) {
        closers.push_back(entry.second.request_close);
      }
    }
  }
  for (const auto& close : closers) {
    close("server stopping");
  }
}

std::vector<ClientInfo> ClientRegistry::list() const {
  std::lock_guard<std::mutex> lock(mutex_);
  std::vector<ClientInfo> result;
  result.reserve(clients_.size());
  for (const auto& entry : clients_) {
    result.push_back(entry.second.info);
  }
  return result;
}

bool ClientRegistry::contains(const std::string& client_id) const {
  std::lock_guard<std::mutex> lock(mutex_);
  return clients_.find(client_id) != clients_.end();
}

}  // namespace hybrid::server
