#ifndef HYBRID_SERVER_CORE_WS_LISTENER_H_
#define HYBRID_SERVER_CORE_WS_LISTENER_H_

#include "ws_session.h"

#include <memory>

class WSListener : public std::enable_shared_from_this<WSListener> {
 public:
  WSListener(net::io_context& ioc,
           tcp::endpoint endpoint,
           std::shared_ptr<ClientRegistry> registry,
           int heartbeat_timeout_ms,
           unsigned short udp_port);

  void run();
  void close();

 private:
  void do_accept();
  void on_accept(beast::error_code ec, tcp::socket socket);

  net::io_context& ioc_;
  tcp::acceptor acceptor_;
  std::shared_ptr<ClientRegistry> registry_;
  int heartbeat_timeout_ms_ = 0;
  unsigned short udp_port_ = 0;
};

#endif
