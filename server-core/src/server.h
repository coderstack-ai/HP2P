#ifndef HYBRID_SERVER_CORE_SERVER_H_
#define HYBRID_SERVER_CORE_SERVER_H_

#include "client_registry.h"
#include "ws_listener.h"

#include <boost/asio/io_context.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// WebSocket 服务。客户端用 Protobuf 二进制帧通讯，本类记录谁在线。
class Server {
public:
  static Server &GetInstance();

  Server(const Server &) = delete;
  Server &operator=(const Server &) = delete;

  // 已经在监听时直接返回。
  void start(std::uint16_t port);

  // 业务消息的原始 payload。由业务层解码。
  void set_business_handler(std::function<void(const std::string& client_id, const std::string& payload)> handler);
  void deliver_business(const std::string& client_id, const std::string& payload);

private:
  Server();
  ~Server();

  void listen(std::uint16_t port);

  boost::asio::io_context ioc_;
  std::shared_ptr<ClientRegistry> registry_ = std::make_shared<ClientRegistry>();
  std::shared_ptr<WSListener> listener_;
  std::vector<std::thread> workers_;
  bool running_ = false;
  std::string address_ = "127.0.0.1";
  unsigned short port_ = 9001;
  int threads_ = 0;
  int heartbeat_timeout_ms_ = 30000;
  std::mutex business_mu_;
  std::function<void(const std::string&, const std::string&)> business_handler_;
};

#endif
