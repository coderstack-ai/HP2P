#ifndef HYBRID_CLIENT_CORE_MUL_H_
#define HYBRID_CLIENT_CORE_MUL_H_

#include <string>
#include <vector>

// 局域网里发现到的一个用户。
struct MulUser {
  std::string client_id;
  std::string display_name;
  std::string lan_ipv4;
  unsigned short lan_port = 0;
};

// 启动局域网 IPv4 组播的发送和接收。
class Mul {
public:
  // 返回全局唯一的组播入口。
  static Mul &GetInstance();

  // 禁止拷贝。
  Mul(const Mul &) = delete;
  // 禁止赋值。
  Mul &operator=(const Mul &) = delete;

  // 启动组播接收和发送。已经启动时直接返回。
  void SetClient(const std::string &client_id, const std::string &client_name);
  void SetBroadcastType(const std::string &broadcast_type);
  void SetServerName(const std::string &server_name);

  // 设置本机局域网端口，并立刻向外宣告。端口应在 UDP 监听启动后再写入。
  void SetLanPort(unsigned short lan_port);
  // 返回当前仍未超时的局域网用户。
  std::vector<MulUser> GetUsers();

private:
  // 构造单例。
  Mul();
  // 析构单例。
  ~Mul() = default;

  std::string group_ = "239.255.0.1";
  unsigned short port_ = 9112;
  std::string client_id_;
  std::string client_name_;
  std::string broadcast_type_;
  std::string server_name_;
};

#endif
