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

struct PeerInfo {
  std::string client_id;
  bool online = false;
  std::string ipv4;
  unsigned short ipv4_port = 0;
  std::string ipv6;
  unsigned short ipv6_port = 0;
};

namespace beast = boost::beast;
namespace websocket = beast::websocket;
namespace net = boost::asio;
namespace ssl = net::ssl;
using tcp = net::ip::tcp;

// 连到服务器的 WebSocket 客户端。登陆和心跳在本层处理，业务 payload 原样上交。
class WssClient {
public:
  static WssClient& GetInstance();

  WssClient(const WssClient&) = delete;
  WssClient& operator=(const WssClient&) = delete;

  // connect_host 是实际连接的地址，server_name 用于 TLS 证书和 WebSocket 的 Host。
  // 已经连接时直接返回。登陆被拒绝或超时会抛异常。
  void Start(const std::string& connect_host, const std::string& server_name,
             const std::string& client_id, const std::string& display_name);

  void SetBusinessHandler(std::function<void(const std::string& payload)> handler);
  void SetPeerInfoHandler(std::function<void(const PeerInfo& info)> handler);
  void SendBusiness(std::string payload);
  void SendRelay(const std::string& target_id, std::string payload);
  PeerInfo QueryPeer(const std::string& client_id);

  // UDP 心跳应答里的公网地址。
  void SetPublicAddress(const std::string& ip, unsigned short port);
  void SetIpv6Info(const std::string& address, unsigned short port);

private:
  WssClient();
  ~WssClient();

  void StopWorker();
  void CompleteLogin(bool ok, std::string error);
  void Fail(const std::string& reason);

  void DoResolve();
  void OnResolve(beast::error_code ec, tcp::resolver::results_type results);
  void OnConnect(beast::error_code ec, tcp::resolver::results_type::endpoint_type endpoint);
  void OnSslHandshake(beast::error_code ec);
  void OnHandshake(beast::error_code ec);
  void DoRead();
  void OnRead(beast::error_code ec, std::size_t bytes_transferred);
  void HandleMessage(const char* data, std::size_t size);
  void Enqueue(std::string message);
  void StartWrite();
  void OnWrite(beast::error_code ec, std::size_t bytes_transferred);
  void ArmHeartbeat();
  void OnHeartbeat(beast::error_code ec);
  void DeliverBusiness(const std::string& payload);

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
  unsigned short port_ = 443;
  unsigned short public_port_ = 0;
  unsigned short ipv6_port_ = 0;
  std::mutex public_mu_;
  std::mutex ipv6_mu_;

  std::mutex business_mu_;
  std::function<void(const std::string&)> business_handler_;
  std::function<void(const PeerInfo&)> peer_info_handler_;

  std::mutex query_mu_;
  std::condition_variable query_cv_;
  std::string query_id_;
  bool query_finished_ = false;
  PeerInfo query_info_;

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
