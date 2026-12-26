#ifndef HYBRID_CLIENT_CORE_UDP_SERVER_H_
#define HYBRID_CLIENT_CORE_UDP_SERVER_H_

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

// 本机统一 UDP 端口。同时接收 LAN、IPv4、IPv6，以及转发过来的打洞报文。
class UdpServer {
public:
  static UdpServer &GetInstance();

  UdpServer(const UdpServer &) = delete;
  UdpServer &operator=(const UdpServer &) = delete;

  // 在 10000 到 20000 之间随机绑定端口。被占用时继续随机。已经启动时直接返回。
  void Start();
  void Stop();
  unsigned short Port() const;

  void SendTo(const std::string &ip, unsigned short port, const std::string &bytes);
  void SetHandler(std::function<void(const std::string &ip, unsigned short port,
                                     const std::string &bytes)>
                      handler);
  void Dispatch(const std::string &ip, unsigned short port, const std::string &bytes);

private:
  UdpServer() = default;
  ~UdpServer();

  void RecvLoop();

  int fd_ = -1;
  unsigned short port_ = 0;
  std::thread worker_;
  std::mutex send_mu_;
  std::mutex handler_mu_;
  std::function<void(const std::string &, unsigned short, const std::string &)>
      handler_;
  bool running_ = false;
  bool closing_ = false;
};

#endif
