#ifndef HYBRID_CLIENT_CORE_QUIC_H_
#define HYBRID_CLIENT_CORE_QUIC_H_

#include <openssl/ssl.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

class QuicUdpClient;

// 和一个远程用户之间的 QUIC 连接。创建时传入对端 IPv4 或 IPv6 地址和端口，内部自己建 UDP client。
class QuicConn {
public:
  explicit QuicConn(std::string local_id);
  ~QuicConn();

  QuicConn(const QuicConn &) = delete;
  QuicConn &operator=(const QuicConn &) = delete;

  bool Connect(const std::string &account_id, const std::string &ip,
               unsigned short port, bool ipv6, const std::string &via);
  bool ConnectPunched(const std::string &account_id, const std::string &ip,
                      unsigned short port, const std::string &via);
  void AttachAccepted(SSL *ssl, const std::string &ip, unsigned short port,
                      const std::string &via);

  bool Ready() const;
  bool Closed() const;
  const std::string &AccountId() const;
  const std::string &Via() const;
  const std::string &PeerIp() const;
  unsigned short PeerPort() const;
  bool UsesPunch() const;
  bool MatchesPeer(const std::string &ip, unsigned short port) const;

  void OnDatagram(const std::string &ip, unsigned short port,
                  const std::string &bytes);
  void Pump();

  bool SendAppMessage(const std::string &payload);
  bool SendMedia(const std::string &kind, const std::string &name,
                 const std::string &bytes);
  bool SendRealtime(int kind, const std::uint8_t *data, std::uint32_t size);
  void Close();

private:
  struct Stream {
    SSL *ssl = nullptr;
    std::string incoming;
    std::string outgoing;
    std::size_t written = 0;
    std::uint64_t flushed_bytes = 0;
    bool header_done = false;
    std::string kind;
    bool media_started = false;
    std::string media_kind;
    std::string media_name;
    std::uint32_t media_total = 0;
    std::uint32_t media_reported = 0xffffffffu;
    std::size_t media_payload_at = 0;
    bool concluded = false;
  };

  bool StartClient(const std::string &account_id, const std::string &ip,
                   unsigned short port, const std::string &via, bool ipv6);
  bool WaitReady();
  struct SendProgress {
    std::string account_id;
    std::string kind;
    std::string name;
    std::uint32_t sent = 0;
    std::uint32_t total = 0;
  };

  void Drive();
  void DriveStream(Stream &stream, bool control);
  bool WriteAll(Stream &stream, std::size_t max_bytes = 0);
  void NoteSendProgress(Stream &media);
  void HandleControl(const std::string &payload);
  void HandleMedia(Stream &stream);
  void HandleRealtime(Stream &stream, int kind);
  void Identify(const std::string &account_id);

  std::string local_id_;
  std::string account_id_;
  std::string via_;
  std::string peer_ip_;
  unsigned short peer_port_ = 0;
  SSL *ssl_ = nullptr;
  BIO *bio_ = nullptr;
  std::unique_ptr<QuicUdpClient> udp_;
  bool handshake_done_ = false;
  bool identified_ = false;
  bool outbound_ = false;
  bool closed_ = false;
  Stream control_;
  Stream audio_;
  Stream video_;
  std::vector<Stream> media_out_;
  std::vector<Stream> incoming_;
  std::vector<SendProgress> pending_send_progress_;
  mutable std::mutex mu_;
};

// 本机一份 QUIC 监听和公共上下文。每个远程用户的连接由 Msg 按用户 ID 管理。
class QuicEngine {
public:
  static QuicEngine &GetInstance();

  QuicEngine(const QuicEngine &) = delete;
  QuicEngine &operator=(const QuicEngine &) = delete;

  void Start(const std::string &client_id);
  void Stop();

  unsigned short Port() const;
  unsigned short LanPort() const;
  unsigned short Ipv6Port() const;
  SSL_CTX *ClientCtx() const;
  const std::string &ClientId() const;

  void SetMessageHandler(std::function<void(const std::string &payload)> handler);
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
  void SetStreamHandler(
      std::function<void(const std::string &account_id, int kind,
                         const std::uint8_t *data, std::uint32_t size)>
          handler);
  void SetAcceptHandler(
      std::function<void(std::shared_ptr<QuicConn> conn)> handler);
  void SetPumpHandler(std::function<void()> handler);

  void DeliverMessage(const std::string &payload);
  void DeliverMedia(const std::string &account_id, const std::string &kind,
                    const std::string &name, const std::string &bytes);
  void DeliverMediaProgress(const std::string &account_id, const std::string &kind,
                            const std::string &name, std::uint32_t received,
                            std::uint32_t total);
  void DeliverMediaSendProgress(const std::string &account_id,
                                const std::string &kind, const std::string &name,
                                std::uint32_t sent, std::uint32_t total);
  void DeliverStream(const std::string &account_id, int kind,
                     const std::uint8_t *data, std::uint32_t size);

  void OnDatagram(const std::string &ip, unsigned short port,
                  const std::string &bytes);
  void OnWanDatagram(const std::string &ip, unsigned short port,
                     const std::string &bytes);
  void OnWanTcpDatagram(const std::string &ip, unsigned short port,
                        const std::string &bytes);

private:
  QuicEngine();
  ~QuicEngine();

  struct Impl;
  Impl *impl_;
};

#endif
