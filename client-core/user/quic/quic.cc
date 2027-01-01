#include "quic.h"

#include "logger.h"
#include "tcp_client.h"
#include "udp_client.h"

#include <openssl/bio.h>
#include <openssl/bioerr.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/quic.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>

#include <boost/asio/ip/address.hpp>
#include <boost/asio/ip/udp.hpp>
#include <boost/asio/ip/v6_only.hpp>

#ifdef SendMessage
#undef SendMessage
#endif

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <mutex>
#include <random>
#include <set>
#include <stdexcept>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <unistd.h>
#endif

namespace {

constexpr auto kConnectTimeout = std::chrono::seconds(3);
constexpr auto kSendTimeout = std::chrono::seconds(5);
constexpr std::size_t kMaxImageBytes = 64 * 1024 * 1024;
constexpr std::size_t kMaxMediaBytes = 1ull * 1024 * 1024 * 1024;
constexpr std::size_t kMaxControlBytes = 64 * 1024 * 1024;
constexpr std::size_t kWriteChunkBytes = 64 * 1024;
constexpr std::size_t kMediaWriteBudget = 2 * 1024 * 1024;
constexpr std::size_t kMaxRealtimeBytes = 1024 * 1024;
constexpr std::size_t kMediaBytesPerSecond = 256 * 1024;

std::size_t MaxMediaBytes(const std::string &kind) {
  return (kind == "video" || kind == "file") ? kMaxMediaBytes : kMaxImageBytes;
}
constexpr unsigned char kAlpn[] = {6, 'h', 'p', '2', 'p', '/', '1'};
constexpr unsigned short kMinPort = 10000;
constexpr unsigned short kMaxPort = 20000;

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

std::string AddressString(const boost::asio::ip::address &address) {
  if (address.is_v6() && address.to_v6().is_v4_mapped()) {
    return boost::asio::ip::make_address_v4(boost::asio::ip::v4_mapped,
                                           address.to_v6())
        .to_string();
  }
  return address.to_string();
}

bool PeerIsIpv6(const std::string &ip) {
  boost::system::error_code ec;
  const auto address = boost::asio::ip::make_address(ip, ec);
  return !ec && address.is_v6() && !address.to_v6().is_v4_mapped();
}

int BindUdp(const std::string &ip, unsigned short port, unsigned short *bound) {
  boost::asio::io_context ioc;
  boost::asio::ip::udp::socket socket(ioc);
  boost::system::error_code ec;
  const bool dual = ip.empty();
  boost::asio::ip::address address;
  if (!dual) {
    address = boost::asio::ip::make_address(ip, ec);
    if (ec) {
      return -1;
    }
  }
  const bool ipv6 = dual || address.is_v6();
  socket.open(ipv6 ? boost::asio::ip::udp::v6() : boost::asio::ip::udp::v4(),
              ec);
  if (ec) {
    return -1;
  }
  socket.set_option(boost::asio::socket_base::reuse_address(true), ec);
  if (ipv6) {
    socket.set_option(boost::asio::ip::v6_only(!dual), ec);
    if (dual || address.is_unspecified()) {
      socket.bind(
          boost::asio::ip::udp::endpoint(boost::asio::ip::udp::v6(), port), ec);
    } else {
      socket.bind(boost::asio::ip::udp::endpoint(address, port), ec);
    }
  } else if (address.is_unspecified()) {
    socket.bind(boost::asio::ip::udp::endpoint(boost::asio::ip::udp::v4(), port),
                ec);
  } else {
    socket.bind(boost::asio::ip::udp::endpoint(address, port), ec);
  }
  if (ec) {
    return -1;
  }
  const auto local = socket.local_endpoint(ec);
  if (ec) {
    return -1;
  }
  *bound = local.port();
  const int fd = static_cast<int>(socket.native_handle());
  socket.release();
  return fd;
}

unsigned short PickListenPort() {
  std::random_device device;
  std::mt19937 generator(device());
  std::uniform_int_distribution<unsigned short> dist(kMinPort, kMaxPort);
  return dist(generator);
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
  std::function<void(const std::string &, unsigned short, const std::string &)>
      send;
};

bool FillBioAddr(BIO_ADDR *addr, const std::string &ip, unsigned short port) {
  BIO_ADDR *made = MakeBioAddr(ip, port);
  if (made == nullptr) {
    return false;
  }
  const int copied = BIO_ADDR_copy(addr, made);
  BIO_ADDR_free(made);
  return copied > 0;
}

std::string BioAddrIp(const BIO_ADDR *addr, unsigned short *port) {
  if (addr == nullptr) {
    return {};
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
  if (port != nullptr) {
    *port = ntohs(BIO_ADDR_rawport(addr));
  }
  std::string text = ip;
  if (text.rfind("::ffff:", 0) == 0) {
    text = text.substr(7);
  }
  return text;
}

void SendPunch(PunchBio *state, const std::string &ip, unsigned short port,
               const std::string &bytes) {
  std::function<void(const std::string &, unsigned short, const std::string &)>
      send;
  {
    std::lock_guard<std::mutex> lock(state->mu);
    send = state->send;
  }
  if (send) {
    send(ip, port, bytes);
  }
}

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
  SendPunch(state, ip, port, std::string(data, len));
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

int PunchSendmmsg(BIO *bio, BIO_MSG *msg, size_t stride, size_t num_msg,
                  uint64_t, size_t *msgs_processed) {
  auto *state = static_cast<PunchBio *>(BIO_get_data(bio));
  if (msgs_processed != nullptr) {
    *msgs_processed = 0;
  }
  if (state == nullptr || msg == nullptr || msgs_processed == nullptr) {
    ERR_raise(ERR_LIB_BIO, ERR_R_PASSED_NULL_PARAMETER);
    return 0;
  }
  for (size_t i = 0; i < num_msg; ++i) {
    auto *item = reinterpret_cast<BIO_MSG *>(reinterpret_cast<char *>(msg) +
                                            i * stride);
    if (item->data == nullptr || item->data_len == 0) {
      break;
    }
    std::string ip;
    unsigned short port = 0;
    if (item->peer != nullptr) {
      ip = BioAddrIp(item->peer, &port);
    }
    if (ip.empty() || port == 0) {
      std::lock_guard<std::mutex> lock(state->mu);
      ip = state->peer_ip;
      port = state->peer_port;
    }
    if (ip.empty() || port == 0) {
      break;
    }
    SendPunch(state, ip, port,
              std::string(static_cast<const char *>(item->data), item->data_len));
    ++(*msgs_processed);
  }
  if (*msgs_processed == 0) {
    ERR_raise(ERR_LIB_BIO, BIO_R_NON_FATAL);
    return 0;
  }
  return 1;
}

int PunchRecvmmsg(BIO *bio, BIO_MSG *msg, size_t stride, size_t num_msg,
                  uint64_t, size_t *msgs_processed) {
  auto *state = static_cast<PunchBio *>(BIO_get_data(bio));
  if (msgs_processed != nullptr) {
    *msgs_processed = 0;
  }
  if (state == nullptr || msg == nullptr || msgs_processed == nullptr) {
    ERR_raise(ERR_LIB_BIO, ERR_R_PASSED_NULL_PARAMETER);
    return 0;
  }
  for (size_t i = 0; i < num_msg; ++i) {
    auto *item = reinterpret_cast<BIO_MSG *>(reinterpret_cast<char *>(msg) +
                                            i * stride);
    PunchPacket packet;
    {
      std::lock_guard<std::mutex> lock(state->mu);
      if (state->inbox.empty()) {
        break;
      }
      packet = std::move(state->inbox.front());
      state->inbox.pop_front();
      if (!state->connected) {
        state->peer_ip = packet.ip;
        state->peer_port = packet.port;
      }
    }
    if (item->data == nullptr || item->data_len == 0) {
      break;
    }
    const size_t copy = std::min(item->data_len, packet.bytes.size());
    std::memcpy(item->data, packet.bytes.data(), copy);
    item->data_len = copy;
    if (item->peer != nullptr) {
      FillBioAddr(item->peer, packet.ip, packet.port);
    }
    ++(*msgs_processed);
  }
  if (*msgs_processed == 0) {
    ERR_raise(ERR_LIB_BIO, BIO_R_NON_FATAL);
    return 0;
  }
  return 1;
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
    unsigned short port = 0;
    const std::string ip = BioAddrIp(addr, &port);
    std::lock_guard<std::mutex> lock(state->mu);
    state->peer_ip = ip;
    state->peer_port = port;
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
    return FillBioAddr(addr, state->peer_ip, state->peer_port) ? 1 : 0;
  }
  case BIO_CTRL_DGRAM_GET_CAPS:
    return BIO_DGRAM_CAP_HANDLES_SRC_ADDR | BIO_DGRAM_CAP_HANDLES_DST_ADDR |
           BIO_DGRAM_CAP_PROVIDES_SRC_ADDR | BIO_DGRAM_CAP_PROVIDES_DST_ADDR;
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
    BIO_meth_set_sendmmsg(created, PunchSendmmsg);
    BIO_meth_set_recvmmsg(created, PunchRecvmmsg);
    BIO_meth_set_ctrl(created, PunchCtrl);
    BIO_meth_set_create(created, PunchNew);
    BIO_meth_set_destroy(created, PunchFree);
    return created;
  }();
  return method;
}

BIO *NewPunchBio() { return BIO_new(PunchMethod()); }

void SetPunchSend(
    BIO *bio,
    std::function<void(const std::string &, unsigned short, const std::string &)>
        send) {
  auto *state = static_cast<PunchBio *>(BIO_get_data(bio));
  if (state == nullptr) {
    return;
  }
  std::lock_guard<std::mutex> lock(state->mu);
  state->send = std::move(send);
}

void PushPunch(BIO *bio, const std::string &ip, unsigned short port,
               const std::string &bytes) {
  auto *state = static_cast<PunchBio *>(BIO_get_data(bio));
  if (state == nullptr) {
    return;
  }
  std::lock_guard<std::mutex> lock(state->mu);
  state->inbox.push_back(PunchPacket{ip, port, bytes});
}

bool IsPrivateIpv4(const boost::asio::ip::address_v4 &address) {
  const auto bytes = address.to_bytes();
  return address.is_loopback() || address.is_unspecified() || bytes[0] == 10 ||
         (bytes[0] == 172 && bytes[1] >= 16 && bytes[1] <= 31) ||
         (bytes[0] == 192 && bytes[1] == 168) ||
         (bytes[0] == 169 && bytes[1] == 254);
}

std::string ClassifyVia(const std::string &ip) {
  boost::system::error_code ec;
  const auto address = boost::asio::ip::make_address(ip, ec);
  if (ec) {
    return "LAN";
  }
  if (address.is_v6() && !address.to_v6().is_v4_mapped()) {
    return "IPV6";
  }
  const auto ipv4 = address.is_v4()
                        ? address.to_v4()
                        : boost::asio::ip::make_address_v4(
                              boost::asio::ip::v4_mapped, address.to_v6());
  return IsPrivateIpv4(ipv4) ? "LAN" : "UDP";
}

std::string PeerAddress(SSL *ssl, unsigned short *port) {
  if (ssl == nullptr) {
    return {};
  }
  BIO *bio = SSL_get_rbio(ssl);
  if (bio == nullptr) {
    return {};
  }
  BIO_ADDR *peer = BIO_ADDR_new();
  if (peer == nullptr || BIO_ctrl(bio, BIO_CTRL_DGRAM_GET_PEER, 0, peer) <= 0) {
    BIO_ADDR_free(peer);
    return {};
  }
  const std::string text = BioAddrIp(peer, port);
  BIO_ADDR_free(peer);
  return text;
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
  X509_NAME *name = X509_NAME_new();
  if (name == nullptr) {
    X509_free(cert);
    EVP_PKEY_free(pkey);
    return false;
  }
  if (X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC,
                                 reinterpret_cast<const unsigned char *>("hp2p"),
                                 -1, -1, 0) != 1 ||
      X509_set_subject_name(cert, name) != 1 ||
      X509_set_issuer_name(cert, name) != 1) {
    X509_NAME_free(name);
    X509_free(cert);
    EVP_PKEY_free(pkey);
    return false;
  }
  X509_NAME_free(name);
  const bool signed_ok = X509_sign(cert, pkey, EVP_sha256()) > 0;
  const bool used =
      signed_ok && SSL_CTX_use_certificate(ctx, cert) > 0 &&
      SSL_CTX_use_PrivateKey(ctx, pkey) > 0 && SSL_CTX_check_private_key(ctx) == 1;
  X509_free(cert);
  EVP_PKEY_free(pkey);
  return used;
}

} // namespace

// QUIC 连接远程用户用的 UDP client。和连服务器的 UdpClient 单例分开。
class QuicUdpClient {
public:
  QuicUdpClient() = default;
  ~QuicUdpClient() { Stop(); }

  QuicUdpClient(const QuicUdpClient &) = delete;
  QuicUdpClient &operator=(const QuicUdpClient &) = delete;

  void Start(const std::string &ip, unsigned short port) {
    if (running_) {
      return;
    }
    fd_ = BindUdp(ip, port, &port_);
    if (fd_ < 0) {
      throw std::runtime_error("quic udp client bind failed");
    }
    ipv6_ = ip.empty() || PeerIsIpv6(ip) || ip == "::";
    running_ = true;
    closing_ = false;
    worker_ = std::thread([this] { RecvLoop(); });
  }

  void Stop() {
    if (!running_ && fd_ < 0) {
      return;
    }
    closing_ = true;
    if (fd_ >= 0) {
      CloseFd(fd_);
      fd_ = -1;
    }
    if (worker_.joinable()) {
      worker_.join();
    }
    running_ = false;
    port_ = 0;
  }

  unsigned short Port() const { return port_; }

  void SetHandler(std::function<void(const std::string &ip, unsigned short port,
                                     const std::string &bytes)>
                      handler) {
    std::lock_guard<std::mutex> lock(handler_mu_);
    handler_ = std::move(handler);
  }

  void SendTo(const std::string &ip, unsigned short port,
              const std::string &bytes) {
    if (!running_ || fd_ < 0 || ip.empty() || port == 0 || bytes.empty()) {
      return;
    }
    boost::system::error_code ec;
    auto address = boost::asio::ip::make_address(ip, ec);
    if (ec) {
      return;
    }
    sockaddr_storage storage{};
    int addr_len = 0;
    if (ipv6_) {
      auto *addr = reinterpret_cast<sockaddr_in6 *>(&storage);
      addr->sin6_family = AF_INET6;
      addr->sin6_port = htons(port);
      boost::asio::ip::address_v6::bytes_type raw{};
      if (address.is_v4()) {
        raw = boost::asio::ip::make_address_v6(boost::asio::ip::v4_mapped,
                                              address.to_v4())
                  .to_bytes();
      } else {
        raw = address.to_v6().to_bytes();
      }
      std::memcpy(&addr->sin6_addr, raw.data(), raw.size());
      addr_len = sizeof(sockaddr_in6);
    } else if (address.is_v4()) {
      auto *addr = reinterpret_cast<sockaddr_in *>(&storage);
      addr->sin_family = AF_INET;
      addr->sin_port = htons(port);
      const auto raw = address.to_v4().to_bytes();
      std::memcpy(&addr->sin_addr, raw.data(), raw.size());
      addr_len = sizeof(sockaddr_in);
    } else {
      return;
    }
    std::lock_guard<std::mutex> lock(send_mu_);
    const int sent =
        sendto(fd_, bytes.data(), static_cast<int>(bytes.size()), 0,
               reinterpret_cast<sockaddr *>(&storage), addr_len);
    if (sent < 0) {
      LOG_ERROR("quic udp send {}:{} failed", ip, port);
    }
  }

private:
  void RecvLoop() {
    std::vector<char> buffer(65535);
    while (!closing_) {
      sockaddr_storage remote{};
#ifdef _WIN32
      int remote_len = sizeof(remote);
#else
      socklen_t remote_len = sizeof(remote);
#endif
      const int n =
          recvfrom(fd_, buffer.data(), static_cast<int>(buffer.size()), 0,
                   reinterpret_cast<sockaddr *>(&remote), &remote_len);
      if (n <= 0) {
        if (closing_) {
          return;
        }
        continue;
      }
      std::string ip;
      unsigned short port = 0;
      if (remote.ss_family == AF_INET) {
        const auto *addr = reinterpret_cast<sockaddr_in *>(&remote);
        char text[INET_ADDRSTRLEN] = {};
        inet_ntop(AF_INET, &addr->sin_addr, text, sizeof(text));
        ip = text;
        port = ntohs(addr->sin_port);
      } else if (remote.ss_family == AF_INET6) {
        const auto *addr = reinterpret_cast<sockaddr_in6 *>(&remote);
        boost::asio::ip::address_v6::bytes_type raw{};
        std::memcpy(raw.data(), &addr->sin6_addr, raw.size());
        ip = AddressString(boost::asio::ip::address_v6(raw, addr->sin6_scope_id));
        port = ntohs(addr->sin6_port);
      }
      std::function<void(const std::string &, unsigned short, const std::string &)>
          handler;
      {
        std::lock_guard<std::mutex> lock(handler_mu_);
        handler = handler_;
      }
      if (handler && !ip.empty() && port != 0) {
        handler(ip, port, std::string(buffer.data(), static_cast<std::size_t>(n)));
      }
    }
  }

  int fd_ = -1;
  unsigned short port_ = 0;
  std::thread worker_;
  std::mutex send_mu_;
  std::mutex handler_mu_;
  std::function<void(const std::string &, unsigned short, const std::string &)>
      handler_;
  bool running_ = false;
  bool closing_ = false;
  bool ipv6_ = false;
};

QuicConn::QuicConn(std::string local_id) : local_id_(std::move(local_id)) {}

QuicConn::~QuicConn() { Close(); }

bool QuicConn::Connect(const std::string &account_id, const std::string &ip,
                       unsigned short port, bool ipv6, const std::string &via) {
  return StartClient(account_id, ip, port, via, ipv6) && WaitReady();
}

bool QuicConn::ConnectPunched(const std::string &account_id,
                              const std::string &ip, unsigned short port,
                              const std::string &via) {
  return StartClient(account_id, ip, port, via.empty() ? "UDP" : via,
                     PeerIsIpv6(ip)) &&
         WaitReady();
}

bool QuicConn::StartClient(const std::string &account_id, const std::string &ip,
                           unsigned short port, const std::string &via,
                           bool ipv6) {
  if (account_id.empty() || ip.empty() || port == 0) {
    LOG_ERROR("quic start client invalid {} {}:{}", account_id, ip, port);
    return false;
  }
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (identified_ || ssl_ != nullptr) {
      return true;
    }
  }

  const bool wan = via == "UDP" || via == "TCP";
  std::unique_ptr<QuicUdpClient> udp;
  if (!wan) {
    udp = std::make_unique<QuicUdpClient>();
    try {
      udp->Start(ipv6 || PeerIsIpv6(ip) ? "::" : "0.0.0.0", 0);
    } catch (const std::exception &ex) {
      LOG_ERROR("quic start client udp {}: {}", account_id, ex.what());
      return false;
    }
  }

  SSL_CTX *ctx = QuicEngine::GetInstance().ClientCtx();
  if (ctx == nullptr) {
    LOG_ERROR("quic start client ctx missing {}", account_id);
    return false;
  }
  if (SSL_CTX_set_alpn_protos(ctx, kAlpn, sizeof(kAlpn)) != 0) {
    LOG_ERROR("quic start client alpn ctx {}", account_id);
    return false;
  }
  SSL *ssl = SSL_new(ctx);
  BIO *bio = NewPunchBio();
  BIO_ADDR *peer = MakeBioAddr(ip, port);
  if (ssl == nullptr || bio == nullptr || peer == nullptr) {
    LOG_ERROR("quic start client alloc {} ssl={} bio={} peer={} err={}",
              account_id, ssl != nullptr, bio != nullptr, peer != nullptr,
              ERR_error_string(ERR_get_error(), nullptr));
    BIO_ADDR_free(peer);
    SSL_free(ssl);
    BIO_free(bio);
    return false;
  }
  QuicUdpClient *udp_ptr = udp.get();
  if (via == "TCP") {
    SetPunchSend(bio, [](const std::string &peer_ip, unsigned short peer_port,
                         const std::string &bytes) {
      TcpClient::GetInstance().PunchTo(peer_ip, peer_port, bytes);
    });
  } else if (wan) {
    SetPunchSend(bio, [](const std::string &peer_ip, unsigned short peer_port,
                         const std::string &bytes) {
      UdpClient::GetInstance().SendTo(peer_ip, peer_port, bytes);
    });
  } else {
    SetPunchSend(bio, [udp_ptr](const std::string &peer_ip, unsigned short peer_port,
                                const std::string &bytes) {
      udp_ptr->SendTo(peer_ip, peer_port, bytes);
    });
  }
  BIO_ctrl(bio, BIO_CTRL_DGRAM_SET_PEER, 0, peer);
  BIO_ctrl(bio, BIO_CTRL_DGRAM_SET_CONNECTED, 0, peer);
  SSL_set_bio(ssl, bio, bio);
  const int stream_mode =
      SSL_set_default_stream_mode(ssl, SSL_DEFAULT_STREAM_MODE_NONE);
  const int peer_ok = SSL_set1_initial_peer_addr(ssl, peer);
  const int alpn_ok = SSL_set_alpn_protos(ssl, kAlpn, sizeof(kAlpn)) == 0;
  const int block_ok = SSL_set_blocking_mode(ssl, 0);
  const bool ok = stream_mode && peer_ok && alpn_ok && block_ok;
  BIO_ADDR_free(peer);
  if (!ok) {
    LOG_ERROR(
        "quic start client ssl {} {}:{} stream={} peer={} alpn={} block={} err={}",
        account_id, ip, port, stream_mode, peer_ok, alpn_ok, block_ok,
        ERR_error_string(ERR_get_error(), nullptr));
    SSL_free(ssl);
    return false;
  }
  SSL_set_tlsext_host_name(ssl, "hp2p");
  SSL_set_connect_state(ssl);

  {
    std::lock_guard<std::mutex> lock(mu_);
    ssl_ = ssl;
    bio_ = bio;
    udp_ = std::move(udp);
    account_id_ = account_id;
    via_ = via;
    peer_ip_ = ip;
    peer_port_ = port;
    outbound_ = true;
  }
  if (udp_ptr != nullptr) {
    udp_ptr->SetHandler([this](const std::string &from_ip, unsigned short from_port,
                               const std::string &bytes) {
      OnDatagram(from_ip, from_port, bytes);
    });
  }
  LOG_INFO("quic start client {} {}:{} local {}", account_id, ip, port,
           udp_ptr != nullptr ? udp_ptr->Port() : 0);
  return true;
}

bool QuicConn::WaitReady() {
  const auto deadline = std::chrono::steady_clock::now() + kConnectTimeout;
  while (std::chrono::steady_clock::now() < deadline) {
    Pump();
    if (Ready()) {
      return true;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  Pump();
  if (Ready()) {
    return true;
  }
  LOG_ERROR("quic wait ready timeout {} identified={} handshake={}", account_id_,
            identified_, handshake_done_);
  Close();
  return false;
}

void QuicConn::AttachAccepted(SSL *ssl, const std::string &ip,
                              unsigned short port, const std::string &via) {
  std::lock_guard<std::mutex> lock(mu_);
  ssl_ = ssl;
  peer_ip_ = ip;
  peer_port_ = port;
  via_ = via;
  outbound_ = false;
}

bool QuicConn::Ready() const {
  std::lock_guard<std::mutex> lock(mu_);
  if (closed_ || !identified_ || ssl_ == nullptr) {
    return false;
  }
  SSL_CONN_CLOSE_INFO info{};
  return SSL_get_conn_close_info(ssl_, &info, sizeof(info)) == 0;
}

bool QuicConn::Closed() const {
  std::lock_guard<std::mutex> lock(mu_);
  if (closed_) {
    return true;
  }
  if (ssl_ == nullptr) {
    return false;
  }
  SSL_CONN_CLOSE_INFO info{};
  return SSL_get_conn_close_info(ssl_, &info, sizeof(info)) != 0;
}

const std::string &QuicConn::AccountId() const { return account_id_; }

const std::string &QuicConn::Via() const { return via_; }

const std::string &QuicConn::PeerIp() const { return peer_ip_; }

unsigned short QuicConn::PeerPort() const { return peer_port_; }

bool QuicConn::UsesPunch() const { return via_ == "UDP" || via_ == "TCP"; }

bool QuicConn::MatchesPeer(const std::string &ip, unsigned short port) const {
  std::lock_guard<std::mutex> lock(mu_);
  return outbound_ && peer_ip_ == ip && peer_port_ == port;
}

void QuicConn::OnDatagram(const std::string &ip, unsigned short port,
                          const std::string &bytes) {
  std::lock_guard<std::mutex> lock(mu_);
  if (bio_ != nullptr) {
    PushPunch(bio_, ip, port, bytes);
  }
}

void QuicConn::Pump() {
  std::vector<SendProgress> reports;
  {
    std::lock_guard<std::mutex> lock(mu_);
    Drive();
    reports.swap(pending_send_progress_);
  }
  for (const auto &report : reports) {
    QuicEngine::GetInstance().DeliverMediaSendProgress(
        report.account_id, report.kind, report.name, report.sent, report.total);
  }
}

bool QuicConn::SendAppMessage(const std::string &payload) {
  std::uint64_t target = 0;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (!identified_ || control_.ssl == nullptr) {
      LOG_ERROR("quic send app not ready {} identified={} control={}",
                account_id_, identified_, control_.ssl != nullptr);
      return false;
    }
    const auto frame = Frame(payload);
    control_.outgoing.append(frame);
    target =
        control_.flushed_bytes + (control_.outgoing.size() - control_.written);
  }
  const auto deadline = std::chrono::steady_clock::now() + kSendTimeout;
  while (std::chrono::steady_clock::now() < deadline) {
    Pump();
    {
      std::lock_guard<std::mutex> lock(mu_);
      if (!identified_ || control_.ssl == nullptr) {
        LOG_ERROR("quic send app closed {}", account_id_);
        return false;
      }
      if (control_.flushed_bytes >= target) {
        return true;
      }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  LOG_ERROR("quic send app timeout {}", account_id_);
  return false;
}

bool QuicConn::SendMedia(const std::string &kind, const std::string &name,
                         const std::string &bytes) {
  if (bytes.size() > MaxMediaBytes(kind)) {
    LOG_ERROR("quic media too large {} kind={} bytes={}", account_id_, kind,
              bytes.size());
    return false;
  }
  SSL *stream = nullptr;
  {
    std::lock_guard<std::mutex> lock(mu_);
    SSL_CONN_CLOSE_INFO info{};
    if (closed_ || !identified_ || ssl_ == nullptr ||
        SSL_get_conn_close_info(ssl_, &info, sizeof(info)) != 0) {
      LOG_ERROR("quic media not ready {} identified={} closed={}", account_id_,
                identified_, closed_);
      return false;
    }
    stream = SSL_new_stream(ssl_, SSL_STREAM_FLAG_UNI);
    if (stream == nullptr) {
      LOG_ERROR("quic media stream {} err={}", account_id_,
                ERR_error_string(ERR_get_error(), nullptr));
      return false;
    }
    SSL_set_blocking_mode(stream, 0);
    Stream media;
    media.ssl = stream;
    const std::string header = "MEDIA\n" + kind + "\n" + name + "\n" +
                               std::to_string(bytes.size()) + "\n";
    media.outgoing = header + bytes;
    media.media_kind = kind;
    media.media_name = name;
    media.media_total = static_cast<std::uint32_t>(bytes.size());
    media.media_payload_at = header.size();
    media_out_.push_back(std::move(media));
  }
  QuicEngine::GetInstance().DeliverMediaSendProgress(
      account_id_, kind, name, 0, static_cast<std::uint32_t>(bytes.size()));
  const auto wait_seconds =
      30 + static_cast<int>(bytes.size() / kMediaBytesPerSecond);
  const auto deadline =
      std::chrono::steady_clock::now() +
      std::chrono::seconds(wait_seconds > 7200 ? 7200 : wait_seconds);
  while (std::chrono::steady_clock::now() < deadline) {
    Pump();
    std::uint32_t sent = 0;
    bool found = false;
    {
      std::lock_guard<std::mutex> lock(mu_);
      SSL_CONN_CLOSE_INFO info{};
      if (closed_ || !identified_ || ssl_ == nullptr ||
          SSL_get_conn_close_info(ssl_, &info, sizeof(info)) != 0) {
        LOG_ERROR("quic media closed {}", account_id_);
        return false;
      }
      for (const auto &media : media_out_) {
        if (media.ssl != stream) {
          continue;
        }
        found = true;
        if (media.flushed_bytes > media.media_payload_at) {
          const std::uint64_t payload =
              media.flushed_bytes - media.media_payload_at;
          sent = static_cast<std::uint32_t>(
              payload > media.media_total ? media.media_total : payload);
        }
        break;
      }
    }
    if (!found) {
      QuicEngine::GetInstance().DeliverMediaSendProgress(
          account_id_, kind, name, static_cast<std::uint32_t>(bytes.size()),
          static_cast<std::uint32_t>(bytes.size()));
      return true;
    }
    QuicEngine::GetInstance().DeliverMediaSendProgress(
        account_id_, kind, name, sent,
        static_cast<std::uint32_t>(bytes.size()));
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  LOG_ERROR("quic media timeout {} bytes={}", account_id_, bytes.size());
  return false;
}

bool QuicConn::SendRealtime(int kind, const std::uint8_t *data,
                            std::uint32_t size) {
  if (data == nullptr || size == 0) {
    return false;
  }
  std::lock_guard<std::mutex> lock(mu_);
  if (!identified_ || ssl_ == nullptr) {
    return false;
  }
  Stream *stream = kind == 1 ? &audio_ : &video_;
  if (stream->ssl == nullptr) {
    stream->ssl = SSL_new_stream(ssl_, SSL_STREAM_FLAG_UNI);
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
  stream->outgoing.append(
      Frame(std::string(reinterpret_cast<const char *>(data), size)));
  return true;
}

void QuicConn::Drive() {
  if (ssl_ == nullptr) {
    return;
  }
  SSL_handle_events(ssl_);
  if (!handshake_done_) {
    const int rc = outbound_ ? SSL_connect(ssl_) : SSL_accept(ssl_);
    if (rc != 1) {
      const int err = SSL_get_error(ssl_, rc);
      if (err != SSL_ERROR_WANT_READ && err != SSL_ERROR_WANT_WRITE) {
        LOG_ERROR("quic handshake {} err={} {}", account_id_, err,
                  ERR_error_string(ERR_get_error(), nullptr));
      }
      return;
    }
    handshake_done_ = true;
    SSL_set_incoming_stream_policy(ssl_, SSL_INCOMING_STREAM_POLICY_ACCEPT, 0);
    if (outbound_) {
      control_.ssl = SSL_new_stream(ssl_, 0);
      if (control_.ssl != nullptr) {
        SSL_set_blocking_mode(control_.ssl, 0);
        control_.outgoing = Frame("HELLO\n" + local_id_);
      }
    }
  }

  while (SSL *incoming = SSL_accept_stream(ssl_, SSL_ACCEPT_STREAM_NO_BLOCK)) {
    SSL_set_blocking_mode(incoming, 0);
    if (control_.ssl == nullptr &&
        SSL_get_stream_type(incoming) == SSL_STREAM_TYPE_BIDI) {
      control_.ssl = incoming;
      continue;
    }
    Stream stream;
    stream.ssl = incoming;
    incoming_.push_back(std::move(stream));
  }

  if (control_.ssl != nullptr) {
    DriveStream(control_, true);
  }
  if (audio_.ssl != nullptr) {
    WriteAll(audio_);
  }
  if (video_.ssl != nullptr) {
    WriteAll(video_);
  }
  for (auto &media : media_out_) {
    if (!media.concluded && WriteAll(media, kMediaWriteBudget) &&
        media.outgoing.empty()) {
      SSL_stream_conclude(media.ssl, 0);
      media.concluded = true;
    }
    NoteSendProgress(media);
  }
  media_out_.erase(
      std::remove_if(media_out_.begin(), media_out_.end(),
                     [](const Stream &media) {
                       return media.ssl != nullptr && media.concluded &&
                              SSL_get_stream_write_state(media.ssl) ==
                                  SSL_STREAM_STATE_FINISHED;
                     }),
      media_out_.end());

  for (auto &stream : incoming_) {
    DriveStream(stream, false);
  }
}

void QuicConn::NoteSendProgress(Stream &media) {
  if (media.media_total == 0 || media.media_kind.empty()) {
    return;
  }
  std::uint32_t sent = 0;
  if (media.flushed_bytes > media.media_payload_at) {
    const std::uint64_t payload = media.flushed_bytes - media.media_payload_at;
    sent = static_cast<std::uint32_t>(
        payload > media.media_total ? media.media_total : payload);
  }
  if (sent == media.media_reported) {
    return;
  }
  const std::uint32_t percent = static_cast<std::uint32_t>(
      (static_cast<std::uint64_t>(sent) * 100) / media.media_total);
  const std::uint32_t previous =
      media.media_reported == 0xffffffffu
          ? 0xffffffffu
          : static_cast<std::uint32_t>(
                (static_cast<std::uint64_t>(media.media_reported) * 100) /
                media.media_total);
  media.media_reported = sent;
  if (percent != previous) {
    LOG_INFO("quic media send progress {} {} {}/{} flushed={}", account_id_,
             media.media_name, sent, media.media_total, media.flushed_bytes);
  }
  pending_send_progress_.push_back(
      SendProgress{account_id_, media.media_kind, media.media_name, sent,
                   media.media_total});
}

bool QuicConn::WriteAll(Stream &stream, std::size_t max_bytes) {
  if (stream.ssl == nullptr) {
    return false;
  }
  std::size_t budget = max_bytes;
  while (stream.written < stream.outgoing.size()) {
    if (max_bytes != 0 && budget == 0) {
      return false;
    }
    std::size_t want = stream.outgoing.size() - stream.written;
    if (want > kWriteChunkBytes) {
      want = kWriteChunkBytes;
    }
    if (max_bytes != 0 && want > budget) {
      want = budget;
    }
    std::size_t written = 0;
    if (!SSL_write_ex(stream.ssl, stream.outgoing.data() + stream.written, want,
                      &written) ||
        written == 0) {
      return false;
    }
    stream.written += written;
    stream.flushed_bytes += written;
    if (max_bytes != 0) {
      budget -= written;
    }
  }
  if (stream.written == stream.outgoing.size() && !stream.outgoing.empty()) {
    stream.outgoing.clear();
    stream.written = 0;
  }
  return true;
}

void QuicConn::DriveStream(Stream &stream, bool control) {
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
      if (size == 0 || size > kMaxControlBytes) {
        stream.incoming.clear();
        return;
      }
      if (stream.incoming.size() < 4 + size) {
        return;
      }
      const std::string payload = stream.incoming.substr(4, size);
      stream.incoming.erase(0, 4 + size);
      HandleControl(payload);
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
    HandleMedia(stream);
  } else if (stream.kind == "AUDIO") {
    HandleRealtime(stream, 1);
  } else if (stream.kind == "VIDEO") {
    HandleRealtime(stream, 2);
  }
}

void QuicConn::HandleControl(const std::string &payload) {
  if (payload.rfind("HELLO\n", 0) == 0) {
    Identify(payload.substr(6));
    if (control_.ssl != nullptr && !outbound_ && control_.outgoing.empty()) {
      control_.outgoing = Frame("HELLO\n" + local_id_);
    }
    return;
  }
  if (!identified_) {
    return;
  }
  QuicEngine::GetInstance().DeliverMessage(payload);
}

void QuicConn::Identify(const std::string &account_id) {
  if (account_id.empty() || account_id == local_id_) {
    return;
  }
  account_id_ = account_id;
  identified_ = true;
}

void QuicConn::HandleMedia(Stream &stream) {
  if (!stream.media_started) {
    const auto kind_end = stream.incoming.find('\n');
    if (kind_end == std::string::npos) {
      return;
    }
    const auto name_end = stream.incoming.find('\n', kind_end + 1);
    if (name_end == std::string::npos) {
      return;
    }
    const auto size_end = stream.incoming.find('\n', name_end + 1);
    if (size_end == std::string::npos) {
      return;
    }
    const std::string size_text =
        stream.incoming.substr(name_end + 1, size_end - name_end - 1);
    if (size_text.empty() ||
        size_text.find_first_not_of("0123456789") != std::string::npos) {
      stream.incoming.clear();
      return;
    }
    const unsigned long long total = std::strtoull(size_text.c_str(), nullptr, 10);
    stream.media_kind = stream.incoming.substr(0, kind_end);
    stream.media_name =
        stream.incoming.substr(kind_end + 1, name_end - kind_end - 1);
    if (total == 0 || total > MaxMediaBytes(stream.media_kind)) {
      stream.incoming.clear();
      return;
    }
    stream.media_total = static_cast<std::uint32_t>(total);
    stream.media_payload_at = size_end + 1;
    stream.media_started = true;
    if (identified_) {
      QuicEngine::GetInstance().DeliverMediaProgress(
          account_id_, stream.media_kind, stream.media_name, 0,
          stream.media_total);
    }
  }

  std::uint32_t received = 0;
  if (stream.incoming.size() > stream.media_payload_at) {
    const std::size_t got = stream.incoming.size() - stream.media_payload_at;
    received = static_cast<std::uint32_t>(
        got > stream.media_total ? stream.media_total : got);
  }
  if (identified_ && received > 0) {
    QuicEngine::GetInstance().DeliverMediaProgress(
        account_id_, stream.media_kind, stream.media_name, received,
        stream.media_total);
  }

  if (SSL_get_stream_read_state(stream.ssl) != SSL_STREAM_STATE_FINISHED &&
      SSL_has_pending(stream.ssl)) {
    return;
  }
  char extra[1024];
  std::size_t n = 0;
  while (SSL_read_ex(stream.ssl, extra, sizeof(extra), &n) && n > 0) {
    stream.incoming.append(extra, n);
  }
  if (stream.incoming.size() > stream.media_payload_at) {
    const std::size_t got = stream.incoming.size() - stream.media_payload_at;
    received = static_cast<std::uint32_t>(
        got > stream.media_total ? stream.media_total : got);
    if (identified_ && received > 0) {
      QuicEngine::GetInstance().DeliverMediaProgress(
          account_id_, stream.media_kind, stream.media_name, received,
          stream.media_total);
    }
  }
  if (SSL_get_stream_read_state(stream.ssl) != SSL_STREAM_STATE_FINISHED &&
      SSL_get_stream_read_state(stream.ssl) != SSL_STREAM_STATE_CONN_CLOSED) {
    return;
  }
  if (stream.incoming.size() < stream.media_payload_at + stream.media_total) {
    LOG_ERROR("quic media incomplete {} {}", stream.media_name,
              stream.incoming.size());
    stream.incoming.clear();
    stream.media_started = false;
    return;
  }
  const std::string bytes =
      stream.incoming.substr(stream.media_payload_at, stream.media_total);
  if (identified_) {
    QuicEngine::GetInstance().DeliverMediaProgress(
        account_id_, stream.media_kind, stream.media_name, stream.media_total,
        stream.media_total);
    QuicEngine::GetInstance().DeliverMedia(account_id_, stream.media_kind,
                                           stream.media_name, bytes);
  }
  stream.incoming.clear();
  stream.media_started = false;
}

void QuicConn::HandleRealtime(Stream &stream, int kind) {
  while (stream.incoming.size() >= 4) {
    const std::uint32_t size = ReadBe32(stream.incoming.data());
    if (size == 0 || size > kMaxRealtimeBytes) {
      stream.incoming.clear();
      return;
    }
    if (stream.incoming.size() < 4 + size) {
      return;
    }
    if (identified_) {
      QuicEngine::GetInstance().DeliverStream(
          account_id_, kind,
          reinterpret_cast<const std::uint8_t *>(stream.incoming.data() + 4),
          size);
    }
    stream.incoming.erase(0, 4 + size);
  }
}

void QuicConn::Close() {
  std::unique_ptr<QuicUdpClient> udp;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (udp_ != nullptr) {
      udp_->SetHandler(nullptr);
    }
    SSL_free(control_.ssl);
    SSL_free(audio_.ssl);
    SSL_free(video_.ssl);
    for (auto &media : media_out_) {
      SSL_free(media.ssl);
    }
    for (auto &stream : incoming_) {
      SSL_free(stream.ssl);
    }
    SSL_free(ssl_);
    control_.ssl = nullptr;
    audio_.ssl = nullptr;
    video_.ssl = nullptr;
    ssl_ = nullptr;
    bio_ = nullptr;
    identified_ = false;
    handshake_done_ = false;
    closed_ = true;
    media_out_.clear();
    incoming_.clear();
    control_ = Stream{};
    audio_ = Stream{};
    video_ = Stream{};
    udp = std::move(udp_);
  }
}

struct QuicEngine::Impl {
  std::string client_id;
  SSL_CTX *client_ctx = nullptr;
  SSL_CTX *server_ctx = nullptr;
  SSL *listener = nullptr;
  BIO *listen_bio = nullptr;
  std::unique_ptr<QuicUdpClient> udp;
  unsigned short port = 0;

  std::mutex mu;
  std::function<void(const std::string &)> message_handler;
  std::function<void(const std::string &, const std::string &, const std::string &,
                     const std::string &)>
      media_handler;
  std::function<void(const std::string &, const std::string &, const std::string &,
                     std::uint32_t, std::uint32_t)>
      media_progress_handler;
  std::function<void(const std::string &, const std::string &, const std::string &,
                     std::uint32_t, std::uint32_t)>
      media_send_progress_handler;
  std::function<void(const std::string &, int, const std::uint8_t *, std::uint32_t)>
      stream_handler;
  std::function<void(std::shared_ptr<QuicConn>)> accept_handler;
  std::function<void()> pump_handler;
  std::set<std::string> wan_peers;
  std::set<std::string> tcp_wan_peers;

  std::thread worker;
  bool running = false;
  bool closing = false;

  void Pump();
  void AcceptListener();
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

void QuicEngine::Start(const std::string &client_id) {
  if (impl_->running) {
    return;
  }
  impl_->client_id = client_id;
  impl_->closing = false;

  impl_->client_ctx = SSL_CTX_new(OSSL_QUIC_client_method());
  impl_->server_ctx = SSL_CTX_new(OSSL_QUIC_server_method());
  if (impl_->client_ctx == nullptr || impl_->server_ctx == nullptr ||
      !MakeCert(impl_->server_ctx)) {
    Stop();
    throw std::runtime_error("quic context failed");
  }
  SSL_CTX_set_verify(impl_->client_ctx, SSL_VERIFY_NONE, nullptr);
  SSL_CTX_set_alpn_select_cb(impl_->server_ctx, SelectAlpn, nullptr);
  SSL_CTX_set_default_verify_paths(impl_->client_ctx);
  if (SSL_CTX_set_alpn_protos(impl_->client_ctx, kAlpn, sizeof(kAlpn)) != 0) {
    Stop();
    throw std::runtime_error("quic alpn failed");
  }

  impl_->udp = std::make_unique<QuicUdpClient>();
  bool bound = false;
  for (int attempt = 0; attempt < kMaxPort - kMinPort + 1; ++attempt) {
    try {
      impl_->udp->Start("", PickListenPort());
      bound = true;
      break;
    } catch (const std::exception &) {
      impl_->udp->Stop();
    }
  }
  if (!bound) {
    Stop();
    throw std::runtime_error("quic udp client bind failed");
  }
  impl_->port = impl_->udp->Port();
  impl_->udp->SetHandler([this](const std::string &ip, unsigned short port,
                                const std::string &bytes) {
    OnDatagram(ip, port, bytes);
  });

  impl_->listener = SSL_new_listener(impl_->server_ctx, 0);
  impl_->listen_bio = NewPunchBio();
  if (impl_->listener == nullptr || impl_->listen_bio == nullptr) {
    if (impl_->listen_bio != nullptr && impl_->listener == nullptr) {
      BIO_free(impl_->listen_bio);
      impl_->listen_bio = nullptr;
    }
    Stop();
    throw std::runtime_error("quic listen failed");
  }
  QuicUdpClient *udp = impl_->udp.get();
  SetPunchSend(impl_->listen_bio,
               [this, udp](const std::string &ip, unsigned short port,
                           const std::string &bytes) {
                 bool wan = false;
                 bool tcp_wan = false;
                 {
                   std::lock_guard<std::mutex> lock(impl_->mu);
                   const auto key = ip + ":" + std::to_string(port);
                   tcp_wan = impl_->tcp_wan_peers.count(key) != 0;
                   wan = impl_->wan_peers.count(key) != 0;
                 }
                 if (tcp_wan) {
                   TcpClient::GetInstance().PunchTo(ip, port, bytes);
                 } else if (wan) {
                   UdpClient::GetInstance().SendTo(ip, port, bytes);
                 } else {
                   udp->SendTo(ip, port, bytes);
                 }
               });
  SSL_set_bio(impl_->listener, impl_->listen_bio, impl_->listen_bio);
  if (!SSL_listen(impl_->listener) ||
      !SSL_set_blocking_mode(impl_->listener, 0)) {
    Stop();
    throw std::runtime_error("quic listen failed");
  }

  impl_->running = true;
  impl_->worker = std::thread([this] {
    while (!impl_->closing) {
      impl_->Pump();
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
  });
  LOG_INFO("quic listen {}", impl_->port);
}

void QuicEngine::Stop() {
  impl_->closing = true;
  if (impl_->worker.joinable()) {
    impl_->worker.join();
  }
  if (impl_->udp != nullptr) {
    impl_->udp->SetHandler(nullptr);
    impl_->udp->Stop();
    impl_->udp.reset();
  }
  SSL_free(impl_->listener);
  impl_->listener = nullptr;
  impl_->listen_bio = nullptr;
  SSL_CTX_free(impl_->client_ctx);
  SSL_CTX_free(impl_->server_ctx);
  impl_->client_ctx = nullptr;
  impl_->server_ctx = nullptr;
  impl_->running = false;
}

unsigned short QuicEngine::Port() const { return impl_->port; }

unsigned short QuicEngine::LanPort() const { return impl_->port; }

unsigned short QuicEngine::Ipv6Port() const { return impl_->port; }

SSL_CTX *QuicEngine::ClientCtx() const { return impl_->client_ctx; }

const std::string &QuicEngine::ClientId() const { return impl_->client_id; }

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

void QuicEngine::SetMediaProgressHandler(
    std::function<void(const std::string &, const std::string &,
                       const std::string &, std::uint32_t, std::uint32_t)>
        handler) {
  std::lock_guard<std::mutex> lock(impl_->mu);
  impl_->media_progress_handler = std::move(handler);
}

void QuicEngine::SetMediaSendProgressHandler(
    std::function<void(const std::string &, const std::string &,
                       const std::string &, std::uint32_t, std::uint32_t)>
        handler) {
  std::lock_guard<std::mutex> lock(impl_->mu);
  impl_->media_send_progress_handler = std::move(handler);
}

void QuicEngine::SetStreamHandler(
    std::function<void(const std::string &, int, const std::uint8_t *,
                       std::uint32_t)>
        handler) {
  std::lock_guard<std::mutex> lock(impl_->mu);
  impl_->stream_handler = std::move(handler);
}

void QuicEngine::SetAcceptHandler(
    std::function<void(std::shared_ptr<QuicConn>)> handler) {
  std::lock_guard<std::mutex> lock(impl_->mu);
  impl_->accept_handler = std::move(handler);
}

void QuicEngine::SetPumpHandler(std::function<void()> handler) {
  std::lock_guard<std::mutex> lock(impl_->mu);
  impl_->pump_handler = std::move(handler);
}

void QuicEngine::DeliverMessage(const std::string &payload) {
  std::function<void(const std::string &)> handler;
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    handler = impl_->message_handler;
  }
  if (handler) {
    handler(payload);
  }
}

void QuicEngine::DeliverMedia(const std::string &account_id,
                              const std::string &kind, const std::string &name,
                              const std::string &bytes) {
  std::function<void(const std::string &, const std::string &,
                     const std::string &, const std::string &)>
      handler;
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    handler = impl_->media_handler;
  }
  if (handler) {
    handler(account_id, kind, name, bytes);
  }
}

void QuicEngine::DeliverMediaProgress(const std::string &account_id,
                                      const std::string &kind,
                                      const std::string &name,
                                      std::uint32_t received,
                                      std::uint32_t total) {
  std::function<void(const std::string &, const std::string &,
                     const std::string &, std::uint32_t, std::uint32_t)>
      handler;
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    handler = impl_->media_progress_handler;
  }
  if (handler) {
    handler(account_id, kind, name, received, total);
  }
}

void QuicEngine::DeliverMediaSendProgress(const std::string &account_id,
                                          const std::string &kind,
                                          const std::string &name,
                                          std::uint32_t sent,
                                          std::uint32_t total) {
  std::function<void(const std::string &, const std::string &,
                     const std::string &, std::uint32_t, std::uint32_t)>
      handler;
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    handler = impl_->media_send_progress_handler;
  }
  if (handler) {
    handler(account_id, kind, name, sent, total);
  }
}

void QuicEngine::DeliverStream(const std::string &account_id, int kind,
                               const std::uint8_t *data, std::uint32_t size) {
  std::function<void(const std::string &, int, const std::uint8_t *,
                     std::uint32_t)>
      handler;
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    handler = impl_->stream_handler;
  }
  if (handler) {
    handler(account_id, kind, data, size);
  }
}

void QuicEngine::OnDatagram(const std::string &ip, unsigned short port,
                            const std::string &bytes) {
  if (impl_->listen_bio != nullptr) {
    PushPunch(impl_->listen_bio, ip, port, bytes);
  }
}

void QuicEngine::OnWanDatagram(const std::string &ip, unsigned short port,
                               const std::string &bytes) {
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    impl_->wan_peers.insert(ip + ":" + std::to_string(port));
  }
  OnDatagram(ip, port, bytes);
}

void QuicEngine::OnWanTcpDatagram(const std::string &ip, unsigned short port,
                                  const std::string &bytes) {
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    impl_->tcp_wan_peers.insert(ip + ":" + std::to_string(port));
  }
  OnDatagram(ip, port, bytes);
}

void QuicEngine::Impl::Pump() {
  if (listener != nullptr) {
    SSL_handle_events(listener);
    AcceptListener();
  }
  std::function<void()> handler;
  {
    std::lock_guard<std::mutex> lock(mu);
    handler = pump_handler;
  }
  if (handler) {
    handler();
  }
}

void QuicEngine::Impl::AcceptListener() {
  while (SSL *accepted =
             SSL_accept_connection(listener, SSL_ACCEPT_CONNECTION_NO_BLOCK)) {
    SSL_set_blocking_mode(accepted, 0);
    SSL_set_default_stream_mode(accepted, SSL_DEFAULT_STREAM_MODE_NONE);
    unsigned short peer_port = 0;
    const std::string peer_ip = PeerAddress(accepted, &peer_port);
    auto conn = std::make_shared<QuicConn>(client_id);
    std::string via = ClassifyVia(peer_ip);
    {
      std::lock_guard<std::mutex> lock(mu);
      if (tcp_wan_peers.count(peer_ip + ":" + std::to_string(peer_port)) != 0) {
        via = "TCP";
      }
    }
    conn->AttachAccepted(accepted, peer_ip, peer_port, via);
    std::function<void(std::shared_ptr<QuicConn>)> handler;
    {
      std::lock_guard<std::mutex> lock(mu);
      handler = accept_handler;
    }
    if (handler) {
      handler(std::move(conn));
    }
  }
}
