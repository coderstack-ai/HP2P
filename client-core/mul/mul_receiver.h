#ifndef HYBRID_CLIENT_CORE_MUL_RECEIVER_H_
#define HYBRID_CLIENT_CORE_MUL_RECEIVER_H_

#include <boost/asio/executor_work_guard.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/address_v4.hpp>
#include <boost/asio/ip/udp.hpp>
#include <boost/asio/steady_timer.hpp>

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// 接收端保存的局域网用户，含最近一次看到的时间。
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
  // 返回全局唯一的组播接收端。

  static MulReceiver &GetInstance();

  // 禁止拷贝。
  MulReceiver(const MulReceiver &) = delete;
  // 禁止赋值。
  MulReceiver &operator=(const MulReceiver &) = delete;

  // 保存组播地址和端口。工作线程等到这两项有效后才开始接收。
  void SetGroup(const std::string &group, unsigned short port);
  // 保存本机客户端 ID。
  void SetClient(const std::string &client_id);
  // 保存广播类型。
  void SetBroadcastType(const std::string &broadcast_type);
  // 保存服务器名。
  void SetServerName(const std::string &server_name);
  // 指定接收加入组播的网卡 IPv4。空字符串表示加入全部网卡。应在启动前设置。
  void SetInterface(const std::string &ipv4);
  // 清空已发现的局域网用户。
  void ClearUsers();

  // 清掉超时用户后，返回当前局域网用户列表。
  std::vector<MulClient> GetUsers();
  // 启动工作线程。已经启动时直接返回。
  void Start();
  // 停止工作线程并关闭套接字。
  void Shutdown();

private:
  // 构造时创建工作线程，线程内等待 group 和 port。
  MulReceiver();
  // 析构时停止接收。
  ~MulReceiver();

  // 工作线程入口。先等待 group 和 port，再绑定套接字并进入 IO 循环。
  void Run();
  // 停止 IO 循环、取消重试定时器、关闭套接字并回收线程。
  void StopWorker();
  // 投递下一次异步接收。
  void DoReceive();
  // 处理一次接收结果。成功则解析报文，失败则延后重试。
  void OnReceive(const boost::system::error_code &ec, std::size_t bytes);
  // 接收出错后等待一小段时间再重新接收，避免忙等。
  void RetryReceive();
  // 解析一条组播报文。只收下同类型、同服务器的其他用户。局域网端口可以缺省或为 0。
  void HandlePayload(const std::string &payload, const std::string &ipv4);
  // 删除超过存活时间仍未再出现的用户。
  void ExpireUsers(std::int64_t now_ms);
  // 返回单调时钟的当前毫秒时间。
  std::int64_t NowMs() const;
  // 判断字符串是否为 6 到 12 位数字客户端 ID。
  bool IsClientId(const std::string &id) const;
  // 判断两个 IPv4 是否落在同一个 /24 网段。
  bool SameSubnet24(const std::string &left, const std::string &right) const;
  // 判断该 IPv4 是否与本机某个局域网地址同网段。
  bool SharesLocalSubnet(const std::string &ipv4) const;
  // 列出本机可用的局域网 IPv4 地址，用于按网卡加入组播。
  std::vector<boost::asio::ip::address_v4> ListLanIpv4() const;

  std::string packet_header_ = "HP2P";
  std::int64_t lan_expire_ms_ = 90000;
  std::string group_;
  unsigned short port_ = 0;
  std::string client_id_;
  std::string broadcast_type_;
  std::string server_name_;
  std::string iface_ipv4_;
  std::condition_variable ready_cv_;

  boost::asio::io_context ioc_;
  std::unique_ptr<boost::asio::executor_work_guard<boost::asio::io_context::executor_type>> work_;
  boost::asio::ip::udp::socket socket_;
  boost::asio::ip::udp::endpoint remote_;
  boost::asio::steady_timer retry_timer_;
  std::array<char, 2048> buffer_{};
  std::thread worker_;

  std::mutex mu_;
  std::map<std::string, MulClient> users_;

  std::atomic<bool> running_{false};
  std::atomic<bool> closing_{false};
};

#endif
