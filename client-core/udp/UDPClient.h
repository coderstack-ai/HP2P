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

// 向服务器 UDP 端口打洞。start 只创建线程，set_port 之后才开始连接。
class UDPClient {
public:
  static UDPClient& GetInstance();

  UDPClient(const UDPClient&) = delete;
  UDPClient& operator=(const UDPClient&) = delete;

  // 已经启动时直接返回。
  void start(const std::string& host);
  void set_port(unsigned short port);

private:
  UDPClient();
  ~UDPClient();

  void stop_worker();
  void fail(const std::string& reason);
  void do_resolve();
  void on_resolve(const boost::system::error_code& ec,
                  boost::asio::ip::udp::resolver::results_type results);
  void on_connect(const boost::system::error_code& ec);
  void send_heartbeat();
  void on_send(const boost::system::error_code& ec);
  void do_receive();
  void on_receive(const boost::system::error_code& ec, std::size_t bytes);
  void arm_timer();
  void on_timer(const boost::system::error_code& ec);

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
