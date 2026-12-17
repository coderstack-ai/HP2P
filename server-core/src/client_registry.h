#ifndef HYBRID_SERVER_CORE_CLIENT_REGISTRY_H_
#define HYBRID_SERVER_CORE_CLIENT_REGISTRY_H_

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

struct ClientInfo {
  std::string client_id;
  std::string display_name;
  std::string remote_endpoint;
  std::int64_t connected_at_ms = 0;
  std::int64_t last_seen_ms = 0;
};

using ClientCallback = std::function<void(const ClientInfo&)>;

class ClientRegistry {
 public:
  void set_on_online(ClientCallback callback);
  void set_on_offline(ClientCallback callback);

  // 同名客户端会顶掉旧连接。失败时返回 0。
  std::uint64_t add(ClientInfo info, std::function<void(std::string)> request_close);
  void touch(const std::string& client_id, std::uint64_t token, std::int64_t now_ms);
  void remove(const std::string& client_id, std::uint64_t token);
  void close_all();

  std::vector<ClientInfo> list() const;

 private:
  struct Record {
    ClientInfo info;
    std::uint64_t token = 0;
    std::function<void(std::string)> request_close;
  };

  mutable std::mutex mutex_;
  std::unordered_map<std::string, Record> clients_;
  std::uint64_t next_token_ = 1;
  ClientCallback on_online_;
  ClientCallback on_offline_;
};

#endif
