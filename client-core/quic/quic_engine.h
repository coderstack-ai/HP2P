#ifndef HYBRID_CLIENT_CORE_QUIC_ENGINE_H_
#define HYBRID_CLIENT_CORE_QUIC_ENGINE_H_

#include <cstdint>
#include <functional>
#include <string>

// 用 QUIC 传输业务消息、文件和实时音视频。局域网和 IPv6 各自监听 UDP。
// 打洞成功后，打洞用的 UDP 映射也走 QUIC。
class QuicEngine {
public:
  static QuicEngine &GetInstance();

  QuicEngine(const QuicEngine &) = delete;
  QuicEngine &operator=(const QuicEngine &) = delete;

  void Start(const std::string &client_id, const std::string &ipv6_address);
  void Stop();

  unsigned short LanPort() const;
  unsigned short Ipv6Port() const;

  void SetMessageHandler(std::function<void(const std::string &payload)> handler);
  void SetMediaHandler(std::function<void(const std::string &account_id,
                                          const std::string &kind,
                                          const std::string &name,
                                          const std::string &bytes)>
                           handler);
  void SetStreamHandler(
      std::function<void(const std::string &account_id, int kind,
                         const std::uint8_t *data, std::uint32_t size)>
          handler);

  bool HasConnection(const std::string &account_id);
  std::string Via(const std::string &account_id);

  bool Connect(const std::string &account_id, const std::string &host,
               unsigned short port, bool ipv6, const std::string &via);
  bool ConnectPunched(const std::string &account_id, const std::string &ip,
                      unsigned short port);
  void OnPunchedDatagram(const std::string &ip, unsigned short port,
                         const std::string &bytes);

  bool SendAppMessage(const std::string &account_id, const std::string &payload);
  bool SendMedia(const std::string &account_id, const std::string &kind,
                 const std::string &name, const std::string &bytes);
  bool SendRealtime(const std::string &account_id, int kind,
                    const std::uint8_t *data, std::uint32_t size);

private:
  QuicEngine();
  ~QuicEngine();

  struct Impl;
  Impl *impl_;
};

#endif
