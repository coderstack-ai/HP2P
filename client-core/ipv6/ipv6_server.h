#ifndef HYBRID_CLIENT_CORE_IPV6_SERVER_H_
#define HYBRID_CLIENT_CORE_IPV6_SERVER_H_

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>

#include <atomic>
#include <memory>
#include <thread>

// 本机有可用 IPv6 地址时，在随机端口上监听。
class Ipv6Server {
public:
  static Ipv6Server& GetInstance();

  Ipv6Server(const Ipv6Server&) = delete;
  Ipv6Server& operator=(const Ipv6Server&) = delete;

  // 没有可用地址或已经启动时直接返回。
  void Start();

private:
  Ipv6Server();
  ~Ipv6Server();

  void StopWorker();
  void DoAccept();
  void OnAccept(const boost::system::error_code& ec, boost::asio::ip::tcp::socket socket);

  boost::asio::io_context ioc_;
  boost::asio::ip::tcp::acceptor acceptor_;
  std::thread worker_;
  std::atomic<bool> running_{false};
  bool closing_ = false;
};

#endif
