#ifndef HYBRID_SERVER_CORE_WS_SESSION_H_
#define HYBRID_SERVER_CORE_WS_SESSION_H_

#include "client_registry.h"

#include <boost/asio/steady_timer.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/websocket.hpp>

#include <cstdint>
#include <deque>
#include <memory>
#include <string>

namespace beast = boost::beast;
namespace http = beast::http;
namespace websocket = beast::websocket;
namespace net = boost::asio;
using tcp = net::ip::tcp;

class WSSession : public std::enable_shared_from_this<WSSession> {
 public:
  WSSession(tcp::socket&& socket,
            std::shared_ptr<ClientRegistry> registry,
            int heartbeat_timeout_ms,
            std::string remote_endpoint,
            unsigned short udp_port);

  void run();
  void request_close(std::string reason);

 private:
  void on_run();
  void on_accept(beast::error_code ec);
  void do_read();
  void on_read(beast::error_code ec, std::size_t bytes_transferred);
  void handle_message(const char* data, std::size_t size);
  void enqueue(std::string message);
  void start_write();
  void on_write(beast::error_code ec, std::size_t bytes_transferred);
  void begin_close(const std::string& reason);
  void on_close(beast::error_code ec);
  void arm_timer();
  void on_timer(beast::error_code ec);
  void unregister();

  websocket::stream<beast::tcp_stream> ws_;
  net::steady_timer timer_;
  beast::flat_buffer buffer_;
  std::deque<std::string> queue_;
  std::shared_ptr<ClientRegistry> registry_;
  std::string remote_endpoint_;
  std::string client_id_;
  std::string display_name_;
  std::uint64_t token_ = 0;
  int heartbeat_timeout_ms_ = 0;
  unsigned short udp_port_ = 0;
  bool writing_ = false;
  bool closing_ = false;
  bool close_after_drain_ = false;
  bool identified_ = false;
};

#endif
