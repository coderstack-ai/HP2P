#ifndef HYBRID_CLIENT_CORE_MUL_SENDER_H_
#define HYBRID_CLIENT_CORE_MUL_SENDER_H_

#include <boost/asio/executor_work_guard.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/udp.hpp>

#include <atomic>
#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <thread>

// IPv4 局域网组播发送。
class MulSender {
public:
  static MulSender& GetInstance();

  MulSender(const MulSender&) = delete;
  MulSender& operator=(const MulSender&) = delete;

  // group 必须是 IPv4 组播地址。已经启动时直接返回。
  void start(const std::string& group, unsigned short port);
  void send(std::string payload);

private:
  MulSender();
  ~MulSender();

  void stop_worker();
  void start_write();
  void on_send(const boost::system::error_code& ec);

  boost::asio::io_context ioc_;
  std::unique_ptr<boost::asio::executor_work_guard<boost::asio::io_context::executor_type>> work_;
  boost::asio::ip::udp::socket socket_;
  boost::asio::ip::udp::endpoint target_;
  std::deque<std::string> queue_;
  std::thread worker_;

  std::atomic<bool> running_{false};
  bool writing_ = false;
  bool closing_ = false;
};

#endif
