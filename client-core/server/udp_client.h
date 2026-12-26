#ifndef HYBRID_CLIENT_CORE_UDP_CLIENT_H_
#define HYBRID_CLIENT_CORE_UDP_CLIENT_H_

#include "udp/udp.pb.h"

#include <boost/asio/executor_work_guard.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/udp.hpp>
#include <boost/asio/steady_timer.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

// 向服务器 UDP 端口发送心跳。构造时创建线程，host 和 port 都设置后才开始连接。
class UdpClient {
public:
  static UdpClient &GetInstance();

  UdpClient(const UdpClient &) = delete;
  UdpClient &operator=(const UdpClient &) = delete;

  // 启动工作线程。已经启动时直接返回。
  void Start();
  // 停止工作线程并关闭套接字。
  void Shutdown();
  // 保存服务器主机名或地址。每次设置都会断开并用当前地址重连。
  void SetServerHost(const std::string &host);
  // 保存服务器 UDP 端口。每次设置都会断开并用当前地址重连。
  void SetServerPort(unsigned short port);
  // 保存本机局域网 UDP 端口。远程报文到达后转发到 127.0.0.1:lan_port。
  void SetLanPort(unsigned short port);
  // 向指定地址发送 UDP 报文。打洞和公网 QUIC 都走这条已映射的套接字。
  void SendTo(const std::string &ip, unsigned short port, const std::string &bytes);
  // 本机 UDP 套接字绑定端口。尚未打开时返回 0。
  unsigned short LocalPort() const;
  // 设置非服务器报文回调。handler 可以为空。
  void SetHandler(std::function<void(const std::string &ip, unsigned short port,
                                     const std::string &bytes)>
                      handler);

private:
  // 构造时创建工作线程，线程内等待 host 和 port。
  UdpClient();
  ~UdpClient();

  // 工作线程入口。先等待 host 和 port，再进入 IO 循环。
  void Run();
  void StopWorker();
  void Fail(const std::string &reason);
  void ArmReconnect();
  void OnReconnect(const boost::system::error_code &ec);
  void BeginConnect();
  // host 或 port 更新后，丢掉当前连接并按新地址重连。
  void Restart();
  void DoResolve();
  void OnResolve(std::uint64_t id, const boost::system::error_code &ec, boost::asio::ip::udp::resolver::results_type results);
  void OpenSocket();
  void OpenLanChannel();
  void ForwardToLan(const std::string &ip, unsigned short port,
                    const std::string &bytes);
  void DoReceive();
  void OnReceive(const boost::system::error_code &ec, std::size_t bytes);
  void SendHeartbeat();
  void ArmTimer();
  void OnTimer(const boost::system::error_code &ec);
  bool IsServer(const std::string &ip, unsigned short port) const;
  void OnServerPacket(const std::string &bytes);
  std::int64_t NowMs() const;
  template <typename Message> std::string EncodeDatagram(hybrid::udp::DatagramType type, const Message &message) const;
  std::string EndpointIp(const boost::asio::ip::udp::endpoint &endpoint) const;
  bool IsIpv4Endpoint(const boost::asio::ip::udp::endpoint &endpoint) const;

  boost::asio::io_context ioc_;
  std::unique_ptr<boost::asio::executor_work_guard<boost::asio::io_context::executor_type>> work_;
  boost::asio::ip::udp::resolver resolver_;
  boost::asio::ip::udp::socket socket_;
  boost::asio::ip::udp::socket lan_socket_;
  boost::asio::ip::udp::endpoint recv_remote_;
  boost::asio::steady_timer timer_;
  std::array<char, 65535> recv_buffer_{};
  std::thread worker_;
  std::condition_variable ready_cv_;

  std::string server_host_;
  std::string remote_;
  unsigned short server_port_ = 0;
  unsigned short lan_port_ = 0;
  unsigned short local_port_ = 0;
  boost::asio::ip::udp::endpoint server_;
  mutable std::mutex server_mu_;
  std::mutex handler_mu_;
  std::function<void(const std::string &, unsigned short, const std::string &)>
      handler_;

  std::atomic<bool> running_{false};
  std::atomic<bool> closing_{false};
  std::atomic<bool> stopping_{false};
  std::atomic<bool> loop_started_{false};
  std::uint64_t resolve_id_ = 0;
  std::chrono::seconds heartbeat_interval_{10};
  std::chrono::seconds reconnect_interval_{5};
};

template <typename Message> std::string UdpClient::EncodeDatagram(hybrid::udp::DatagramType type, const Message &message) const {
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
