#ifndef HYBRID_SERVER_CORE_WS_SERVER_H_
#define HYBRID_SERVER_CORE_WS_SERVER_H_

#include "client_registry.h"
#include "ws_listener.h"

#include <boost/asio/io_context.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <vector>

// WebSocket 服务。客户端用 Protobuf 二进制帧通讯，本类记录谁在线。
class WsServer {
public:
  static WsServer &GetInstance();

  WsServer(const WsServer &) = delete;
  WsServer &operator=(const WsServer &) = delete;

  // 已经在监听时直接返回。host 和 port 写进登陆应答，供客户端连接 UDP 和 TCP。
  void Start(std::uint16_t port, std::uint16_t udp_port, std::string host);

private:
  WsServer() = default;
  ~WsServer();

  void Listen(std::uint16_t port, std::uint16_t udp_port, std::string host);

  boost::asio::io_context ioc_;
  std::shared_ptr<ClientRegistry> registry_ = std::make_shared<ClientRegistry>();
  std::shared_ptr<WsListener> listener_;
  std::vector<std::thread> workers_;
  bool running_ = false;
  std::string address_ = "127.0.0.1";
  unsigned short port_ = 9001;
  unsigned short udp_port_ = 0;
  std::string host_;
  int threads_ = 0;
  int heartbeat_timeout_ms_ = 60000;
};

#endif
