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
  // 客户端心跳上报的 UDP / TCP 公网 IPv4 和本机 IPv6 监听地址。未上报时为空。
  std::string ipv4;
  std::string ipv6;
  std::string tcp_ip;
  std::uint16_t ipv4_port = 0;
  std::uint16_t ipv6_port = 0;
  std::uint16_t tcp_port = 0;
  std::int64_t connected_at_ms = 0;
  std::int64_t last_seen_ms = 0;
  // 最近一次心跳的时间。还没收到心跳时为 0。
  std::int64_t last_heartbeat_ms = 0;
  bool online = false;
};

using ClientCallback = std::function<void(const ClientInfo&)>;

class ClientRegistry {
 public:
  void SetOnOnline(ClientCallback callback);
  void SetOnOffline(ClientCallback callback);

  // 同一 client_id 已经在线时拒绝登记。失败时返回 0。
  std::uint64_t Add(ClientInfo info, std::function<void(std::string)> request_close,
                    std::function<void(std::string)> send);
  void Touch(const std::string& client_id, std::uint64_t token, std::int64_t now_ms,
             const std::string& ipv4, std::uint16_t ipv4_port, const std::string& ipv6,
             std::uint16_t ipv6_port, const std::string& tcp_ip, std::uint16_t tcp_port);
  void Remove(const std::string& client_id, std::uint64_t token);
  void CloseAll();

  std::vector<ClientInfo> List() const;
  bool Find(const std::string& client_id, ClientInfo* info) const;
  bool Send(const std::string& client_id, std::string message);

 private:
  struct Record {
    ClientInfo info;
    std::uint64_t token = 0;
    std::function<void(std::string)> request_close;
    std::function<void(std::string)> send;
  };

  mutable std::mutex mutex_;
  std::unordered_map<std::string, Record> clients_;
  std::uint64_t next_token_ = 1;
  ClientCallback on_online_;
  ClientCallback on_offline_;
};

#endif
