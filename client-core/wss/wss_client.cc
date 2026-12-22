#include "wss_client.h"

#include "udp_client.h"
#include "udp_server.h"
#include "codec.h"
#include "logger.h"

#include <boost/asio/ip/address_v6.hpp>
#include <boost/asio/ssl/host_name_verification.hpp>
#include <openssl/ssl.h>

#include <chrono>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#else
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif

namespace {

constexpr std::size_t kMaxMessageBytes = 64 * 1024 * 1024;
constexpr std::size_t kMaxIdBytes = 128;
constexpr auto kConnectTimeout = std::chrono::seconds(35);
constexpr auto kHeartbeatInterval = std::chrono::seconds(30);

std::int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

bool IsGlobalIpv6(const boost::asio::ip::address_v6 &address) {
  if (address.is_unspecified() || address.is_loopback() ||
      address.is_link_local() || address.is_multicast() ||
      address.is_v4_mapped()) {
    return false;
  }
  const auto bytes = address.to_bytes();
  return (bytes[0] & 0xe0) == 0x20;
}

boost::asio::ip::address_v6 FindGlobalIpv6() {
  boost::asio::ip::address_v6 best;
  int best_rank = 0;

#if defined(_WIN32)
  ULONG size = 15 * 1024;
  std::vector<unsigned char> buffer(size);
  auto *addresses = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buffer.data());
  const ULONG flags =
      GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
  ULONG result = GetAdaptersAddresses(AF_INET6, flags, nullptr, addresses, &size);
  if (result == ERROR_BUFFER_OVERFLOW) {
    buffer.resize(size);
    addresses = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buffer.data());
    result = GetAdaptersAddresses(AF_INET6, flags, nullptr, addresses, &size);
  }
  if (result != ERROR_SUCCESS) {
    return {};
  }
  for (auto *adapter = addresses; adapter != nullptr; adapter = adapter->Next) {
    if (adapter->OperStatus != IfOperStatusUp) {
      continue;
    }
    for (auto *unicast = adapter->FirstUnicastAddress; unicast != nullptr;
         unicast = unicast->Next) {
      if (unicast->Address.lpSockaddr == nullptr ||
          unicast->Address.lpSockaddr->sa_family != AF_INET6) {
        continue;
      }
      const auto *raw =
          reinterpret_cast<sockaddr_in6 *>(unicast->Address.lpSockaddr);
      boost::asio::ip::address_v6::bytes_type bytes{};
      std::memcpy(bytes.data(), &raw->sin6_addr, bytes.size());
      const auto ipv6 =
          boost::asio::ip::address_v6(bytes, raw->sin6_scope_id);
      if (!IsGlobalIpv6(ipv6)) {
        continue;
      }
      const int rank =
          unicast->SuffixOrigin == IpSuffixOriginRandom ? 1 : 2;
      if (rank > best_rank) {
        best = ipv6;
        best_rank = rank;
      }
    }
  }
#else
  ifaddrs *interfaces = nullptr;
  if (getifaddrs(&interfaces) != 0) {
    return {};
  }
  for (auto *item = interfaces; item != nullptr; item = item->ifa_next) {
    if (item->ifa_addr == nullptr || item->ifa_addr->sa_family != AF_INET6) {
      continue;
    }
    if ((item->ifa_flags & IFF_UP) == 0) {
      continue;
    }
    const auto *raw = reinterpret_cast<sockaddr_in6 *>(item->ifa_addr);
    boost::asio::ip::address_v6::bytes_type bytes{};
    std::memcpy(bytes.data(), &raw->sin6_addr, bytes.size());
    const auto ipv6 = boost::asio::ip::address_v6(bytes, raw->sin6_scope_id);
    if (!IsGlobalIpv6(ipv6)) {
      continue;
    }
    best = ipv6;
    best_rank = 2;
    break;
  }
  freeifaddrs(interfaces);
#endif

  if (best_rank == 0) {
    return {};
  }
  return best;
}

} // namespace

WssClient &WssClient::GetInstance() {
  static WssClient instance;
  return instance;
}

WssClient::WssClient()
    : ssl_ctx_(ssl::context::tls_client), resolver_(ioc_), ws_(ioc_, ssl_ctx_),
      timer_(ioc_) {
  ssl_ctx_.set_default_verify_paths();
  ssl_ctx_.set_verify_mode(ssl::verify_peer);
}

WssClient::~WssClient() { StopWorker(); }

void WssClient::StopWorker() {
  ioc_.stop();
  beast::error_code ec;
  auto &socket = beast::get_lowest_layer(ws_).socket();
  if (socket.is_open()) {
    socket.close(ec);
  }
  if (worker_.joinable()) {
    worker_.join();
  }
}

void WssClient::SetPublicAddress(const std::string& ip, unsigned short port) {
  std::lock_guard<std::mutex> lock(public_mu_);
  public_ip_ = ip;
  public_port_ = port;
}

void WssClient::SetPeerInfoHandler(std::function<void(const PeerInfo &info)> handler) {
  std::lock_guard<std::mutex> lock(business_mu_);
  peer_info_handler_ = std::move(handler);
}

PeerInfo WssClient::QueryPeer(const std::string& client_id) {
  if (!running_.load()) {
    throw std::runtime_error("not connected");
  }
  if (client_id.empty()) {
    throw std::runtime_error("invalid client id");
  }
  hybrid::p2p::PeerQuery query;
  query.set_client_id(client_id);
  const auto bytes = EncodeMessage(hybrid::p2p::MESSAGE_TYPE_PEER_QUERY, query);
  if (bytes.empty()) {
    throw std::runtime_error("encode peer query failed");
  }
  {
    std::lock_guard<std::mutex> lock(query_mu_);
    query_id_ = client_id;
    query_finished_ = false;
    query_info_ = {};
  }
  net::post(ioc_, [this, bytes] {
    if (closing_ || !logged_in_) {
      return;
    }
    Enqueue(bytes);
  });
  std::unique_lock<std::mutex> lock(query_mu_);
  if (!query_cv_.wait_for(lock, std::chrono::seconds(5), [this] { return query_finished_; })) {
    query_id_.clear();
    throw std::runtime_error("peer query timeout");
  }
  query_id_.clear();
  return query_info_;
}

void WssClient::CompleteLogin(bool ok, std::string error) {
  std::lock_guard<std::mutex> lock(login_mu_);
  if (login_finished_) {
    return;
  }
  login_ok_ = ok;
  login_error_ = std::move(error);
  login_finished_ = true;
  if (ok) {
    running_.store(true);
  }
  login_cv_.notify_one();
}

void WssClient::Fail(const std::string &reason) {
  if (!closing_) {
    closing_ = true;
    timer_.cancel();
    running_.store(false);
    if (!reason.empty()) {
      LOG_INFO("{} close: {}", remote_.empty() ? server_name_ : remote_,
               reason);
    }
    beast::error_code ec;
    auto &socket = beast::get_lowest_layer(ws_).socket();
    if (socket.is_open()) {
      socket.close(ec);
    }
  }
  CompleteLogin(false, reason.empty() ? "connection closed" : reason);
}

void WssClient::Start(const std::string &connect_host,
                   const std::string &server_name,
                   const std::string &client_id,
                   const std::string &display_name) {
  if (running_.load()) {
    return;
  }
  if (connect_host.empty() || server_name.empty() || client_id.empty() ||
      client_id.size() > kMaxIdBytes || display_name.size() > kMaxIdBytes) {
    throw std::runtime_error("invalid client id");
  }

  connect_host_ = connect_host;
  server_name_ = server_name;
  client_id_ = client_id;
  display_name_ = display_name;
  {
    std::lock_guard<std::mutex> lock(ipv6_mu_);
    const auto ipv6 = FindGlobalIpv6();
    if (ipv6.is_unspecified()) {
      ipv6_address_.clear();
      ipv6_port_ = 0;
      LOG_INFO("no global ipv6 address");
    } else {
      ipv6_address_ = ipv6.to_string();
      ipv6_port_ = UdpServer::GetInstance().Port();
      LOG_INFO("ipv6 address [{}]:{}", ipv6_address_, ipv6_port_);
    }
  }
  remote_.clear();
  closing_ = false;
  logged_in_ = false;
  writing_ = false;
  queue_.clear();
  buffer_.consume(buffer_.size());
  {
    std::lock_guard<std::mutex> lock(login_mu_);
    login_finished_ = false;
    login_ok_ = false;
    login_error_.clear();
  }

  ioc_.restart();
  DoResolve();
  worker_ = std::thread([this] { ioc_.run(); });

  bool ok = false;
  std::string error = "login timeout";
  {
    std::unique_lock<std::mutex> lock(login_mu_);
    login_cv_.wait_for(lock, kConnectTimeout,
                       [this] { return login_finished_; });
    ok = login_finished_ && login_ok_;
    if (!login_error_.empty()) {
      error = login_error_;
    }
  }
  if (!ok || !running_.load()) {
    StopWorker();
    throw std::runtime_error(error);
  }
}

void WssClient::DoResolve() {
  resolver_.async_resolve(connect_host_, std::to_string(port_),
                          beast::bind_front_handler(&WssClient::OnResolve, this));
}

void WssClient::OnResolve(beast::error_code ec,
                        tcp::resolver::results_type results) {
  if (ec) {
    Fail(ec.message());
    return;
  }
  beast::get_lowest_layer(ws_).expires_after(std::chrono::seconds(30));
  beast::get_lowest_layer(ws_).async_connect(
      results, beast::bind_front_handler(&WssClient::OnConnect, this));
}

void WssClient::OnConnect(beast::error_code ec,
                        tcp::resolver::results_type::endpoint_type endpoint) {
  if (ec) {
    Fail(ec.message());
    return;
  }
  remote_ =
      endpoint.address().to_string() + ":" + std::to_string(endpoint.port());
  if (!SSL_set_tlsext_host_name(ws_.next_layer().native_handle(),
                                server_name_.c_str())) {
    Fail("sni failed");
    return;
  }
  ws_.next_layer().set_verify_callback(
      ssl::host_name_verification(server_name_));
  beast::get_lowest_layer(ws_).expires_after(std::chrono::seconds(30));
  ws_.next_layer().async_handshake(
      ssl::stream_base::client,
      beast::bind_front_handler(&WssClient::OnSslHandshake, this));
}

void WssClient::OnSslHandshake(beast::error_code ec) {
  if (ec) {
    Fail(ec.message());
    return;
  }
  beast::get_lowest_layer(ws_).expires_never();

  websocket::stream_base::timeout timeout;
  timeout.handshake_timeout = std::chrono::seconds(30);
  timeout.idle_timeout = websocket::stream_base::none();
  timeout.keep_alive_pings = false;
  ws_.set_option(timeout);
  ws_.read_message_max(kMaxMessageBytes);

  ws_.async_handshake(server_name_, "/ws",
                      beast::bind_front_handler(&WssClient::OnHandshake, this));
}

void WssClient::OnHandshake(beast::error_code ec) {
  if (ec) {
    Fail(ec.message());
    return;
  }

  hybrid::p2p::Login login;
  login.set_client_id(client_id_);
  login.set_display_name(display_name_);
  const auto bytes = EncodeMessage(hybrid::p2p::MESSAGE_TYPE_LOGIN, login);
  if (bytes.empty()) {
    Fail("encode login failed");
    return;
  }
  Enqueue(bytes);
  DoRead();
}

void WssClient::DoRead() {
  ws_.async_read(buffer_, beast::bind_front_handler(&WssClient::OnRead, this));
}

void WssClient::OnRead(beast::error_code ec, std::size_t) {
  if (closing_) {
    return;
  }
  if (ec) {
    if (ec != websocket::error::closed && ec != net::error::operation_aborted) {
      LOG_INFO("{} read: {}", remote_, ec.message());
    }
    Fail("connection closed");
    return;
  }
  if (ws_.got_text()) {
    Fail("binary frames only");
    return;
  }

  const auto data = buffer_.data();
  HandleMessage(static_cast<const char *>(data.data()), data.size());
  buffer_.consume(buffer_.size());
  if (!closing_) {
    DoRead();
  }
}

void WssClient::HandleMessage(const char *data, std::size_t size) {
  if (size > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
    Fail("message too large");
    return;
  }

  hybrid::p2p::Envelope envelope;
  if (!envelope.ParseFromArray(data, static_cast<int>(size))) {
    Fail("invalid protobuf");
    return;
  }

  switch (envelope.type()) {
  case hybrid::p2p::MESSAGE_TYPE_LOGIN_ACK: {
    if (logged_in_) {
      Fail("duplicate login ack");
      return;
    }
    hybrid::p2p::LoginAck ack;
    if (!ack.ParseFromString(envelope.payload()) || !ack.accepted()) {
      Fail(ack.message().empty() ? "login rejected" : ack.message());
      return;
    }
    const auto udp_port = ack.udp_port();
    if (udp_port == 0 || udp_port > 65535) {
      Fail("missing udp port");
      return;
    }
    UdpClient::GetInstance().SetPort(static_cast<unsigned short>(udp_port));
    logged_in_ = true;
    LOG_INFO("{} login: {}", remote_, client_id_);
    ArmHeartbeat();
    CompleteLogin(true, {});
    return;
  }
  case hybrid::p2p::MESSAGE_TYPE_HEARTBEAT_ACK: {
    if (!logged_in_) {
      Fail("login required");
      return;
    }
    hybrid::p2p::HeartbeatAck ack;
    if (!ack.ParseFromString(envelope.payload())) {
      Fail("invalid heartbeat ack");
      return;
    }
    return;
  }
  case hybrid::p2p::MESSAGE_TYPE_ERROR: {
    hybrid::p2p::Error error;
    if (!error.ParseFromString(envelope.payload()) || error.message().empty()) {
      Fail("invalid error");
      return;
    }
    LOG_INFO("{} error: {}", remote_, error.message());
    Fail(error.message());
    return;
  }
  case hybrid::p2p::MESSAGE_TYPE_PEER_INFO: {
    if (!logged_in_) {
      Fail("login required");
      return;
    }
    hybrid::p2p::PeerInfo incoming;
    if (!incoming.ParseFromString(envelope.payload()) || incoming.client_id().empty()) {
      Fail("invalid peer info");
      return;
    }
    PeerInfo info;
    info.client_id = incoming.client_id();
    info.online = incoming.online();
    info.ipv4 = incoming.ipv4();
    info.ipv4_port = incoming.ipv4_port() <= 65535
                         ? static_cast<unsigned short>(incoming.ipv4_port())
                         : 0;
    info.ipv6 = incoming.ipv6();
    info.ipv6_port = incoming.ipv6_port() <= 65535
                         ? static_cast<unsigned short>(incoming.ipv6_port())
                         : 0;
    {
      std::lock_guard<std::mutex> lock(query_mu_);
      if (!query_id_.empty() && query_id_ == info.client_id) {
        query_info_ = info;
        query_finished_ = true;
        query_cv_.notify_one();
      }
    }
    std::function<void(const PeerInfo &)> handler;
    {
      std::lock_guard<std::mutex> lock(business_mu_);
      handler = peer_info_handler_;
    }
    if (handler) {
      handler(info);
    }
    return;
  }
  default:
    Fail("unsupported message");
    return;
  }
}

void WssClient::Enqueue(std::string message) {
  queue_.push_back(std::move(message));
  if (!writing_) {
    StartWrite();
  }
}

void WssClient::StartWrite() {
  writing_ = true;
  ws_.binary(true);
  ws_.async_write(net::buffer(queue_.front()),
                  beast::bind_front_handler(&WssClient::OnWrite, this));
}

void WssClient::OnWrite(beast::error_code ec, std::size_t) {
  if (ec) {
    if (ec != net::error::operation_aborted) {
      LOG_INFO("{} write: {}", remote_, ec.message());
      Fail("write failed");
    }
    return;
  }

  queue_.pop_front();
  if (!queue_.empty()) {
    StartWrite();
    return;
  }
  writing_ = false;
}

void WssClient::ArmHeartbeat() {
  if (closing_) {
    return;
  }
  timer_.expires_after(kHeartbeatInterval);
  timer_.async_wait(beast::bind_front_handler(&WssClient::OnHeartbeat, this));
}

void WssClient::OnHeartbeat(beast::error_code ec) {
  if (ec || closing_ || !logged_in_) {
    return;
  }
  std::string public_ip;
  unsigned short public_port = 0;
  {
    std::lock_guard<std::mutex> lock(public_mu_);
    public_ip = public_ip_;
    public_port = public_port_;
  }
  std::string ipv6_address;
  unsigned short ipv6_port = 0;
  {
    std::lock_guard<std::mutex> lock(ipv6_mu_);
    ipv6_address = ipv6_address_;
    ipv6_port = ipv6_port_;
  }
  hybrid::p2p::Heartbeat heartbeat;
  heartbeat.set_client_time_ms(NowMs());
  heartbeat.set_public_ip(public_ip);
  heartbeat.set_public_port(public_port);
  heartbeat.set_ipv6(ipv6_address);
  heartbeat.set_ipv6_port(ipv6_port);
  const auto bytes =
      EncodeMessage(hybrid::p2p::MESSAGE_TYPE_HEARTBEAT, heartbeat);
  if (bytes.empty()) {
    Fail("encode heartbeat failed");
    return;
  }
  LOG_INFO("{} heartbeat {}:{} [{}]:{}", client_id_, public_ip, public_port, ipv6_address, ipv6_port);
  Enqueue(bytes);
  ArmHeartbeat();
}
