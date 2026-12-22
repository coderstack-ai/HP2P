#include "quic_engine.h"

#include "logger.h"
#include "udp_client.h"

#include <openssl/bio.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/quic.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/udp.hpp>
#include <boost/asio/ip/v6_only.hpp>

#ifdef SendMessage
#undef SendMessage
#endif

#include <algorithm>
#include <chrono>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#endif

namespace {

constexpr auto kConnectTimeout = std::chrono::seconds(3);
constexpr std::size_t kMaxMediaBytes = 64 * 1024 * 1024;
constexpr unsigned char kAlpn[] = {7, 'h', 'p', '2', 'p', '/', '1'};

void WriteBe32(char *data, std::uint32_t value) {
  data[0] = static_cast<char>((value >> 24) & 0xff);
  data[1] = static_cast<char>((value >> 16) & 0xff);
  data[2] = static_cast<char>((value >> 8) & 0xff);
  data[3] = static_cast<char>(value & 0xff);
}

std::uint32_t ReadBe32(const char *data) {
  return (static_cast<std::uint32_t>(static_cast<unsigned char>(data[0])) << 24) |
         (static_cast<std::uint32_t>(static_cast<unsigned char>(data[1])) << 16) |
         (static_cast<std::uint32_t>(static_cast<unsigned char>(data[2])) << 8) |
         static_cast<std::uint32_t>(static_cast<unsigned char>(data[3]));
}

std::string Frame(const std::string &payload) {
  std::string frame(4 + payload.size(), '\0');
  WriteBe32(frame.data(), static_cast<std::uint32_t>(payload.size()));
  if (!payload.empty()) {
    std::memcpy(frame.data() + 4, payload.data(), payload.size());
  }
  return frame;
}

BIO_ADDR *MakeBioAddr(const std::string &ip, unsigned short port) {
  boost::system::error_code ec;
  const auto address = boost::asio::ip::make_address(ip, ec);
  if (ec) {
    return nullptr;
  }
  BIO_ADDR *addr = BIO_ADDR_new();
  if (addr == nullptr) {
    return nullptr;
  }
  if (address.is_v4()) {
    const auto bytes = address.to_v4().to_bytes();
    if (!BIO_ADDR_rawmake(addr, AF_INET, bytes.data(), bytes.size(),
                          htons(port))) {
      BIO_ADDR_free(addr);
      return nullptr;
    }
  } else {
    const auto v6 = address.to_v6();
    const auto bytes = v6.to_bytes();
    if (!BIO_ADDR_rawmake(addr, AF_INET6, bytes.data(), bytes.size(),
                          htons(port))) {
      BIO_ADDR_free(addr);
      return nullptr;
    }
  }
  return addr;
}

int SelectAlpn(SSL *, const unsigned char **out, unsigned char *out_len,
               const unsigned char *in, unsigned int in_len, void *) {
  if (SSL_select_next_proto(const_cast<unsigned char **>(out), out_len, kAlpn,
                            sizeof(kAlpn), in, in_len) != OPENSSL_NPN_NEGOTIATED) {
    return SSL_TLSEXT_ERR_ALERT_FATAL;
  }
  return SSL_TLSEXT_ERR_OK;
}

bool MakeCert(SSL_CTX *ctx) {
  EVP_PKEY *pkey = EVP_EC_gen("P-256");
  if (pkey == nullptr) {
    return false;
  }
  X509 *cert = X509_new();
  if (cert == nullptr) {
    EVP_PKEY_free(pkey);
    return false;
  }
  ASN1_INTEGER_set(X509_get_serialNumber(cert), 1);
  X509_gmtime_adj(X509_get_notBefore(cert), 0);
  X509_gmtime_adj(X509_get_notAfter(cert), 60 * 60 * 24 * 3650);
  X509_set_pubkey(cert, pkey);
  X509_NAME *name = X509_get_subject_name(cert);
  X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC,
                             reinterpret_cast<const unsigned char *>("hp2p"), -1,
                             -1, 0);
  X509_set_issuer_name(cert, name);
  const bool signed_ok = X509_sign(cert, pkey, EVP_sha256()) > 0;
  const bool used =
      signed_ok && SSL_CTX_use_certificate(ctx, cert) > 0 &&
      SSL_CTX_use_PrivateKey(ctx, pkey) > 0 && SSL_CTX_check_private_key(ctx) == 1;
  X509_free(cert);
  EVP_PKEY_free(pkey);
  return used;
}

int BindUdp(bool ipv6, const std::string &address, unsigned short *port) {
  boost::asio::io_context ioc;
  boost::asio::ip::udp::socket socket(ioc);
  boost::system::error_code ec;
  socket.open(ipv6 ? boost::asio::ip::udp::v6() : boost::asio::ip::udp::v4(), ec);
  if (ec) {
    return -1;
  }
  socket.set_option(boost::asio::socket_base::reuse_address(true), ec);
  if (ipv6) {
    socket.set_option(boost::asio::ip::v6_only(true), ec);
    const auto addr = address.empty()
                          ? boost::asio::ip::udp::endpoint(boost::asio::ip::udp::v6(), 0)
                          : boost::asio::ip::udp::endpoint(
                                boost::asio::ip::make_address(address, ec), 0);
    if (ec) {
      return -1;
    }
    socket.bind(addr, ec);
  } else {
    socket.bind(boost::asio::ip::udp::endpoint(boost::asio::ip::udp::v4(), 0), ec);
  }
  if (ec) {
    return -1;
  }
  socket.non_blocking(true, ec);
  const auto local = socket.local_endpoint(ec);
  if (ec) {
    return -1;
  }
  *port = local.port();
  const int fd = static_cast<int>(socket.native_handle());
  socket.release();
  return fd;
}

void CloseFd(int fd) {
  if (fd < 0) {
    return;
  }
#ifdef _WIN32
  closesocket(fd);
#else
  close(fd);
#endif
}

struct PunchPacket {
  std::string ip;
  unsigned short port = 0;
  std::string bytes;
};

struct PunchBio {
  std::mutex mu;
  std::deque<PunchPacket> inbox;
  std::string peer_ip;
  unsigned short peer_port = 0;
  bool connected = false;
};

int PunchWrite(BIO *bio, const char *data, int len) {
  auto *state = static_cast<PunchBio *>(BIO_get_data(bio));
  if (state == nullptr || data == nullptr || len <= 0) {
    return -1;
  }
  std::string ip;
  unsigned short port = 0;
  {
    std::lock_guard<std::mutex> lock(state->mu);
    ip = state->peer_ip;
    port = state->peer_port;
  }
  if (ip.empty() || port == 0) {
    return -1;
  }
  UdpClient::GetInstance().SendTo(ip, port, std::string(data, len));
  return len;
}

int PunchRead(BIO *bio, char *data, int len) {
  auto *state = static_cast<PunchBio *>(BIO_get_data(bio));
  if (state == nullptr || data == nullptr || len <= 0) {
    return -1;
  }
  PunchPacket packet;
  {
    std::lock_guard<std::mutex> lock(state->mu);
    if (state->inbox.empty()) {
      BIO_set_retry_read(bio);
      return -1;
    }
    packet = std::move(state->inbox.front());
    state->inbox.pop_front();
    if (!state->connected) {
      state->peer_ip = packet.ip;
      state->peer_port = packet.port;
    }
  }
  const int copy = std::min(len, static_cast<int>(packet.bytes.size()));
  std::memcpy(data, packet.bytes.data(), static_cast<std::size_t>(copy));
  return copy;
}

long PunchCtrl(BIO *bio, int cmd, long larg, void *param) {
  auto *state = static_cast<PunchBio *>(BIO_get_data(bio));
  if (state == nullptr) {
    return 0;
  }
  switch (cmd) {
  case BIO_CTRL_DGRAM_SET_PEER:
  case BIO_CTRL_DGRAM_CONNECT:
  case BIO_CTRL_DGRAM_SET_CONNECTED: {
    auto *addr = static_cast<BIO_ADDR *>(param);
    if (addr == nullptr) {
      std::lock_guard<std::mutex> lock(state->mu);
      state->connected = false;
      return 1;
    }
    char ip[64] = {};
    const int family = BIO_ADDR_family(addr);
    if (family == AF_INET) {
      in_addr raw{};
      std::size_t raw_len = sizeof(raw);
      BIO_ADDR_rawaddress(addr, &raw, &raw_len);
      inet_ntop(AF_INET, &raw, ip, sizeof(ip));
    } else if (family == AF_INET6) {
      in6_addr raw{};
      std::size_t raw_len = sizeof(raw);
      BIO_ADDR_rawaddress(addr, &raw, &raw_len);
      inet_ntop(AF_INET6, &raw, ip, sizeof(ip));
    }
    std::lock_guard<std::mutex> lock(state->mu);
    state->peer_ip = ip;
    state->peer_port = ntohs(BIO_ADDR_rawport(addr));
    state->connected = cmd != BIO_CTRL_DGRAM_SET_PEER || state->connected;
    if (cmd == BIO_CTRL_DGRAM_SET_CONNECTED) {
      state->connected = param != nullptr;
    }
    return 1;
  }
  case BIO_CTRL_DGRAM_GET_PEER: {
    auto *addr = static_cast<BIO_ADDR *>(param);
    if (addr == nullptr) {
      return 0;
    }
    std::lock_guard<std::mutex> lock(state->mu);
    BIO_ADDR *made = MakeBioAddr(state->peer_ip, state->peer_port);
    if (made == nullptr) {
      return 0;
    }
    const int copied = BIO_ADDR_copy(addr, made);
    BIO_ADDR_free(made);
    return copied;
  }
  case BIO_CTRL_DGRAM_GET_MTU:
  case BIO_CTRL_DGRAM_QUERY_MTU:
    return 1200;
  case BIO_CTRL_DGRAM_SET_MTU:
    return larg;
  case BIO_CTRL_DGRAM_GET_FALLBACK_MTU:
    return 1200;
  case BIO_CTRL_DGRAM_GET_MTU_OVERHEAD:
    return 48;
  case BIO_CTRL_FLUSH:
  case BIO_CTRL_DGRAM_SET_NEXT_TIMEOUT:
  case BIO_CTRL_DGRAM_SET_RECV_TIMEOUT:
  case BIO_CTRL_DGRAM_SET_SEND_TIMEOUT:
  case BIO_CTRL_DGRAM_MTU_DISCOVER:
  case BIO_CTRL_DGRAM_SET_DONT_FRAG:
    return 1;
  case BIO_CTRL_WPENDING:
  case BIO_CTRL_PENDING:
    return 0;
  case BIO_CTRL_EOF: {
    std::lock_guard<std::mutex> lock(state->mu);
    return state->inbox.empty() ? 1 : 0;
  }
  default:
    return 0;
  }
}

int PunchNew(BIO *bio) {
  BIO_set_data(bio, new PunchBio());
  BIO_set_init(bio, 1);
  BIO_set_shutdown(bio, 0);
  return 1;
}

int PunchFree(BIO *bio) {
  if (bio == nullptr) {
    return 0;
  }
  delete static_cast<PunchBio *>(BIO_get_data(bio));
  BIO_set_data(bio, nullptr);
  BIO_set_init(bio, 0);
  return 1;
}

BIO_METHOD *PunchMethod() {
  static BIO_METHOD *method = [] {
    BIO_METHOD *created =
        BIO_meth_new(BIO_get_new_index() | BIO_TYPE_SOURCE_SINK, "hp2p-punch");
    BIO_meth_set_write(created, PunchWrite);
    BIO_meth_set_read(created, PunchRead);
    BIO_meth_set_ctrl(created, PunchCtrl);
    BIO_meth_set_create(created, PunchNew);
    BIO_meth_set_destroy(created, PunchFree);
    return created;
  }();
  return method;
}

BIO *NewPunchBio() { return BIO_new(PunchMethod()); }

void PushPunch(BIO *bio, const std::string &ip, unsigned short port,
               const std::string &bytes) {
  auto *state = static_cast<PunchBio *>(BIO_get_data(bio));
  if (state == nullptr) {
    return;
  }
  std::lock_guard<std::mutex> lock(state->mu);
  state->inbox.push_back(PunchPacket{ip, port, bytes});
}

} // namespace

struct QuicEngine::Impl {
  struct Stream {
    SSL *ssl = nullptr;
    std::string incoming;
    std::string outgoing;
    std::size_t written = 0;
    bool header_done = false;
    std::string kind;
  };

  struct Conn {
    SSL *ssl = nullptr;
    BIO *punch_bio = nullptr;
    std::string account_id;
    std::string via;
    std::string peer_ip;
    unsigned short peer_port = 0;
    bool handshake_done = false;
    bool identified = false;
    Stream control;
    Stream audio;
    Stream video;
    std::vector<Stream> media_out;
    std::vector<Stream> incoming;
  };

  std::string client_id;
  SSL_CTX *client_ctx = nullptr;
  SSL_CTX *server_ctx = nullptr;
  SSL *lan_listener = nullptr;
  SSL *ipv6_listener = nullptr;
  SSL *punch_listener = nullptr;
  BIO *punch_bio = nullptr;
  int lan_fd = -1;
  int ipv6_fd = -1;
  unsigned short lan_port = 0;
  unsigned short ipv6_port = 0;

  std::mutex mu;
  std::map<std::string, Conn> conns;
  std::vector<Conn> pending;
  std::function<void(const std::string &)> message_handler;
  std::function<void(const std::string &, const std::string &, const std::string &,
                     const std::string &)>
      media_handler;
  std::function<void(const std::string &, int, const std::uint8_t *, std::uint32_t)>
      stream_handler;

  std::thread worker;
  bool running = false;
  bool closing = false;

  void Pump();
  void AcceptListener(SSL *listener, const std::string &via);
  void DriveConn(Conn &conn);
  void DriveStream(Conn &conn, Stream &stream, bool control);
  bool WriteAll(Stream &stream);
  void HandleControl(Conn &conn, const std::string &payload);
  void HandleMedia(Conn &conn, Stream &stream);
  void HandleRealtime(Conn &conn, Stream &stream, int kind);
  void Identify(Conn &conn, const std::string &account_id);
  Conn *Find(const std::string &account_id);
};

QuicEngine &QuicEngine::GetInstance() {
  static QuicEngine instance;
  return instance;
}

QuicEngine::QuicEngine() : impl_(new Impl()) {}

QuicEngine::~QuicEngine() {
  Stop();
  delete impl_;
}

void QuicEngine::Start(const std::string &client_id,
                       const std::string &ipv6_address) {
  if (impl_->running) {
    return;
  }
  impl_->client_id = client_id;
  impl_->closing = false;

  impl_->client_ctx = SSL_CTX_new(OSSL_QUIC_client_method());
  impl_->server_ctx = SSL_CTX_new(OSSL_QUIC_server_method());
  if (impl_->client_ctx == nullptr || impl_->server_ctx == nullptr ||
      !MakeCert(impl_->server_ctx)) {
    throw std::runtime_error("quic context failed");
  }
  SSL_CTX_set_verify(impl_->client_ctx, SSL_VERIFY_NONE, nullptr);
  SSL_CTX_set_alpn_select_cb(impl_->server_ctx, SelectAlpn, nullptr);
  SSL_CTX_set_default_verify_paths(impl_->client_ctx);

  impl_->lan_fd = BindUdp(false, {}, &impl_->lan_port);
  if (impl_->lan_fd < 0) {
    throw std::runtime_error("quic lan bind failed");
  }
  impl_->lan_listener = SSL_new_listener(impl_->server_ctx, 0);
  BIO *lan_bio = BIO_new_dgram(impl_->lan_fd, BIO_NOCLOSE);
  if (impl_->lan_listener == nullptr || lan_bio == nullptr) {
    throw std::runtime_error("quic lan listen failed");
  }
  SSL_set_bio(impl_->lan_listener, lan_bio, lan_bio);
  if (!SSL_listen(impl_->lan_listener) ||
      !SSL_set_blocking_mode(impl_->lan_listener, 0)) {
    throw std::runtime_error("quic lan listen failed");
  }

  if (!ipv6_address.empty()) {
    impl_->ipv6_fd = BindUdp(true, ipv6_address, &impl_->ipv6_port);
    if (impl_->ipv6_fd >= 0) {
      impl_->ipv6_listener = SSL_new_listener(impl_->server_ctx, 0);
      BIO *ipv6_bio = BIO_new_dgram(impl_->ipv6_fd, BIO_NOCLOSE);
      if (impl_->ipv6_listener != nullptr && ipv6_bio != nullptr) {
        SSL_set_bio(impl_->ipv6_listener, ipv6_bio, ipv6_bio);
      }
      if (impl_->ipv6_listener == nullptr || ipv6_bio == nullptr ||
          !SSL_listen(impl_->ipv6_listener) ||
          !SSL_set_blocking_mode(impl_->ipv6_listener, 0)) {
        SSL_free(impl_->ipv6_listener);
        impl_->ipv6_listener = nullptr;
        impl_->ipv6_port = 0;
      }
    }
  }

  impl_->punch_listener = SSL_new_listener(impl_->server_ctx, 0);
  impl_->punch_bio = NewPunchBio();
  if (impl_->punch_listener == nullptr || impl_->punch_bio == nullptr) {
    throw std::runtime_error("quic punch listen failed");
  }
  SSL_set_bio(impl_->punch_listener, impl_->punch_bio, impl_->punch_bio);
  if (!SSL_listen(impl_->punch_listener) ||
      !SSL_set_blocking_mode(impl_->punch_listener, 0)) {
    throw std::runtime_error("quic punch listen failed");
  }

  impl_->running = true;
  impl_->worker = std::thread([this] {
    while (!impl_->closing) {
      impl_->Pump();
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
  });
  LOG_INFO("quic lan listen {}", impl_->lan_port);
  if (impl_->ipv6_port != 0) {
    LOG_INFO("quic ipv6 listen [{}]:{}", ipv6_address, impl_->ipv6_port);
  }
}

void QuicEngine::Stop() {
  impl_->closing = true;
  if (impl_->worker.joinable()) {
    impl_->worker.join();
  }
  for (auto &item : impl_->conns) {
    SSL_free(item.second.control.ssl);
    SSL_free(item.second.audio.ssl);
    SSL_free(item.second.video.ssl);
    SSL_free(item.second.ssl);
  }
  impl_->conns.clear();
  SSL_free(impl_->lan_listener);
  SSL_free(impl_->ipv6_listener);
  SSL_free(impl_->punch_listener);
  impl_->lan_listener = nullptr;
  impl_->ipv6_listener = nullptr;
  impl_->punch_listener = nullptr;
  impl_->punch_bio = nullptr;
  SSL_CTX_free(impl_->client_ctx);
  SSL_CTX_free(impl_->server_ctx);
  impl_->client_ctx = nullptr;
  impl_->server_ctx = nullptr;
  CloseFd(impl_->lan_fd);
  CloseFd(impl_->ipv6_fd);
  impl_->lan_fd = -1;
  impl_->ipv6_fd = -1;
  impl_->running = false;
}

unsigned short QuicEngine::LanPort() const { return impl_->lan_port; }

unsigned short QuicEngine::Ipv6Port() const { return impl_->ipv6_port; }

void QuicEngine::SetMessageHandler(
    std::function<void(const std::string &payload)> handler) {
  std::lock_guard<std::mutex> lock(impl_->mu);
  impl_->message_handler = std::move(handler);
}

void QuicEngine::SetMediaHandler(
    std::function<void(const std::string &, const std::string &,
                       const std::string &, const std::string &)>
        handler) {
  std::lock_guard<std::mutex> lock(impl_->mu);
  impl_->media_handler = std::move(handler);
}

void QuicEngine::SetStreamHandler(
    std::function<void(const std::string &, int, const std::uint8_t *,
                       std::uint32_t)>
        handler) {
  std::lock_guard<std::mutex> lock(impl_->mu);
  impl_->stream_handler = std::move(handler);
}

bool QuicEngine::HasConnection(const std::string &account_id) {
  std::lock_guard<std::mutex> lock(impl_->mu);
  const auto found = impl_->conns.find(account_id);
  return found != impl_->conns.end() && found->second.identified;
}

std::string QuicEngine::Via(const std::string &account_id) {
  std::lock_guard<std::mutex> lock(impl_->mu);
  const auto found = impl_->conns.find(account_id);
  if (found == impl_->conns.end()) {
    return {};
  }
  return found->second.via;
}

bool QuicEngine::Connect(const std::string &account_id, const std::string &host,
                         unsigned short port, bool ipv6, const std::string &via) {
  if (HasConnection(account_id)) {
    return true;
  }
  unsigned short local_port = 0;
  int fd = BindUdp(ipv6, {}, &local_port);
  if (fd < 0) {
    return false;
  }
  SSL *ssl = SSL_new(impl_->client_ctx);
  BIO *bio = BIO_new_dgram(fd, BIO_CLOSE);
  BIO_ADDR *peer = MakeBioAddr(host, port);
  if (ssl == nullptr || bio == nullptr || peer == nullptr) {
    BIO_ADDR_free(peer);
    SSL_free(ssl);
    CloseFd(fd);
    return false;
  }
  SSL_set_bio(ssl, bio, bio);
  if (!SSL_set_default_stream_mode(ssl, SSL_DEFAULT_STREAM_MODE_NONE) ||
      !SSL_set1_initial_peer_addr(ssl, peer) ||
      SSL_set_alpn_protos(ssl, kAlpn, sizeof(kAlpn)) != 0 ||
      !SSL_set_blocking_mode(ssl, 0)) {
    BIO_ADDR_free(peer);
    SSL_free(ssl);
    CloseFd(fd);
    return false;
  }
  BIO_ADDR_free(peer);
  SSL_set_tlsext_host_name(ssl, "hp2p");
  SSL_set_connect_state(ssl);

  Impl::Conn conn;
  conn.ssl = ssl;
  conn.account_id = account_id;
  conn.via = via;
  conn.peer_ip = host;
  conn.peer_port = port;
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    impl_->pending.push_back(std::move(conn));
  }

  const auto deadline = std::chrono::steady_clock::now() + kConnectTimeout;
  while (std::chrono::steady_clock::now() < deadline) {
    if (HasConnection(account_id)) {
      return true;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  return HasConnection(account_id);
}

bool QuicEngine::ConnectPunched(const std::string &account_id,
                                const std::string &ip, unsigned short port) {
  if (HasConnection(account_id)) {
    return true;
  }
  SSL *ssl = SSL_new(impl_->client_ctx);
  BIO *bio = NewPunchBio();
  BIO_ADDR *peer = MakeBioAddr(ip, port);
  if (ssl == nullptr || bio == nullptr || peer == nullptr) {
    BIO_ADDR_free(peer);
    SSL_free(ssl);
    BIO_free(bio);
    return false;
  }
  BIO_ctrl(bio, BIO_CTRL_DGRAM_SET_PEER, 0, peer);
  BIO_ctrl(bio, BIO_CTRL_DGRAM_SET_CONNECTED, 0, peer);
  SSL_set_bio(ssl, bio, bio);
  const bool ok =
      SSL_set_default_stream_mode(ssl, SSL_DEFAULT_STREAM_MODE_NONE) &&
      SSL_set1_initial_peer_addr(ssl, peer) &&
      SSL_set_alpn_protos(ssl, kAlpn, sizeof(kAlpn)) == 0 &&
      SSL_set_blocking_mode(ssl, 0);
  BIO_ADDR_free(peer);
  if (!ok) {
    SSL_free(ssl);
    return false;
  }
  SSL_set_tlsext_host_name(ssl, "hp2p");
  SSL_set_connect_state(ssl);

  Impl::Conn conn;
  conn.ssl = ssl;
  conn.punch_bio = bio;
  conn.account_id = account_id;
  conn.via = "UDP";
  conn.peer_ip = ip;
  conn.peer_port = port;
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    impl_->pending.push_back(std::move(conn));
  }
  const auto deadline = std::chrono::steady_clock::now() + kConnectTimeout;
  while (std::chrono::steady_clock::now() < deadline) {
    if (HasConnection(account_id)) {
      return true;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  return HasConnection(account_id);
}

void QuicEngine::OnPunchedDatagram(const std::string &ip, unsigned short port,
                                   const std::string &bytes) {
  if (impl_->punch_bio != nullptr) {
    PushPunch(impl_->punch_bio, ip, port, bytes);
  }
  std::lock_guard<std::mutex> lock(impl_->mu);
  for (auto &conn : impl_->pending) {
    if (conn.punch_bio != nullptr && conn.peer_ip == ip &&
        conn.peer_port == port) {
      PushPunch(conn.punch_bio, ip, port, bytes);
    }
  }
  for (auto &item : impl_->conns) {
    if (item.second.punch_bio != nullptr && item.second.peer_ip == ip &&
        item.second.peer_port == port) {
      PushPunch(item.second.punch_bio, ip, port, bytes);
    }
  }
}

bool QuicEngine::SendAppMessage(const std::string &account_id,
                             const std::string &payload) {
  std::lock_guard<std::mutex> lock(impl_->mu);
  auto *conn = impl_->Find(account_id);
  if (conn == nullptr || conn->control.ssl == nullptr) {
    return false;
  }
  conn->control.outgoing.append(Frame(payload));
  return true;
}

bool QuicEngine::SendMedia(const std::string &account_id, const std::string &kind,
                           const std::string &name, const std::string &bytes) {
  if (bytes.size() > kMaxMediaBytes) {
    return false;
  }
  std::lock_guard<std::mutex> lock(impl_->mu);
  auto *conn = impl_->Find(account_id);
  if (conn == nullptr || conn->ssl == nullptr) {
    return false;
  }
  SSL *stream = SSL_new_stream(conn->ssl, SSL_STREAM_FLAG_UNI);
  if (stream == nullptr) {
    return false;
  }
  SSL_set_blocking_mode(stream, 0);
  Impl::Stream media;
  media.ssl = stream;
  media.outgoing = "MEDIA\n" + kind + "\n" + name + "\n" + bytes;
  conn->media_out.push_back(std::move(media));
  return true;
}

bool QuicEngine::SendRealtime(const std::string &account_id, int kind,
                              const std::uint8_t *data, std::uint32_t size) {
  if (data == nullptr || size == 0) {
    return false;
  }
  std::lock_guard<std::mutex> lock(impl_->mu);
  auto *conn = impl_->Find(account_id);
  if (conn == nullptr || conn->ssl == nullptr) {
    return false;
  }
  Impl::Stream *stream = kind == 1 ? &conn->audio : &conn->video;
  if (stream->ssl == nullptr) {
    stream->ssl = SSL_new_stream(conn->ssl, SSL_STREAM_FLAG_UNI);
    if (stream->ssl == nullptr) {
      return false;
    }
    SSL_set_blocking_mode(stream->ssl, 0);
    stream->outgoing = kind == 1 ? "AUDIO\n" : "VIDEO\n";
  }
  if (!stream->outgoing.empty() && stream->written < stream->outgoing.size() &&
      stream->outgoing.size() > 5) {
    return true;
  }
  stream->outgoing.append(Frame(std::string(reinterpret_cast<const char *>(data),
                                            size)));
  return true;
}

QuicEngine::Impl::Conn *QuicEngine::Impl::Find(const std::string &account_id) {
  const auto found = conns.find(account_id);
  if (found == conns.end() || !found->second.identified) {
    return nullptr;
  }
  return &found->second;
}

void QuicEngine::Impl::Pump() {
  if (lan_listener != nullptr) {
    SSL_handle_events(lan_listener);
    AcceptListener(lan_listener, "LAN");
  }
  if (ipv6_listener != nullptr) {
    SSL_handle_events(ipv6_listener);
    AcceptListener(ipv6_listener, "IPV6");
  }
  if (punch_listener != nullptr) {
    SSL_handle_events(punch_listener);
    AcceptListener(punch_listener, "UDP");
  }

  std::lock_guard<std::mutex> lock(mu);
  for (auto it = pending.begin(); it != pending.end();) {
    DriveConn(*it);
    if (it->identified) {
      conns[it->account_id] = std::move(*it);
      it = pending.erase(it);
    } else {
      ++it;
    }
  }
  for (auto &item : conns) {
    DriveConn(item.second);
  }
}

void QuicEngine::Impl::AcceptListener(SSL *listener, const std::string &via) {
  while (SSL *accepted = SSL_accept_connection(listener, SSL_ACCEPT_CONNECTION_NO_BLOCK)) {
    SSL_set_blocking_mode(accepted, 0);
    SSL_set_default_stream_mode(accepted, SSL_DEFAULT_STREAM_MODE_NONE);
    Conn conn;
    conn.ssl = accepted;
    conn.via = via;
    if (via == "UDP") {
      conn.punch_bio = punch_bio;
    }
    std::lock_guard<std::mutex> lock(mu);
    pending.push_back(std::move(conn));
  }
}

void QuicEngine::Impl::DriveConn(Conn &conn) {
  if (conn.ssl == nullptr) {
    return;
  }
  SSL_handle_events(conn.ssl);
  if (!conn.handshake_done) {
    const int rc = conn.via.empty() || SSL_is_server(conn.ssl)
                       ? SSL_accept(conn.ssl)
                       : SSL_connect(conn.ssl);
    if (rc != 1) {
      return;
    }
    conn.handshake_done = true;
    SSL_set_incoming_stream_policy(conn.ssl, SSL_INCOMING_STREAM_POLICY_ACCEPT, 0);
    if (!SSL_is_server(conn.ssl)) {
      conn.control.ssl = SSL_new_stream(conn.ssl, 0);
      if (conn.control.ssl != nullptr) {
        SSL_set_blocking_mode(conn.control.ssl, 0);
        conn.control.outgoing = Frame("HELLO\n" + client_id);
      }
    }
  }

  while (SSL *incoming =
             SSL_accept_stream(conn.ssl, SSL_ACCEPT_STREAM_NO_BLOCK)) {
    SSL_set_blocking_mode(incoming, 0);
    if (conn.control.ssl == nullptr &&
        SSL_get_stream_type(incoming) == SSL_STREAM_TYPE_BIDI) {
      conn.control.ssl = incoming;
      continue;
    }
    Stream stream;
    stream.ssl = incoming;
    conn.incoming.push_back(std::move(stream));
  }

  if (conn.control.ssl != nullptr) {
    DriveStream(conn, conn.control, true);
  }
  if (conn.audio.ssl != nullptr) {
    WriteAll(conn.audio);
  }
  if (conn.video.ssl != nullptr) {
    WriteAll(conn.video);
  }
  for (auto &media : conn.media_out) {
    if (WriteAll(media) && media.written == media.outgoing.size()) {
      SSL_stream_conclude(media.ssl, 0);
    }
  }
  conn.media_out.erase(
      std::remove_if(conn.media_out.begin(), conn.media_out.end(),
                     [](const Stream &media) {
                       return media.ssl != nullptr &&
                              media.written == media.outgoing.size() &&
                              media.outgoing.size() > 0 &&
                              SSL_get_stream_write_state(media.ssl) ==
                                  SSL_STREAM_STATE_FINISHED;
                     }),
      conn.media_out.end());

  for (auto &stream : conn.incoming) {
    DriveStream(conn, stream, false);
  }
}

bool QuicEngine::Impl::WriteAll(Stream &stream) {
  if (stream.ssl == nullptr) {
    return false;
  }
  while (stream.written < stream.outgoing.size()) {
    std::size_t written = 0;
    if (!SSL_write_ex(stream.ssl, stream.outgoing.data() + stream.written,
                      stream.outgoing.size() - stream.written, &written) ||
        written == 0) {
      return false;
    }
    stream.written += written;
  }
  if (stream.written == stream.outgoing.size() && !stream.outgoing.empty()) {
    stream.outgoing.clear();
    stream.written = 0;
  }
  return true;
}

void QuicEngine::Impl::DriveStream(Conn &conn, Stream &stream, bool control) {
  WriteAll(stream);
  char buffer[4096];
  while (stream.ssl != nullptr) {
    std::size_t n = 0;
    if (!SSL_read_ex(stream.ssl, buffer, sizeof(buffer), &n) || n == 0) {
      break;
    }
    stream.incoming.append(buffer, n);
  }

  if (control) {
    while (stream.incoming.size() >= 4) {
      const std::uint32_t size = ReadBe32(stream.incoming.data());
      if (size == 0 || size > kMaxMediaBytes) {
        stream.incoming.clear();
        return;
      }
      if (stream.incoming.size() < 4 + size) {
        return;
      }
      const std::string payload = stream.incoming.substr(4, size);
      stream.incoming.erase(0, 4 + size);
      HandleControl(conn, payload);
    }
    return;
  }

  if (!stream.header_done) {
    const auto line = stream.incoming.find('\n');
    if (line == std::string::npos) {
      return;
    }
    stream.kind = stream.incoming.substr(0, line);
    stream.incoming.erase(0, line + 1);
    stream.header_done = true;
  }
  if (stream.kind == "MEDIA") {
    HandleMedia(conn, stream);
  } else if (stream.kind == "AUDIO") {
    HandleRealtime(conn, stream, 1);
  } else if (stream.kind == "VIDEO") {
    HandleRealtime(conn, stream, 2);
  }
}

void QuicEngine::Impl::HandleControl(Conn &conn, const std::string &payload) {
  if (payload.rfind("HELLO\n", 0) == 0) {
    Identify(conn, payload.substr(6));
    if (conn.control.ssl != nullptr && SSL_is_server(conn.ssl) &&
        conn.control.outgoing.empty()) {
      conn.control.outgoing = Frame("HELLO\n" + client_id);
    }
    return;
  }
  std::function<void(const std::string &)> handler;
  {
    handler = message_handler;
  }
  if (handler) {
    handler(payload);
  }
}

void QuicEngine::Impl::Identify(Conn &conn, const std::string &account_id) {
  if (account_id.empty() || account_id == client_id) {
    return;
  }
  conn.account_id = account_id;
  conn.identified = true;
}

void QuicEngine::Impl::HandleMedia(Conn &conn, Stream &stream) {
  const auto kind_end = stream.incoming.find('\n');
  if (kind_end == std::string::npos) {
    return;
  }
  const auto name_end = stream.incoming.find('\n', kind_end + 1);
  if (name_end == std::string::npos) {
    return;
  }
  if (SSL_get_stream_read_state(stream.ssl) != SSL_STREAM_STATE_FINISHED &&
      SSL_has_pending(stream.ssl)) {
    return;
  }
  // Wait until FIN so the whole file is present. If not finished, keep reading.
  char extra[1024];
  std::size_t n = 0;
  while (SSL_read_ex(stream.ssl, extra, sizeof(extra), &n) && n > 0) {
    stream.incoming.append(extra, n);
  }
  if (SSL_get_stream_read_state(stream.ssl) != SSL_STREAM_STATE_FINISHED &&
      SSL_get_stream_read_state(stream.ssl) != SSL_STREAM_STATE_CONN_CLOSED) {
    return;
  }
  const std::string kind = stream.incoming.substr(0, kind_end);
  const std::string name =
      stream.incoming.substr(kind_end + 1, name_end - kind_end - 1);
  const std::string bytes = stream.incoming.substr(name_end + 1);
  auto handler = media_handler;
  if (handler && conn.identified) {
    handler(conn.account_id, kind, name, bytes);
  }
  stream.incoming.clear();
}

void QuicEngine::Impl::HandleRealtime(Conn &conn, Stream &stream, int kind) {
  while (stream.incoming.size() >= 4) {
    const std::uint32_t size = ReadBe32(stream.incoming.data());
    if (size == 0 || stream.incoming.size() < 4 + size) {
      return;
    }
    auto handler = stream_handler;
    if (handler && conn.identified) {
      handler(conn.account_id, kind,
              reinterpret_cast<const std::uint8_t *>(stream.incoming.data() + 4),
              size);
    }
    stream.incoming.erase(0, 4 + size);
  }
}
