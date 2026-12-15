#ifndef HYBRID_SERVER_CORE_H_
#define HYBRID_SERVER_CORE_H_

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#if defined(_WIN32)
#  if defined(SERVER_CORE_BUILD)
#    define SERVER_CORE_API __declspec(dllexport)
#  else
#    define SERVER_CORE_API __declspec(dllimport)
#  endif
#else
#  define SERVER_CORE_API __attribute__((visibility("default")))
#endif

#if defined(_MSC_VER)
#  pragma warning(push)
#  pragma warning(disable : 4251)
#endif

namespace hybrid::server {

struct ClientInfo {
  std::string client_id;
  std::string display_name;
  std::string remote_endpoint;
  std::int64_t connected_at_ms = 0;
  std::int64_t last_seen_ms = 0;
};

// WebSocket 服务。客户端用 Protobuf 二进制帧通讯，本类记录谁在线。
// 回调运行在服务线程上，里面不能再调用 start 或 stop。
class SERVER_CORE_API Server {
 public:
  struct Config {
    std::string address = "0.0.0.0";
    unsigned short port = 9001;
    int threads = 0;
    int heartbeat_timeout_ms = 30000;
  };

  using ClientCallback = std::function<void(const ClientInfo&)>;

  explicit Server(Config config);
  ~Server();

  Server(const Server&) = delete;
  Server& operator=(const Server&) = delete;

  void set_on_online(ClientCallback callback);
  void set_on_offline(ClientCallback callback);

  void start();
  void stop();

  std::string listen_endpoint() const;
  std::vector<ClientInfo> online_clients() const;
  bool is_online(const std::string& client_id) const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace hybrid::server

#if defined(_MSC_VER)
#  pragma warning(pop)
#endif

#endif  // HYBRID_SERVER_CORE_H_
