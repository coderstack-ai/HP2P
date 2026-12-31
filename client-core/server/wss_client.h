#ifndef HYBRID_CLIENT_CORE_WSS_CLIENT_H_
#define HYBRID_CLIENT_CORE_WSS_CLIENT_H_

#include "ws/ws.pb.h"

#include <boost/asio/executor_work_guard.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/address_v6.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/ssl/context.hpp>
#include <boost/asio/steady_timer.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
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
  std::string tcp_ip;
  unsigned short tcp_port = 0;
};

namespace beast = boost::beast;
namespace websocket = beast::websocket;
namespace net = boost::asio;
namespace ssl = net::ssl;
using tcp = net::ip::tcp;

// 连到服务器的 WebSocket 客户端。登陆、心跳和对端查询在本层处理。
class WssClient {
public:
  static WssClient &GetInstance();

  WssClient(const WssClient &) = delete;
  WssClient &operator=(const WssClient &) = delete;

  // 启动工作线程。已经启动时直接返回。
  void Start();
  // 停止工作线程并断开当前连接。
  void Shutdown();
  // 保存连接地址和证书名。每次设置都会断开并用新的 host 重连。
  void SetHost(const std::string &connect_host, const std::string &server_name);
  // 保存客户端 ID 和显示名。
  void SetClient(const std::string &client_id, const std::string &client_name);

  // UDP 心跳应答里的公网地址。
  void SetPublicAddress(const std::string &ip, unsigned short port);
  // 读取已经拿到的 UDP 公网地址。还没有时返回 false。
  bool GetPublicAddress(std::string *ip, unsigned short *port) const;
  // TCP 心跳应答里的公网地址。
  void SetPublicTcpAddress(const std::string &ip, unsigned short port);
  // 读取已经拿到的 TCP 公网地址。还没有时返回 false。
  bool GetPublicTcpAddress(std::string *ip, unsigned short *port) const;
  // 立刻向服务器上报当前地址，让对端查询能拿到最新公网端口。
  void ReportAddress();
  // 本机局域网监听端口。心跳始终上报这个端口；存在 IPv6 时它就是 IPv6 端口。
  void SetLanPort(unsigned short port);

  // 返回登陆状态
  bool IsLoggedIn() const;
  // 返回最近一次登陆或连接失败原因。
  std::string GetLoginError() const;
  // 向服务器查询对端是否在线及其地址。查到结果返回 true，info 里 online 表示是否在线。
  bool QueryPeer(const std::string &client_id, PeerInfo *info);
  // 向服务器发起打洞请求。服务器会通知对端用本机公网地址回打。
  void RequestPunch(const std::string &client_id);
  // 服务器通知本机向对端打洞时回调。handler 可以为空。
  void SetPunchHandler(std::function<void(const PeerInfo &info)> handler);

private:
  // 构造时创建工作线程，线程内等待 connect_host 和 server_name。
  WssClient();
  ~WssClient();

  // 工作线程入口。先等待 connect_host 和 server_name，再进入 IO 循环。
  void Run();
  // 心跳线程入口。登陆成功后固定每 10 秒发送一条心跳。
  void RunHeartbeat();
  void ResetStream();
  void StopWorker();
  void Fail(const std::string &reason);
  void ArmReconnect();
  void OnReconnect(beast::error_code ec);
  void BeginConnect();
  // host 更新后，丢掉当前连接并按新地址重连。
  void Restart();
  void SendHeartbeat();
  void SetLoggedIn(bool logged_in);
  std::int64_t NowMs() const;
  template <typename Message> std::string EncodeMessage(hybrid::p2p::MessageType type, const Message &message) const;
  bool IsGlobalIpv6(const boost::asio::ip::address_v6 &address) const;
  boost::asio::ip::address_v6 FindGlobalIpv6() const;
  void LoadVerifyCerts();

  void DoResolve();
  void OnResolve(beast::error_code ec, tcp::resolver::results_type results);
  void OnConnect(beast::error_code ec, tcp::resolver::results_type::endpoint_type endpoint);
  void OnSslHandshake(beast::error_code ec);
  void OnHandshake(beast::error_code ec);
  void DoRead();
  void OnRead(beast::error_code ec, std::size_t bytes_transferred);
  void HandleMessage(const char *data, std::size_t size);
  void Enqueue(std::string message);
  void StartWrite();
  void OnWrite(beast::error_code ec, std::size_t bytes_transferred);

  net::io_context ioc_;
  std::unique_ptr<boost::asio::executor_work_guard<boost::asio::io_context::executor_type>> work_;
  ssl::context ssl_ctx_;
  tcp::resolver resolver_;
  std::unique_ptr<websocket::stream<beast::ssl_stream<beast::tcp_stream>>> ws_;
  net::steady_timer timer_;
  beast::flat_buffer buffer_;
  std::deque<std::string> queue_;
  std::thread worker_;
  std::thread heartbeat_worker_;
  std::mutex settings_mu_;
  std::condition_variable ready_cv_;
  std::mutex heartbeat_mu_;
  std::condition_variable heartbeat_cv_;

  std::string connect_host_;
  std::string server_name_;
  std::string remote_;
  std::string client_id_;
  std::string display_name_;
  std::string public_ip_;
  std::string public_tcp_ip_;
  std::string ipv6_address_;
  unsigned short port_ = 443;
  unsigned short public_port_ = 0;
  unsigned short public_tcp_port_ = 0;
  unsigned short lan_port_ = 0;
  mutable std::mutex public_mu_;
  std::mutex ipv6_mu_;
  mutable std::mutex login_error_mu_;
  std::string login_error_;
  std::mutex peer_mu_;
  std::condition_variable peer_cv_;
  std::string peer_query_id_;
  PeerInfo peer_info_;
  bool peer_waiting_ = false;
  bool peer_ready_ = false;
  std::function<void(const PeerInfo &info)> punch_handler_;

  std::atomic<bool> running_{false};
  std::atomic<bool> closing_{false};
  std::atomic<bool> logged_in_{false};
  std::atomic<bool> stopping_{false};
  std::atomic<bool> loop_started_{false};
  std::atomic<bool> host_applied_{false};
  bool writing_ = false;

  std::size_t max_message_bytes_ = 64 * 1024 * 1024;
  std::size_t max_id_bytes_ = 128;
  std::chrono::seconds heartbeat_interval_{10};
  std::chrono::seconds reconnect_interval_{5};
};

template <typename Message> std::string WssClient::EncodeMessage(hybrid::p2p::MessageType type, const Message &message) const {
  hybrid::p2p::Envelope envelope;
  envelope.set_type(type);
  envelope.set_time_ms(NowMs());
  if (!message.SerializeToString(envelope.mutable_payload())) {
    return {};
  }
  std::string bytes;
  if (!envelope.SerializeToString(&bytes)) {
    return {};
  }
  return bytes;
}

#endif
