#ifndef HYBRID_SERVER_CORE_WS_LISTENER_H_
#define HYBRID_SERVER_CORE_WS_LISTENER_H_

#include "ws_session.h"

#include <memory>

class WsListener : public std::enable_shared_from_this<WsListener> {
 public:
  WsListener(net::io_context& ioc,
           tcp::endpoint endpoint,
           std::shared_ptr<ClientRegistry> registry,
           int heartbeat_timeout_ms,
           unsigned short udp_port,
           std::string host);

  void Run();
  void Close();

 private:
  void DoAccept();
  void OnAccept(beast::error_code ec, tcp::socket socket);

  net::io_context& ioc_;
  tcp::acceptor acceptor_;
  std::shared_ptr<ClientRegistry> registry_;
  int heartbeat_timeout_ms_ = 0;
  unsigned short udp_port_ = 0;
  std::string host_;
};

#endif
