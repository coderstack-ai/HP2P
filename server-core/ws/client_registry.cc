#include "client_registry.h"

#include <utility>
#include <vector>

void ClientRegistry::SetOnOnline(ClientCallback callback) {
  std::lock_guard<std::mutex> lock(mutex_);
  on_online_ = std::move(callback);
}

void ClientRegistry::SetOnOffline(ClientCallback callback) {
  std::lock_guard<std::mutex> lock(mutex_);
  on_offline_ = std::move(callback);
}

std::uint64_t ClientRegistry::Add(ClientInfo info, std::function<void(std::string)> request_close,
                                 std::function<void(std::string)> send) {
  if (info.client_id.empty()) {
    return 0;
  }

  ClientCallback online_callback;
  std::uint64_t token = 0;

  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (clients_.find(info.client_id) != clients_.end()) {
      return 0;
    }

    token = next_token_++;
    info.online = true;
    Record record;
    record.info = info;
    record.token = token;
    record.request_close = std::move(request_close);
    record.send = std::move(send);
    clients_.emplace(info.client_id, std::move(record));
    online_callback = on_online_;
  }

  if (online_callback) {
    online_callback(info);
  }
  return token;
}

void ClientRegistry::Touch(const std::string& client_id, std::uint64_t token, std::int64_t now_ms,
                           const std::string& ipv4, std::uint16_t ipv4_port, const std::string& ipv6,
                           std::uint16_t ipv6_port, const std::string& tcp_ip, std::uint16_t tcp_port) {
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
  if (!tcp_ip.empty()) {
    found->second.info.tcp_ip = tcp_ip;
    found->second.info.tcp_port = tcp_port;
  }
  found->second.info.ipv6 = ipv6;
  if (ipv6_port != 0) {
    found->second.info.ipv6_port = ipv6_port;
  }
}

void ClientRegistry::Remove(const std::string& client_id, std::uint64_t token) {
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

void ClientRegistry::CloseAll() {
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

std::vector<ClientInfo> ClientRegistry::List() const {
  std::lock_guard<std::mutex> lock(mutex_);
  std::vector<ClientInfo> result;
  result.reserve(clients_.size());
  for (const auto& entry : clients_) {
    result.push_back(entry.second.info);
  }
  return result;
}

bool ClientRegistry::Find(const std::string& client_id, ClientInfo* info) const {
  if (info == nullptr) {
    return false;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  const auto found = clients_.find(client_id);
  if (found == clients_.end()) {
    return false;
  }
  *info = found->second.info;
  return true;
}

bool ClientRegistry::Send(const std::string& client_id, std::string message) {
  std::function<void(std::string)> send;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto found = clients_.find(client_id);
    if (found == clients_.end() || !found->second.send) {
      return false;
    }
    send = found->second.send;
  }
  send(std::move(message));
  return true;
}
