#ifndef HYBRID_CLIENT_CORE_MUL_SENDER_H_
#define HYBRID_CLIENT_CORE_MUL_SENDER_H_

#include <boost/asio/executor_work_guard.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/udp.hpp>

#include <atomic>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

// IPv4 局域网组播发送。
class MulSender {
public:
  static MulSender& GetInstance();

  MulSender(const MulSender&) = delete;
  MulSender& operator=(const MulSender&) = delete;

  // group 必须是 IPv4 组播地址。已经启动时直接返回。
  void Start(const std::string& group, unsigned short port, const std::string& client_id,
             const std::string& display_name, const std::string& broadcast_type,
             const std::string& server_name);
  void SetLanPort(unsigned short lan_port);

private:
  MulSender();
  ~MulSender();

  void Send(std::string payload);
  void StopWorker();
  void StartWrite();
  void OnSend(const boost::system::error_code& ec);
  void FailStart(const char* what, const boost::system::error_code& ec);
  void AnnounceLoop();
  void Announce();

  std::size_t max_datagram_bytes_ = 2048;
  int lan_hops_ = 1;
  std::string packet_header_ = "HP2P";
  std::int64_t announce_interval_ms_ = 30000;
  std::mutex identity_mu_;
  std::string client_id_;
  std::string display_name_;
  std::string broadcast_type_;
  std::string server_name_;
  unsigned short lan_port_ = 0;
  boost::asio::io_context ioc_;
  std::unique_ptr<boost::asio::executor_work_guard<boost::asio::io_context::executor_type>> work_;
  boost::asio::ip::udp::socket socket_;
  boost::asio::ip::udp::endpoint target_;
  std::deque<std::string> queue_;
  std::thread worker_;
  std::thread announce_thread_;

  std::atomic<bool> running_{false};
  bool writing_ = false;
  bool closing_ = false;
};

#endif
