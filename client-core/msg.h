#ifndef HYBRID_CLIENT_CORE_MSG_H_
#define HYBRID_CLIENT_CORE_MSG_H_

#include "wss_client.h"

#include <boost/asio/executor_work_guard.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/ip/udp.hpp>

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// 管理全部消息连接。发送时按已连接、局域网、IPv6、UDP 打洞、服务器转发的顺序尝试。
class Msg {
public:
  static Msg& GetInstance();

  Msg(const Msg&) = delete;
  Msg& operator=(const Msg&) = delete;

  void Start(const std::string& client_id);
  void SetBusinessHandler(std::function<void(const std::string& payload)> handler);
  void Send(const std::string& peer_id, std::string payload);
  void OnBusiness(const std::string& payload);
  unsigned short LanPort() const;

private:
  struct Link {
    explicit Link(boost::asio::io_context& ioc) : socket(ioc) {}

    boost::asio::ip::tcp::socket socket;
    std::string peer_id;
    std::string incoming;
    std::deque<std::string> outgoing;
    std::uint32_t body_size = 0;
    bool reading_size = true;
    bool writing = false;
    bool identified = false;
  };

  struct Assembly {
    std::uint32_t count = 0;
    std::vector<std::string> chunks;
    std::size_t received = 0;
  };

  Msg();
  ~Msg();

  void StopWorker();
  void DoAccept();
  void OnAccept(const boost::system::error_code& ec, boost::asio::ip::tcp::socket socket);
  void OnIpv6Accept(boost::asio::ip::tcp::socket socket);
  void AdoptSocket(boost::asio::ip::tcp::socket::native_handle_type native, bool ipv6,
                   bool send_hello);
  void StartLink(std::shared_ptr<Link> link, bool send_hello);
  void ReadLink(std::shared_ptr<Link> link);
  void OnLinkRead(std::shared_ptr<Link> link, const boost::system::error_code& ec);
  void WriteLink(std::shared_ptr<Link> link);
  void OnLinkWrite(std::shared_ptr<Link> link, const boost::system::error_code& ec);
  void CloseLink(std::shared_ptr<Link> link);
  void AddLink(const std::string& peer_id, std::shared_ptr<Link> link);
  bool SendLink(const std::string& peer_id, const std::string& payload);
  bool ConnectTcp(const std::string& host, unsigned short port, bool ipv6, const std::string& peer_id);
  bool FindLan(const std::string& peer_id, std::string* ipv4, unsigned short* port);
  void OnPeerInfo(const PeerInfo& info);
  void Punch(const PeerInfo& info);
  bool PunchAndWait(const PeerInfo& info);
  void OnUdpPacket(const std::string& ip, unsigned short port, const std::string& bytes);
  bool SendUdp(const std::string& peer_id, const std::string& payload);
  void Deliver(const std::string& payload);
  std::string EncodeFrame(const std::string& payload) const;
  bool IsClientId(const std::string& id) const;

  boost::asio::io_context ioc_;
  std::unique_ptr<boost::asio::executor_work_guard<boost::asio::io_context::executor_type>> work_;
  boost::asio::ip::tcp::acceptor lan_acceptor_;
  std::thread worker_;

  std::string client_id_;
  unsigned short lan_port_ = 0;
  std::uint32_t next_msg_id_ = 1;

  std::mutex mu_;
  std::map<std::string, std::shared_ptr<Link>> links_;
  std::map<std::string, boost::asio::ip::udp::endpoint> udp_peers_;
  std::map<std::string, Assembly> assemblies_;
  std::function<void(const std::string&)> business_handler_;

  std::mutex punch_mu_;
  std::condition_variable punch_cv_;

  bool running_ = false;
  bool closing_ = false;
};

#endif  // HYBRID_CLIENT_CORE_MSG_H_
