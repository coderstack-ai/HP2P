#ifndef HYBRID_CLIENT_CORE_WSS_CLIENT_H_
#define HYBRID_CLIENT_CORE_WSS_CLIENT_H_

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/ssl/context.hpp>
#include <boost/asio/steady_timer.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace beast = boost::beast;
namespace websocket = beast::websocket;
namespace net = boost::asio;
namespace ssl = net::ssl;
using tcp = net::ip::tcp;

// 连到服务器的 WebSocket 客户端。登陆和心跳在本层处理，业务 payload 原样上交。
class WSSClient {
public:
  static WSSClient& GetInstance();

  WSSClient(const WSSClient&) = delete;
  WSSClient& operator=(const WSSClient&) = delete;

  // connect_host 是实际连接的地址，server_name 用于 TLS 证书和 WebSocket 的 Host。
  // 已经连接时直接返回。登陆被拒绝或超时会抛异常。
  void start(const std::string& connect_host, const std::string& server_name, std::uint16_t port,
             const std::string& client_id, const std::string& display_name);

  void set_business_handler(std::function<void(const std::string& payload)> handler);
  void send_business(std::string payload);

  // UDP 心跳应答里的公网地址。
  void set_public_address(const std::string& ip, unsigned short port);
  void set_ipv6_info(const std::string& address, unsigned short port);

private:
  WSSClient();
  ~WSSClient();

  void stop_worker();
  void complete_login(bool ok, std::string error);
  void fail(const std::string& reason);

  void do_resolve();
  void on_resolve(beast::error_code ec, tcp::resolver::results_type results);
  void on_connect(beast::error_code ec, tcp::resolver::results_type::endpoint_type endpoint);
  void on_ssl_handshake(beast::error_code ec);
  void on_handshake(beast::error_code ec);
  void do_read();
  void on_read(beast::error_code ec, std::size_t bytes_transferred);
  void handle_message(const char* data, std::size_t size);
  void enqueue(std::string message);
  void start_write();
  void on_write(beast::error_code ec, std::size_t bytes_transferred);
  void arm_heartbeat();
  void on_heartbeat(beast::error_code ec);
  void deliver_business(const std::string& payload);

  net::io_context ioc_;
  ssl::context ssl_ctx_;
  tcp::resolver resolver_;
  websocket::stream<beast::ssl_stream<beast::tcp_stream>> ws_;
  net::steady_timer timer_;
  beast::flat_buffer buffer_;
  std::deque<std::string> queue_;
  std::thread worker_;

  std::string connect_host_;
  std::string server_name_;
  std::string remote_;
  std::string client_id_;
  std::string display_name_;
  std::string public_ip_;
  std::string ipv6_address_;
  unsigned short port_ = 0;
  unsigned short public_port_ = 0;
  unsigned short ipv6_port_ = 0;
  std::mutex public_mu_;
  std::mutex ipv6_mu_;

  std::mutex business_mu_;
  std::function<void(const std::string&)> business_handler_;

  std::mutex login_mu_;
  std::condition_variable login_cv_;
  bool login_finished_ = false;
  bool login_ok_ = false;
  std::string login_error_;

  std::atomic<bool> running_{false};
  bool writing_ = false;
  bool closing_ = false;
  bool logged_in_ = false;
};

#endif
