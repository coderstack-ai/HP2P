#ifndef HYBRID_SERVER_CORE_UDP_SERVER_H_
#define HYBRID_SERVER_CORE_UDP_SERVER_H_

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/udp.hpp>

#include <array>
#include <cstdint>
#include <thread>

// 监听 UDP。收到心跳后，把该客户端的公网地址回给它。
class UDPServer {
public:
  static UDPServer& GetInstance();

  UDPServer(const UDPServer&) = delete;
  UDPServer& operator=(const UDPServer&) = delete;

  // 已经在监听时直接返回。
  void start(unsigned short port);
  unsigned short port() const { return port_; }

private:
  UDPServer();
  ~UDPServer();

  void do_receive();
  void on_receive(const boost::system::error_code& ec, std::size_t bytes);

  boost::asio::io_context ioc_;
  boost::asio::ip::udp::socket socket_;
  boost::asio::ip::udp::endpoint remote_;
  std::array<char, 2048> buffer_{};
  std::thread worker_;
  bool running_ = false;
  unsigned short port_ = 0;
};

#endif
