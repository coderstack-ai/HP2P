#include "client_registry.h"

#include <utility>
#include <vector>

void ClientRegistry::set_on_online(ClientCallback callback) {
  std::lock_guard<std::mutex> lock(mutex_);
  on_online_ = std::move(callback);
}

void ClientRegistry::set_on_offline(ClientCallback callback) {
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
  ClientCallback online_callback;
  ClientCallback offline_callback;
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
    info.online = true;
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
    replaced_info.online = false;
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

void ClientRegistry::touch(const std::string& client_id, std::uint64_t token, std::int64_t now_ms,
                           const std::string& ipv4, std::uint16_t ipv4_port, const std::string& ipv6,
                           std::uint16_t ipv6_port) {
  std::lock_guard<std::mutex> lock(mutex_);
  const auto found = clients_.find(client_id);
  if (found == clients_.end() || found->second.token != token) {
    return;
  }
  found->second.info.last_seen_ms = now_ms;
  found->second.info.last_heartbeat_ms = now_ms;
  if (!ipv4.empty()) {
    found->second.info.ipv4 = ipv4;
    found->second.info.ipv4_port = ipv4_port;
  }
  if (!ipv6.empty()) {
    found->second.info.ipv6 = ipv6;
    found->second.info.ipv6_port = ipv6_port;
  }
}

void ClientRegistry::remove(const std::string& client_id, std::uint64_t token) {
  ClientInfo info;
  ClientCallback offline_callback;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto found = clients_.find(client_id);
    if (found == clients_.end() || found->second.token != token) {
      return;
    }
    info = found->second.info;
    info.online = false;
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
