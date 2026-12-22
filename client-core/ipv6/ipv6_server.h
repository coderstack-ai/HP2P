#ifndef HYBRID_CLIENT_CORE_IPV6_SERVER_H_
#define HYBRID_CLIENT_CORE_IPV6_SERVER_H_

#include <string>

// 查找本机可用的 IPv6 地址。QUIC 监听由 QuicEngine 负责。
class Ipv6Server {
public:
  static Ipv6Server &GetInstance();

  Ipv6Server(const Ipv6Server &) = delete;
  Ipv6Server &operator=(const Ipv6Server &) = delete;

  void Start();
  std::string Address() const;

private:
  Ipv6Server() = default;
  ~Ipv6Server() = default;

  std::string address_;
};

#endif
