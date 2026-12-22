#ifndef HYBRID_CLIENT_CORE_UDP_CLIENT_H_
#define HYBRID_CLIENT_CORE_UDP_CLIENT_H_

#include <boost/asio/executor_work_guard.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/udp.hpp>
#include <boost/asio/steady_timer.hpp>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

// 向服务器 UDP 端口打洞。收发都走本机统一 UDP 端口。Start 只创建线程，SetPort 之后才开始连接。
class UdpClient {
public:
  static UdpClient& GetInstance();

  UdpClient(const UdpClient&) = delete;
  UdpClient& operator=(const UdpClient&) = delete;

  // 已经启动时直接返回。
  void Start(const std::string& host);
  void SetPort(unsigned short port);
  void SendTo(const std::string& ip, unsigned short port, std::string bytes);
  // 统一端口收到的报文先到这里。来自服务器的留下处理，其余转给 UDPServer。
  void OnDatagram(const std::string& ip, unsigned short port, const std::string& bytes);

private:
  UdpClient();
  ~UdpClient();

  void StopWorker();
  void Fail(const std::string& reason);
  void DoResolve();
  void OnResolve(const boost::system::error_code& ec,
                  boost::asio::ip::udp::resolver::results_type results);
  void SendHeartbeat();
  void ArmTimer();
  void OnTimer(const boost::system::error_code& ec);
  bool IsServer(const std::string& ip, unsigned short port) const;
  void OnServerPacket(const std::string& bytes);

  boost::asio::io_context ioc_;
  std::unique_ptr<boost::asio::executor_work_guard<boost::asio::io_context::executor_type>> work_;
  boost::asio::ip::udp::resolver resolver_;
  boost::asio::steady_timer timer_;
  std::thread worker_;

  std::string host_;
  std::string remote_;
  unsigned short port_ = 0;
  boost::asio::ip::udp::endpoint server_;
  mutable std::mutex server_mu_;

  std::atomic<bool> running_{false};
  bool closing_ = false;
};

#endif
