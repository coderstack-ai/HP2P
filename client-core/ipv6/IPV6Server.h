#ifndef HYBRID_CLIENT_CORE_IPV6_SERVER_H_
#define HYBRID_CLIENT_CORE_IPV6_SERVER_H_

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>

#include <atomic>
#include <memory>
#include <thread>

// 本机有可用 IPv6 地址时，在随机端口上监听。
class IPV6Server {
public:
  static IPV6Server& GetInstance();

  IPV6Server(const IPV6Server&) = delete;
  IPV6Server& operator=(const IPV6Server&) = delete;

  // 没有可用地址或已经启动时直接返回。
  void start();

private:
  IPV6Server();
  ~IPV6Server();

  void stop_worker();
  void do_accept();
  void on_accept(const boost::system::error_code& ec, boost::asio::ip::tcp::socket socket);

  boost::asio::io_context ioc_;
  boost::asio::ip::tcp::acceptor acceptor_;
  std::thread worker_;
  std::atomic<bool> running_{false};
  bool closing_ = false;
};

#endif
