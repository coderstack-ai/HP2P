#ifndef HYBRID_CLIENT_CORE_TCP_CLIENT_H_
#define HYBRID_CLIENT_CORE_TCP_CLIENT_H_

#include "udp/udp.pb.h"

#include <boost/asio/executor_work_guard.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/steady_timer.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class TcpPeerSession;

// 向服务器 TCP 端口发送心跳。端口与 UDP 客户端相同。构造时创建线程，host 和 port 都设置后才开始连接。
// 打洞复用本机映射端口，向对端 TCP 公网地址同时连接并接受连入。
class TcpClient {
public:
  static TcpClient &GetInstance();

  TcpClient(const TcpClient &) = delete;
  TcpClient &operator=(const TcpClient &) = delete;

  // 启动工作线程。已经启动时直接返回。
  void Start();
  // 停止工作线程并关闭套接字。
  void Shutdown();
  // 保存服务器主机和端口。每次设置都会断开并用当前地址重连。
  void SetServerHostPort(const std::string &host, unsigned short port);
  // 本机 TCP 套接字绑定端口。尚未打开时返回 0。
  unsigned short LocalPort() const;
  // 向对端 TCP 公网地址打洞并发送报文。尚未连通时先发起连接。
  void PunchTo(const std::string &ip, unsigned short port, const std::string &bytes);
  // 对端 TCP 连接已建立时返回 true。
  bool HasPeer(const std::string &ip, unsigned short port) const;
  // 设置对端报文回调。handler 可以为空。
  void SetHandler(std::function<void(const std::string &ip, unsigned short port, const std::string &bytes)> handler);

private:
  friend class TcpPeerSession;

  // 构造时创建工作线程，线程内等待 host 和 port。
  TcpClient();
  ~TcpClient();

  // 工作线程入口。先等待 host 和 port，再进入 IO 循环。
  void Run();
  // 心跳线程入口。连接建立后固定每 10 秒发送一条心跳。
  void RunHeartbeat();
  void StopWorker();
  void Fail(const std::string &reason);
  void ArmReconnect();
  void OnReconnect(const boost::system::error_code &ec);
  void BeginConnect();
  // host 或 port 更新后，丢掉当前连接并按新地址重连。
  void Restart();
  void DoResolve();
  void OnResolve(std::uint64_t id, const boost::system::error_code &ec, boost::asio::ip::tcp::resolver::results_type results);
  void DoConnect();
  void OnConnect(std::uint64_t id, const boost::system::error_code &ec);
  void OpenSocket();
  void EnsurePunchListen();
  void DoAccept();
  void OnAccept(const boost::system::error_code &ec, boost::asio::ip::tcp::socket socket);
  void AttachPeer(const std::string &ip, unsigned short port, boost::asio::ip::tcp::socket socket);
  void OnPeerClosed(const std::string &ip, unsigned short port, TcpPeerSession *session);
  void OnPeerPacket(const std::string &ip, unsigned short port, const std::string &bytes);
  void DoReadLength();
  void OnReadLength(std::uint64_t id, const boost::system::error_code &ec);
  void DoReadPayload();
  void OnReadPayload(std::uint64_t id, const boost::system::error_code &ec);
  void SendHeartbeat();
  void SetConnected(bool connected);
  void OnServerPacket(const std::string &bytes);
  std::int64_t NowMs() const;
  template <typename Message> std::string EncodeDatagram(hybrid::udp::DatagramType type, const Message &message) const;
  std::string EndpointIp(const boost::asio::ip::tcp::endpoint &endpoint) const;
  bool IsIpv4Endpoint(const boost::asio::ip::tcp::endpoint &endpoint) const;
  std::string PeerKey(const std::string &ip, unsigned short port) const;
  void EnableReuse(boost::asio::ip::tcp::socket &socket);
  void EnableReuse(boost::asio::ip::tcp::acceptor &acceptor);

  boost::asio::io_context ioc_;
  std::unique_ptr<boost::asio::executor_work_guard<boost::asio::io_context::executor_type>> work_;
  boost::asio::ip::tcp::resolver resolver_;
  boost::asio::ip::tcp::socket socket_;
  boost::asio::ip::tcp::acceptor punch_acceptor_;
  boost::asio::steady_timer timer_;
  std::array<unsigned char, 4> length_bytes_{};
  std::vector<char> recv_buffer_;
  std::vector<unsigned char> write_buffer_;
  std::thread worker_;
  std::thread heartbeat_worker_;
  std::condition_variable ready_cv_;
  std::mutex heartbeat_mu_;
  std::condition_variable heartbeat_cv_;
  std::mutex socket_mu_;

  std::string server_host_;
  std::string remote_;
  unsigned short server_port_ = 0;
  unsigned short local_port_ = 0;
  unsigned short punch_port_ = 0;
  boost::asio::ip::tcp::endpoint server_;
  mutable std::mutex server_mu_;
  std::mutex handler_mu_;
  std::function<void(const std::string &, unsigned short, const std::string &)> handler_;
  mutable std::mutex peer_mu_;
  std::map<std::string, std::shared_ptr<TcpPeerSession>> peers_;
  std::map<std::string, std::deque<std::string>> pending_peer_bytes_;
  std::map<std::string, bool> connecting_peers_;

  std::atomic<bool> running_{false};
  std::atomic<bool> closing_{false};
  std::atomic<bool> stopping_{false};
  std::atomic<bool> loop_started_{false};
  std::atomic<bool> connected_{false};
  std::uint64_t resolve_id_ = 0;
  std::chrono::seconds heartbeat_interval_{10};
  std::chrono::seconds reconnect_interval_{5};
};

template <typename Message> std::string TcpClient::EncodeDatagram(hybrid::udp::DatagramType type, const Message &message) const {
  hybrid::udp::Datagram datagram;
  datagram.set_type(type);
  datagram.set_time_ms(NowMs());
  if (!message.SerializeToString(datagram.mutable_payload())) {
    return {};
  }
  std::string bytes;
  if (!datagram.SerializeToString(&bytes)) {
    return {};
  }
  return bytes;
}

#endif
