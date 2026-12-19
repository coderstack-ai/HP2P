#ifndef HYBRID_CLIENT_CORE_MUL_RECEIVER_H_
#define HYBRID_CLIENT_CORE_MUL_RECEIVER_H_

#include <boost/asio/executor_work_guard.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/udp.hpp>

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

// IPv4 局域网组播接收。
class MulReceiver {
public:
  static MulReceiver& GetInstance();

  MulReceiver(const MulReceiver&) = delete;
  MulReceiver& operator=(const MulReceiver&) = delete;

  // group 必须是 IPv4 组播地址。已经启动时直接返回。
  // 回调给出发送方的 ip:port 和原始数据，只在回调期间有效。
  void start(const std::string& group, unsigned short port,
             std::function<void(const std::string& from, const std::string& payload)> handler);

private:
  MulReceiver();
  ~MulReceiver();

  void stop_worker();
  void do_receive();
  void on_receive(const boost::system::error_code& ec, std::size_t bytes);

  boost::asio::io_context ioc_;
  std::unique_ptr<boost::asio::executor_work_guard<boost::asio::io_context::executor_type>> work_;
  boost::asio::ip::udp::socket socket_;
  boost::asio::ip::udp::endpoint remote_;
  std::array<char, 2048> buffer_{};
  std::thread worker_;

  std::mutex handler_mu_;
  std::function<void(const std::string&, const std::string&)> handler_;

  std::atomic<bool> running_{false};
  bool closing_ = false;
};

#endif
