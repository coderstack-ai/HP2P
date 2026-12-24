#ifndef HYBRID_CLIENT_CORE_MUL_SENDER_H_
#define HYBRID_CLIENT_CORE_MUL_SENDER_H_

#include <boost/asio/executor_work_guard.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/address_v4.hpp>
#include <boost/asio/ip/udp.hpp>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// IPv4 局域网组播发送。
class MulSender {
public:
  // 返回全局唯一的组播发送端。
  static MulSender &GetInstance();

  // 禁止拷贝。
  MulSender(const MulSender &) = delete;
  // 禁止赋值。
  MulSender &operator=(const MulSender &) = delete;

  // 保存组播地址和端口。工作线程等到这两项有效后才开始发送。
  void SetGroup(const std::string &group, unsigned short port);
  // 保存本机客户端 ID 和显示名。
  void SetClient(const std::string &client_id, const std::string &client_name);
  // 保存广播类型。
  void SetBroadcastType(const std::string &broadcast_type);
  // 保存服务器名。
  void SetServerName(const std::string &server_name);
  // 设置本机局域网端口。已经启动时立刻宣告一次。端口为 0 时仍会广播。
  void SetLanPort(unsigned short lan_port);
  // 指定发送使用的网卡 IPv4。空字符串表示使用全部网卡。应在启动前设置。
  void SetInterface(const std::string &ipv4);
  // 启动工作线程。已经启动时直接返回。
  void Start();
  // 停止工作线程并关闭套接字。
  void Shutdown();

private:
  // 构造时创建工作线程，线程内等待 group 和 port。
  MulSender();
  // 析构时停止发送。
  ~MulSender();

  // 工作线程入口。先等待 group 和 port，再打开套接字并进入 IO 循环。
  void Run();
  // 把一条报文放入发送队列。发送端未启动或报文过大时抛出异常。
  void Send(std::string payload);
  // 停止宣告线程和 IO 循环，关闭套接字并回收线程。
  void StopWorker();
  // 按当前网卡发出队列头部的报文。
  void StartWrite();
  // 处理一次发送完成。当前报文发完所有网卡后，继续发队列中的下一条。
  void OnSend(const boost::system::error_code &ec);
  // 周期调用 Announce，直到发送端停止。
  void AnnounceLoop();
  // 组装本机宣告报文并送入发送队列。客户端 ID 为空时不发送。
  void Announce();
  // 列出本机可用的局域网 IPv4 地址，用于按网卡发出组播。
  std::vector<boost::asio::ip::address_v4> ListLanIpv4() const;

  std::size_t max_datagram_bytes_ = 2048;
  int lan_hops_ = 1;
  std::string packet_header_ = "HP2P";
  std::int64_t announce_interval_ms_ = 30000;
  std::mutex identity_mu_;
  std::condition_variable ready_cv_;
  std::string group_;
  unsigned short port_ = 0;
  std::string client_id_;
  std::string display_name_;
  std::string broadcast_type_;
  std::string server_name_;
  unsigned short lan_port_ = 0;
  std::string iface_ipv4_;
  boost::asio::io_context ioc_;
  std::unique_ptr<boost::asio::executor_work_guard<boost::asio::io_context::executor_type>> work_;
  boost::asio::ip::udp::socket socket_;
  boost::asio::ip::udp::endpoint target_;
  std::vector<boost::asio::ip::address_v4> interfaces_;
  std::size_t send_iface_ = 0;
  std::deque<std::string> queue_;
  std::thread worker_;
  std::thread announce_thread_;

  std::atomic<bool> running_{false};
  std::atomic<bool> closing_{false};
  bool writing_ = false;
};

#endif
