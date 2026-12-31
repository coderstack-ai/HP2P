#ifndef HYBRID_SERVER_CORE_TCP_SERVER_H_
#define HYBRID_SERVER_CORE_TCP_SERVER_H_

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>

#include <cstdint>
#include <memory>
#include <thread>

class TcpSession;

// 监听 TCP，端口与 UDP 服务相同。收到心跳后，把该客户端的公网地址回给它。
class TcpServer {
public:
  static TcpServer& GetInstance();

  TcpServer(const TcpServer&) = delete;
  TcpServer& operator=(const TcpServer&) = delete;

  // 已经在监听时直接返回。
  void Start(unsigned short port);
  unsigned short Port() const { return port_; }

private:
  TcpServer();
  ~TcpServer();

  void DoAccept();
  void OnAccept(const boost::system::error_code& ec, boost::asio::ip::tcp::socket socket);
  void FailStart(const char* what, unsigned short port, const boost::system::error_code& ec);

  boost::asio::io_context ioc_;
  boost::asio::ip::tcp::acceptor acceptor_;
  std::thread worker_;
  bool running_ = false;
  unsigned short port_ = 0;
};

#endif
