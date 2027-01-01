#ifndef HYBRID_CLIENT_CORE_MSG_H_
#define HYBRID_CLIENT_CORE_MSG_H_

#include "wss_client.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

class QuicConn;

// 管理消息发送。每个远程用户一条 QUIC 连接，按用户 ID 区分。
// 优先走已建立的 QUIC，然后局域网、IPv6、UDP 打洞；UDP 打洞失败后再尝试 TCP 打洞。
// 打洞只负责打通通道，文本、图片、视频、文件和实时流都走 QUIC。
class Msg {
public:
  static Msg &GetInstance();

  Msg(const Msg &) = delete;
  Msg &operator=(const Msg &) = delete;

  // 保存本机客户端 ID。已经 Start 时立刻启动 QUIC。
  void SetClientId(const std::string &client_id);
  // 启动本机 UDP。客户端 ID 已设置时同时启动 QUIC。已经启动时直接返回。
  void Start();
  // 停止 QUIC 和本机 UDP，并清掉当前连接。之后可以再次 Start。
  void Shutdown();
  // 设置业务消息接收回调。payload 原样交给调用方。handler 可以为空。
  void SetBusinessHandler(std::function<void(const std::string &payload)> handler);
  // 设置媒体接收回调。kind 为 image、video、audio 或 file。handler 可以为空。
  void SetMediaHandler(std::function<void(const std::string &account_id,
                                          const std::string &kind,
                                          const std::string &name,
                                          const std::string &bytes)>
                           handler);
  void SetMediaProgressHandler(
      std::function<void(const std::string &account_id, const std::string &kind,
                         const std::string &name, std::uint32_t received,
                         std::uint32_t total)>
          handler);
  void SetMediaSendProgressHandler(
      std::function<void(const std::string &account_id, const std::string &kind,
                         const std::string &name, std::uint32_t sent,
                         std::uint32_t total)>
          handler);
  // 设置实时流接收回调。kind 为 1 音频、2 视频。handler 可以为空。
  void SetStreamHandler(
      std::function<void(const std::string &account_id, int kind,
                         const std::uint8_t *data, std::uint32_t size)>
          handler);
  // 通过 QUIC 发送文本或业务消息。
  std::string Send(const std::string &account_id, std::string payload);
  std::string SendMedia(const std::string &account_id, const std::string &kind,
                        const std::string &name, const std::string &bytes);
  bool SendRealtime(const std::string &account_id, int kind,
                    const std::uint8_t *data, std::uint32_t size);
  unsigned short LanPort() const;
  void OnUdpPacket(const std::string &ip, unsigned short port,
                   const std::string &bytes);

private:
  Msg() = default;
  ~Msg() = default;

  std::shared_ptr<QuicConn> FindQuic(const std::string &account_id);
  std::shared_ptr<QuicConn> FindPunchConn(const std::string &ip,
                                          unsigned short port);
  void OnWanPacket(const std::string &ip, unsigned short port,
                   const std::string &bytes);
  void OnWanTcpPacket(const std::string &ip, unsigned short port,
                      const std::string &bytes);
  void OnTcpPacket(const std::string &ip, unsigned short port,
                   const std::string &bytes);
  bool EnsureQuic(const std::string &account_id, std::string *via,
                  std::string *error);
  bool ConnectQuic(const std::string &account_id, const std::string &ip,
                   unsigned short port, bool ipv6, const std::string &via,
                   bool punch);
  bool FindLan(const std::string &account_id, std::string *ipv4,
               unsigned short *port);
  void Punch(const PeerInfo &info);
  void PunchBack(const PeerInfo &info);
  bool PunchAndWait(const PeerInfo &info);
  void PunchTcp(const PeerInfo &info);
  void PunchTcpBack(const PeerInfo &info);
  bool PunchTcpAndWait(const PeerInfo &info);
  bool FindTcp(const std::string &account_id, std::string *ip,
               unsigned short *port);
  void DropQuic(const std::string &account_id);
  void OnQuicAccepted(std::shared_ptr<QuicConn> conn);
  void PumpQuic();
  void Deliver(const std::string &payload);
  bool IsClientId(const std::string &id) const;
  // 客户端 ID 已就绪时启动 QUIC，并写入局域网端口。
  void StartQuic();

  std::string client_id_;
  unsigned short lan_port_ = 0;

  std::mutex mu_;
  std::mutex connect_mu_;
  std::map<std::string, std::shared_ptr<QuicConn>> quic_conns_;
  std::vector<std::shared_ptr<QuicConn>> pending_quic_;
  std::map<std::string, bool> udp_peers_;
  std::map<std::string, bool> tcp_peers_;
  std::map<std::string, std::pair<std::string, unsigned short>> tcp_addrs_;
  std::function<void(const std::string &)> business_handler_;
  bool started_ = false;
  bool running_ = false;
};

#endif
