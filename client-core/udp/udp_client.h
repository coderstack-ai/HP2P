#ifndef HYBRID_CLIENT_CORE_UDP_CLIENT_H_
#define HYBRID_CLIENT_CORE_UDP_CLIENT_H_

#include <boost/asio/executor_work_guard.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/udp.hpp>
#include <boost/asio/steady_timer.hpp>

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>

// 向服务器 UDP 端口打洞。Start 只创建线程，SetPort 之后才开始连接。
class UdpClient {
public:
  static UdpClient& GetInstance();

  UdpClient(const UdpClient&) = delete;
  UdpClient& operator=(const UdpClient&) = delete;

  // 已经启动时直接返回。
  void Start(const std::string& host);
  void SetPort(unsigned short port);

private:
  UdpClient();
  ~UdpClient();

  void StopWorker();
  void Fail(const std::string& reason);
  void DoResolve();
  void OnResolve(const boost::system::error_code& ec,
                  boost::asio::ip::udp::resolver::results_type results);
  void OnConnect(const boost::system::error_code& ec);
  void SendHeartbeat();
  void OnSend(const boost::system::error_code& ec);
  void DoReceive();
  void OnReceive(const boost::system::error_code& ec, std::size_t bytes);
  void ArmTimer();
  void OnTimer(const boost::system::error_code& ec);

  boost::asio::io_context ioc_;
  std::unique_ptr<boost::asio::executor_work_guard<boost::asio::io_context::executor_type>> work_;
  boost::asio::ip::udp::resolver resolver_;
  boost::asio::ip::udp::socket socket_;
  boost::asio::steady_timer timer_;
  std::thread worker_;

  std::string host_;
  std::string remote_;
  std::string outbound_;
  std::array<char, 2048> inbound_{};
  unsigned short port_ = 0;

  std::atomic<bool> running_{false};
  bool writing_ = false;
  bool closing_ = false;
};

#endif
