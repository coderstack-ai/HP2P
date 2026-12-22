#ifndef HYBRID_CLIENT_CORE_MUL_H_
#define HYBRID_CLIENT_CORE_MUL_H_

#include <string>
#include <vector>

struct MulUser {
  std::string client_id;
  std::string display_name;
  std::string lan_ipv4;
  unsigned short lan_port = 0;
};

// 启动局域网 IPv4 组播的发送和接收。
class Mul {
public:
  static Mul& GetInstance();

  Mul(const Mul&) = delete;
  Mul& operator=(const Mul&) = delete;

  // 已经启动时直接返回。
  void Start(const std::string& client_id, const std::string& display_name,
             const std::string& broadcast_type, const std::string& server_name);
  void SetLanPort(unsigned short lan_port);
  std::vector<MulUser> GetUsers();

private:
  Mul() = default;
  ~Mul() = default;

  std::string group_ = "239.255.0.1";
  unsigned short port_ = 9112;
  std::string client_id_;
  std::string display_name_;
  std::string broadcast_type_;
  std::string server_name_;
};

#endif
