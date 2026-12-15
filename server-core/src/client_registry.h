#ifndef HYBRID_SERVER_CORE_CLIENT_REGISTRY_H_
#define HYBRID_SERVER_CORE_CLIENT_REGISTRY_H_

#include "server-core.h"

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>

namespace hybrid::server {

class ClientRegistry {
 public:
  void set_on_online(Server::ClientCallback callback);
  void set_on_offline(Server::ClientCallback callback);

  // 同名客户端会顶掉旧连接。失败时返回 0。
  std::uint64_t add(ClientInfo info, std::function<void(std::string)> request_close);
  void touch(const std::string& client_id, std::uint64_t token, std::int64_t now_ms);
  void remove(const std::string& client_id, std::uint64_t token);
  void close_all();

  std::vector<ClientInfo> list() const;
  bool contains(const std::string& client_id) const;

 private:
  struct Record {
    ClientInfo info;
    std::uint64_t token = 0;
    std::function<void(std::string)> request_close;
  };

  mutable std::mutex mutex_;
  std::unordered_map<std::string, Record> clients_;
  std::uint64_t next_token_ = 1;
  Server::ClientCallback on_online_;
  Server::ClientCallback on_offline_;
};

}  // namespace hybrid::server

#endif
