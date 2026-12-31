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

class WsSession : public std::enable_shared_from_this<WsSession> {
 public:
  WsSession(tcp::socket&& socket,
            std::shared_ptr<ClientRegistry> registry,
            int heartbeat_timeout_ms,
            std::string remote_endpoint,
            unsigned short udp_port,
            std::string host);

  void Run();
  void RequestClose(std::string reason);
  void Send(std::string message);

 private:
  void OnRun();
  void OnAccept(beast::error_code ec);
  void DoRead();
  void OnRead(beast::error_code ec, std::size_t bytes_transferred);
  void HandleMessage(const char* data, std::size_t size);
  void Enqueue(std::string message);
  void StartWrite();
  void OnWrite(beast::error_code ec, std::size_t bytes_transferred);
  void BeginClose(const std::string& reason);
  void OnClose(beast::error_code ec);
  void ArmTimer();
  void OnTimer(beast::error_code ec);
  void Unregister();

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
  std::string host_;
  bool writing_ = false;
  bool closing_ = false;
  bool close_after_drain_ = false;
  bool identified_ = false;
};

#endif
