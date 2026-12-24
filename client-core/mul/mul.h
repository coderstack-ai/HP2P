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

// 本机一块可用网卡及其 IPv4 地址。
struct MulAdapter {
  std::string name;
  std::string ipv4;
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
  void Start();
  // 停止组播接收和发送。
  void Shutdown();
  // 保存本机客户端 ID 和显示名。
  void SetClient(const std::string &client_id, const std::string &client_name);
  void SetBroadcastType(const std::string &broadcast_type);
  void SetServerName(const std::string &server_name);

  // 设置本机局域网端口，并立刻向外宣告。端口为 0 时仍会广播。
  void SetLanPort(unsigned short lan_port);
  // 列出本机已启用、带 IPv4 的网卡。
  std::vector<MulAdapter> ListAdapters() const;
  // 指定组播使用的网卡 IPv4。空字符串表示使用全部网卡。设置后会重新加入组播并广播。
  void SetInterface(const std::string &ipv4);
  // 返回当前指定的网卡 IPv4。未指定时为空。
  std::string GetInterface() const;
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
  std::string iface_ipv4_;
};

#endif
