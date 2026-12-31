#ifndef HYBRID_SERVER_CORE_UDP_SERVER_H_
#define HYBRID_SERVER_CORE_UDP_SERVER_H_

#include "udp/udp.pb.h"

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/udp.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>

// 监听 UDP。收到心跳后，把该客户端的公网地址回给它。
class UdpServer {
public:
  static UdpServer& GetInstance();

  UdpServer(const UdpServer&) = delete;
  UdpServer& operator=(const UdpServer&) = delete;

  // 已经在监听时直接返回。
  void Start(unsigned short port);
  unsigned short Port() const { return port_; }

private:
  UdpServer();
  ~UdpServer();

  void DoReceive();
  void OnReceive(const boost::system::error_code& ec, std::size_t bytes);
  void FailStart(const char* what, unsigned short port, const boost::system::error_code& ec);
  std::int64_t NowMs() const;
  template <typename Message> std::string EncodeDatagram(hybrid::udp::DatagramType type, const Message& message) const;

  boost::asio::io_context ioc_;
  boost::asio::ip::udp::socket socket_;
  boost::asio::ip::udp::endpoint remote_;
  std::array<char, 2048> buffer_{};
  std::thread worker_;
  std::unordered_set<std::string> peers_;
  std::unordered_set<std::string> kicked_peers_;
  std::unordered_map<std::string, std::int64_t> last_heartbeat_ms_;
  bool running_ = false;
  unsigned short port_ = 0;
  std::int64_t max_clock_skew_ms_ = 5000;
  std::int64_t min_heartbeat_interval_ms_ = 8000;
};

template <typename Message> std::string UdpServer::EncodeDatagram(hybrid::udp::DatagramType type, const Message& message) const {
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
