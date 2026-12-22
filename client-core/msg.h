#ifndef HYBRID_CLIENT_CORE_MSG_H_
#define HYBRID_CLIENT_CORE_MSG_H_

#include "wss_client.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

class QuicConn;

// 管理消息发送。每个远程用户一条 QUIC 连接，按用户 ID 区分。
// 优先走已建立的 QUIC，然后局域网、IPv6、UDP 打洞。
class Msg {
public:
  static Msg &GetInstance();

  Msg(const Msg &) = delete;
  Msg &operator=(const Msg &) = delete;

  void Start(const std::string &client_id);
  void SetBusinessHandler(std::function<void(const std::string &payload)> handler);
  void SetMediaHandler(std::function<void(const std::string &account_id,
                                          const std::string &kind,
                                          const std::string &name,
                                          const std::string &bytes)>
                           handler);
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
  bool EnsureQuic(const std::string &account_id, std::string *via);
  bool ConnectQuic(const std::string &account_id, const std::string &ip,
                   unsigned short port, bool ipv6, const std::string &via,
                   bool punch);
  bool FindLan(const std::string &account_id, std::string *ipv4,
               unsigned short *port);
  void OnPeerInfo(const PeerInfo &info);
  void Punch(const PeerInfo &info);
  bool PunchAndWait(const PeerInfo &info);
  void OnQuicAccepted(std::shared_ptr<QuicConn> conn);
  void PumpQuic();
  void Deliver(const std::string &payload);
  bool IsClientId(const std::string &id) const;

  std::string client_id_;
  unsigned short lan_port_ = 0;

  std::mutex mu_;
  std::mutex connect_mu_;
  std::map<std::string, std::shared_ptr<QuicConn>> quic_conns_;
  std::vector<std::shared_ptr<QuicConn>> pending_quic_;
  std::map<std::string, bool> udp_peers_;
  std::function<void(const std::string &)> business_handler_;
  bool running_ = false;
};

#endif
