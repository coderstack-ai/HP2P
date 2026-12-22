#ifndef HYBRID_CLIENT_CORE_MUL_RECEIVER_H_
#define HYBRID_CLIENT_CORE_MUL_RECEIVER_H_

#include <boost/asio/executor_work_guard.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/udp.hpp>

#include <array>
#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct MulClient {
  std::string client_id;
  std::string display_name;
  std::string lan_ipv4;
  unsigned short lan_port = 0;
  std::int64_t seen_at_ms = 0;
};

// IPv4 局域网组播接收。
class MulReceiver {
public:
  static MulReceiver& GetInstance();

  MulReceiver(const MulReceiver&) = delete;
  MulReceiver& operator=(const MulReceiver&) = delete;

  // group 必须是 IPv4 组播地址。已经启动时直接返回。
  void Start(const std::string& group, unsigned short port, const std::string& client_id,
             const std::string& broadcast_type, const std::string& server_name);
  std::vector<MulClient> GetUsers();

private:
  MulReceiver();
  ~MulReceiver();

  void StopWorker();
  void DoReceive();
  void OnReceive(const boost::system::error_code& ec, std::size_t bytes);
  void FailStart(const char* what, const boost::system::error_code& ec);
  void HandlePayload(const std::string& payload, const std::string& ipv4);
  void ExpireUsers(std::int64_t now_ms);
  std::int64_t NowMs() const;
  bool IsClientId(const std::string& id) const;

  std::string packet_header_ = "HP2P";
  std::int64_t lan_expire_ms_ = 90000;
  std::string client_id_;
  std::string broadcast_type_;
  std::string server_name_;

  boost::asio::io_context ioc_;
  std::unique_ptr<boost::asio::executor_work_guard<boost::asio::io_context::executor_type>> work_;
  boost::asio::ip::udp::socket socket_;
  boost::asio::ip::udp::endpoint remote_;
  std::array<char, 2048> buffer_{};
  std::thread worker_;

  std::mutex mu_;
  std::map<std::string, MulClient> users_;

  std::atomic<bool> running_{false};
  bool closing_ = false;
};

#endif
