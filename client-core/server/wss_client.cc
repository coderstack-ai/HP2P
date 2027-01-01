#include "wss_client.h"

#include "udp_client.h"
#include "tcp_client.h"
#include "logger.h"
#include "ws/ws.pb.h"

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
#include <wincrypt.h>
#else
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif

#if defined(__ANDROID__)
#include <dirent.h>
#include <openssl/err.h>
#include <openssl/pem.h>
#endif

std::int64_t WssClient::NowMs() const {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

bool WssClient::IsGlobalIpv6(const boost::asio::ip::address_v6 &address) const {
  if (address.is_unspecified() || address.is_loopback() ||
      address.is_link_local() || address.is_multicast() ||
      address.is_v4_mapped()) {
    return false;
  }
  const auto bytes = address.to_bytes();
  return (bytes[0] & 0xe0) == 0x20;
}

boost::asio::ip::address_v6 WssClient::FindGlobalIpv6() const {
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

void WssClient::LoadVerifyCerts() {
#if defined(_WIN32)
  HCERTSTORE store = CertOpenSystemStoreW(0, L"ROOT");
  if (store == nullptr) {
    return;
  }
  X509_STORE *certs = SSL_CTX_get_cert_store(ssl_ctx_.native_handle());
  PCCERT_CONTEXT item = nullptr;
  while ((item = CertEnumCertificatesInStore(store, item)) != nullptr) {
    const unsigned char *encoded = item->pbCertEncoded;
    X509 *cert = d2i_X509(nullptr, &encoded, static_cast<long>(item->cbCertEncoded));
    if (cert == nullptr) {
      continue;
    }
    X509_STORE_add_cert(certs, cert);
    X509_free(cert);
  }
  CertCloseStore(store, 0);
#elif defined(__ANDROID__)
  X509_STORE *certs = SSL_CTX_get_cert_store(ssl_ctx_.native_handle());
  const char *directories[] = {
      "/apex/com.android.conscrypt/cacerts",
      "/system/etc/security/cacerts",
  };
  int loaded = 0;
  for (const char *directory : directories) {
    DIR *dir = opendir(directory);
    if (dir == nullptr) {
      continue;
    }
    while (dirent *entry = readdir(dir)) {
      if (entry->d_name[0] == '.') {
        continue;
      }
      const std::string path =
          std::string(directory) + "/" + entry->d_name;
      FILE *file = fopen(path.c_str(), "rb");
      if (file == nullptr) {
        continue;
      }
      X509 *cert = PEM_read_X509(file, nullptr, nullptr, nullptr);
      fclose(file);
      if (cert == nullptr) {
        ERR_clear_error();
        continue;
      }
      if (X509_STORE_add_cert(certs, cert) == 1) {
        ++loaded;
      } else {
        ERR_clear_error();
      }
      X509_free(cert);
    }
    closedir(dir);
  }
  LOG_INFO("loaded android system CA certificates: {}", loaded);
#else
  int loaded = 0;
  const char *files[] = {
      "/etc/ssl/certs/ca-certificates.crt",
      "/etc/pki/tls/certs/ca-bundle.crt",
      "/etc/ssl/ca-bundle.pem",
      "/etc/pki/tls/cacert.pem",
      "/etc/ssl/cert.pem",
  };
  for (const char *file : files) {
    boost::system::error_code ec;
    ssl_ctx_.load_verify_file(file, ec);
    if (!ec) {
      ++loaded;
      LOG_INFO("loaded linux CA file: {}", file);
    }
  }
  boost::system::error_code path_ec;
  ssl_ctx_.add_verify_path("/etc/ssl/certs", path_ec);
  if (!path_ec) {
    ++loaded;
    LOG_INFO("loaded linux CA path: /etc/ssl/certs");
  }
  if (loaded == 0) {
    LOG_ERROR("linux system CA certificates not found");
  }
#endif
}

WssClient &WssClient::GetInstance() {
  static WssClient instance;
  return instance;
}

WssClient::WssClient()
    : ssl_ctx_(ssl::context::tls_client), resolver_(ioc_), timer_(ioc_) {
  ssl_ctx_.set_default_verify_paths();
  LoadVerifyCerts();
  ssl_ctx_.set_verify_mode(ssl::verify_peer);
  ResetStream();
  Start();
}

WssClient::~WssClient() { StopWorker(); }

void WssClient::Start() {
  if (worker_.joinable()) {
    return;
  }
  stopping_.store(false);
  closing_.store(false);
  loop_started_.store(false);
  host_applied_.store(false);
  running_.store(false);
  logged_in_.store(false);
  writing_ = false;
  queue_.clear();
  ResetStream();
  ioc_.restart();
  work_ = std::make_unique<boost::asio::executor_work_guard<boost::asio::io_context::executor_type>>(
      ioc_.get_executor());
  worker_ = std::thread([this] { Run(); });
  heartbeat_worker_ = std::thread([this] { RunHeartbeat(); });
}

void WssClient::Shutdown() { StopWorker(); }

void WssClient::Run() {
  {
    std::unique_lock<std::mutex> lock(settings_mu_);
    ready_cv_.wait(lock, [this] {
      return stopping_.load() || (!connect_host_.empty() && !server_name_.empty());
    });
    if (stopping_.load()) {
      return;
    }
  }
  loop_started_.store(true);
  BeginConnect();
  host_applied_.store(true);
  ioc_.run();
}

void WssClient::ResetStream() {
  ws_ = std::make_unique<websocket::stream<beast::ssl_stream<beast::tcp_stream>>>(
      ioc_, ssl_ctx_);
}

void WssClient::StopWorker() {
  stopping_.store(true);
  closing_.store(true);
  SetLoggedIn(false);
  running_.store(false);
  ready_cv_.notify_all();
  peer_cv_.notify_all();
  work_.reset();
  ioc_.stop();
  beast::error_code ec;
  timer_.cancel();
  if (ws_) {
    auto &socket = beast::get_lowest_layer(*ws_).socket();
    if (socket.is_open()) {
      socket.close(ec);
    }
  }
  if (heartbeat_worker_.joinable()) {
    heartbeat_worker_.join();
  }
  if (worker_.joinable()) {
    worker_.join();
  }
}

void WssClient::SetPublicAddress(const std::string& ip, unsigned short port) {
  bool changed = false;
  {
    std::lock_guard<std::mutex> lock(public_mu_);
    changed = public_ip_ != ip || public_port_ != port;
    public_ip_ = ip;
    public_port_ = port;
  }
  if (changed) {
    ReportAddress();
  }
}

void WssClient::SetPublicTcpAddress(const std::string &ip, unsigned short port) {
  bool changed = false;
  {
    std::lock_guard<std::mutex> lock(public_mu_);
    changed = public_tcp_ip_ != ip || public_tcp_port_ != port;
    public_tcp_ip_ = ip;
    public_tcp_port_ = port;
  }
  if (changed) {
    ReportAddress();
  }
}

bool WssClient::GetPublicTcpAddress(std::string *ip, unsigned short *port) const {
  std::lock_guard<std::mutex> lock(public_mu_);
  if (public_tcp_ip_.empty() || public_tcp_port_ == 0) {
    return false;
  }
  if (ip != nullptr) {
    *ip = public_tcp_ip_;
  }
  if (port != nullptr) {
    *port = public_tcp_port_;
  }
  return true;
}

bool WssClient::GetPublicAddress(std::string *ip, unsigned short *port) const {
  std::lock_guard<std::mutex> lock(public_mu_);
  if (public_ip_.empty() || public_port_ == 0) {
    return false;
  }
  if (ip != nullptr) {
    *ip = public_ip_;
  }
  if (port != nullptr) {
    *port = public_port_;
  }
  return true;
}

void WssClient::ReportAddress() {
  if (stopping_.load() || !logged_in_.load()) {
    return;
  }
  net::post(ioc_, [this] { SendHeartbeat(); });
}

void WssClient::SetLanPort(unsigned short port) {
  bool changed = false;
  {
    std::lock_guard<std::mutex> lock(ipv6_mu_);
    changed = lan_port_ != port;
    lan_port_ = port;
  }
  if (changed) {
    ReportAddress();
  }
}

bool WssClient::IsLoggedIn() const { return logged_in_.load(); }

std::string WssClient::GetLoginError() const {
  std::lock_guard<std::mutex> lock(login_error_mu_);
  return login_error_;
}

void WssClient::SetPunchHandler(std::function<void(const PeerInfo &info)> handler) {
  std::lock_guard<std::mutex> lock(peer_mu_);
  punch_handler_ = std::move(handler);
}

void WssClient::RequestPunch(const std::string &client_id) {
  if (client_id.empty() || !logged_in_.load() || stopping_.load()) {
    return;
  }
  net::post(ioc_, [this, client_id] {
    if (closing_.load() || !logged_in_.load()) {
      return;
    }
    hybrid::p2p::PunchRequest request;
    request.set_client_id(client_id);
    const auto bytes =
        EncodeMessage(hybrid::p2p::MESSAGE_TYPE_PUNCH_REQUEST, request);
    if (bytes.empty()) {
      return;
    }
    LOG_INFO("punch request {}", client_id);
    Enqueue(bytes);
  });
}

bool WssClient::QueryPeer(const std::string &client_id, PeerInfo *info) {
  if (info == nullptr || client_id.empty() || !logged_in_.load() ||
      stopping_.load()) {
    return false;
  }
  {
    std::lock_guard<std::mutex> lock(peer_mu_);
    peer_query_id_ = client_id;
    peer_info_ = PeerInfo{};
    peer_waiting_ = true;
    peer_ready_ = false;
  }
  net::post(ioc_, [this, client_id] {
    if (closing_.load() || !logged_in_.load()) {
      std::lock_guard<std::mutex> lock(peer_mu_);
      peer_waiting_ = false;
      peer_ready_ = true;
      peer_cv_.notify_all();
      return;
    }
    hybrid::p2p::PeerQuery query;
    query.set_client_id(client_id);
    const auto bytes =
        EncodeMessage(hybrid::p2p::MESSAGE_TYPE_PEER_QUERY, query);
    if (bytes.empty()) {
      std::lock_guard<std::mutex> lock(peer_mu_);
      peer_waiting_ = false;
      peer_ready_ = true;
      peer_cv_.notify_all();
      return;
    }
    LOG_INFO("peer query {}", client_id);
    Enqueue(bytes);
  });
  std::unique_lock<std::mutex> lock(peer_mu_);
  const bool ready = peer_cv_.wait_for(lock, std::chrono::seconds(3), [this] {
    return peer_ready_ || stopping_.load() || !logged_in_.load();
  });
  peer_waiting_ = false;
  if (!ready || !peer_ready_ || peer_info_.client_id != client_id) {
    LOG_ERROR("peer query timeout {}", client_id);
    return false;
  }
  *info = peer_info_;
  return true;
}

void WssClient::Fail(const std::string &reason) {
  if (stopping_.load()) {
    return;
  }
  if (!closing_.exchange(true)) {
    timer_.cancel();
    running_.store(false);
    SetLoggedIn(false);
    writing_ = false;
    queue_.clear();
    peer_cv_.notify_all();
    {
      std::lock_guard<std::mutex> lock(login_error_mu_);
      login_error_ = reason.empty() ? "connection closed" : reason;
    }
    if (!reason.empty()) {
      std::string name;
      {
        std::lock_guard<std::mutex> lock(settings_mu_);
        name = server_name_;
      }
      LOG_INFO("{} close: {}", remote_.empty() ? name : remote_, reason);
    }
    beast::error_code ec;
    if (ws_) {
      auto &socket = beast::get_lowest_layer(*ws_).socket();
      if (socket.is_open()) {
        socket.close(ec);
      }
    }
    ArmReconnect();
  }
}

void WssClient::ArmReconnect() {
  if (stopping_.load()) {
    return;
  }
  std::string name;
  {
    std::lock_guard<std::mutex> lock(settings_mu_);
    name = server_name_;
  }
  LOG_INFO("{} reconnect after {}s", name, reconnect_interval_.count());
  timer_.expires_after(reconnect_interval_);
  timer_.async_wait(beast::bind_front_handler(&WssClient::OnReconnect, this));
}

void WssClient::OnReconnect(beast::error_code ec) {
  if (ec || stopping_.load()) {
    return;
  }
  BeginConnect();
}

void WssClient::BeginConnect() {
  closing_.store(false);
  SetLoggedIn(false);
  writing_ = false;
  queue_.clear();
  buffer_.consume(buffer_.size());
  remote_.clear();
  {
    std::lock_guard<std::mutex> lock(ipv6_mu_);
    const auto ipv6 = FindGlobalIpv6();
    if (ipv6.is_unspecified()) {
      ipv6_address_.clear();
    } else {
      ipv6_address_ = ipv6.to_string();
    }
  }
  ResetStream();
  DoResolve();
}

void WssClient::Restart() {
  if (stopping_.load()) {
    return;
  }
  closing_.store(true);
  timer_.cancel();
  SetLoggedIn(false);
  running_.store(false);
  writing_ = false;
  queue_.clear();
  beast::error_code ec;
  if (ws_) {
    auto &socket = beast::get_lowest_layer(*ws_).socket();
    if (socket.is_open()) {
      socket.close(ec);
    }
  }
  LOG_INFO("wss reconnect with new host");
  BeginConnect();
}

void WssClient::SetHost(const std::string &connect_host, const std::string &server_name) {
  if (connect_host.empty() || server_name.empty()) {
    throw std::runtime_error("invalid wss host");
  }
  {
    std::lock_guard<std::mutex> lock(settings_mu_);
    connect_host_ = connect_host;
    server_name_ = server_name;
  }
  ready_cv_.notify_all();
  if (host_applied_.load() && !stopping_.load()) {
    boost::asio::post(ioc_, [this] { Restart(); });
  }
}

void WssClient::SetClient(const std::string &client_id, const std::string &client_name) {
  if (client_id.empty() || client_id.size() > max_id_bytes_ ||
      client_name.size() > max_id_bytes_) {
    throw std::runtime_error("invalid client id");
  }
  std::lock_guard<std::mutex> lock(settings_mu_);
  client_id_ = client_id;
  display_name_ = client_name;
}

void WssClient::DoResolve() {
  std::string connect_host;
  {
    std::lock_guard<std::mutex> lock(settings_mu_);
    connect_host = connect_host_;
  }
  resolver_.async_resolve(connect_host, std::to_string(port_),
                          beast::bind_front_handler(&WssClient::OnResolve, this));
}

void WssClient::OnResolve(beast::error_code ec,
                        tcp::resolver::results_type results) {
  if (closing_.load()) {
    return;
  }
  if (ec) {
    Fail(ec.message());
    return;
  }
  beast::get_lowest_layer(*ws_).expires_after(std::chrono::seconds(30));
  beast::get_lowest_layer(*ws_).async_connect(
      results, beast::bind_front_handler(&WssClient::OnConnect, this));
}

void WssClient::OnConnect(beast::error_code ec,
                        tcp::resolver::results_type::endpoint_type endpoint) {
  if (closing_.load()) {
    return;
  }
  if (ec) {
    Fail(ec.message());
    return;
  }
  remote_ =
      endpoint.address().to_string() + ":" + std::to_string(endpoint.port());
  std::string server_name;
  {
    std::lock_guard<std::mutex> lock(settings_mu_);
    server_name = server_name_;
  }
  if (!SSL_set_tlsext_host_name(ws_->next_layer().native_handle(),
                                server_name.c_str())) {
    Fail("sni failed");
    return;
  }
  ws_->next_layer().set_verify_callback(
      ssl::host_name_verification(server_name));
  beast::get_lowest_layer(*ws_).expires_after(std::chrono::seconds(30));
  ws_->next_layer().async_handshake(
      ssl::stream_base::client,
      beast::bind_front_handler(&WssClient::OnSslHandshake, this));
}

void WssClient::OnSslHandshake(beast::error_code ec) {
  if (closing_.load()) {
    return;
  }
  if (ec) {
    Fail(ec.message());
    return;
  }
  beast::get_lowest_layer(*ws_).expires_never();

  websocket::stream_base::timeout timeout;
  timeout.handshake_timeout = std::chrono::seconds(30);
  timeout.idle_timeout = websocket::stream_base::none();
  timeout.keep_alive_pings = false;
  ws_->set_option(timeout);
  ws_->read_message_max(max_message_bytes_);

  std::string server_name;
  {
    std::lock_guard<std::mutex> lock(settings_mu_);
    server_name = server_name_;
  }
  ws_->async_handshake(server_name, "/ws",
                       beast::bind_front_handler(&WssClient::OnHandshake, this));
}

void WssClient::OnHandshake(beast::error_code ec) {
  if (closing_.load()) {
    return;
  }
  if (ec) {
    Fail(ec.message());
    return;
  }

  std::string client_id;
  std::string display_name;
  {
    std::lock_guard<std::mutex> lock(settings_mu_);
    client_id = client_id_;
    display_name = display_name_;
  }
  hybrid::p2p::Login login;
  login.set_client_id(client_id);
  login.set_display_name(display_name);
  const auto bytes = EncodeMessage(hybrid::p2p::MESSAGE_TYPE_LOGIN, login);
  if (bytes.empty()) {
    Fail("encode login failed");
    return;
  }
  Enqueue(bytes);
  DoRead();
}

void WssClient::DoRead() {
  ws_->async_read(buffer_, beast::bind_front_handler(&WssClient::OnRead, this));
}

void WssClient::OnRead(beast::error_code ec, std::size_t) {
  if (closing_.load()) {
    return;
  }
  if (ec) {
    if (ec != websocket::error::closed && ec != net::error::operation_aborted) {
      LOG_INFO("{} read: {}", remote_, ec.message());
    }
    Fail("connection closed");
    return;
  }
  if (ws_->got_text()) {
    Fail("binary frames only");
    return;
  }

  const auto data = buffer_.data();
  HandleMessage(static_cast<const char *>(data.data()), data.size());
  buffer_.consume(buffer_.size());
  if (!closing_.load()) {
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
    if (logged_in_.load()) {
      Fail("duplicate login ack");
      return;
    }
    hybrid::p2p::LoginAck ack;
    if (!ack.ParseFromString(envelope.payload()) || !ack.accepted()) {
      Fail(ack.message().empty() ? "login rejected" : ack.message());
      return;
    }
    const auto port = ack.port();
    if (port == 0 || port > 65535) {
      Fail("missing port");
      return;
    }
    std::string host = ack.host();
    if (host.empty()) {
      std::lock_guard<std::mutex> lock(settings_mu_);
      host = connect_host_;
    }
    if (host.empty()) {
      Fail("missing host");
      return;
    }
    UdpClient::GetInstance().SetServerHostPort(host, static_cast<unsigned short>(port));
    TcpClient::GetInstance().SetServerHostPort(host, static_cast<unsigned short>(port));
    SetLoggedIn(true);
    running_.store(true);
    {
      std::lock_guard<std::mutex> lock(login_error_mu_);
      login_error_.clear();
    }
    std::string client_id;
    {
      std::lock_guard<std::mutex> lock(settings_mu_);
      client_id = client_id_;
    }
    LOG_INFO("{} login: {}", remote_, client_id);
    return;
  }
  case hybrid::p2p::MESSAGE_TYPE_HEARTBEAT_ACK: {
    if (!logged_in_.load()) {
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
    if (!logged_in_.load()) {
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
    info.ipv4 = incoming.public_udp_ipv4();
    info.ipv4_port = incoming.public_udp_port() <= 65535
                         ? static_cast<unsigned short>(incoming.public_udp_port())
                         : 0;
    info.ipv6 = incoming.public_ipv6();
    info.ipv6_port = incoming.public_ipv6_port() <= 65535
                         ? static_cast<unsigned short>(incoming.public_ipv6_port())
                         : 0;
    info.tcp_ip = incoming.public_tcp_ipv4();
    info.tcp_port = incoming.public_tcp_port() <= 65535
                        ? static_cast<unsigned short>(incoming.public_tcp_port())
                        : 0;
    LOG_INFO("peer info {} online={} udp {}:{} tcp {}:{} [{}]:{}", info.client_id, info.online,
             info.ipv4, info.ipv4_port, info.tcp_ip, info.tcp_port, info.ipv6, info.ipv6_port);
    {
      std::lock_guard<std::mutex> lock(peer_mu_);
      if (peer_waiting_ && peer_query_id_ == info.client_id) {
        peer_info_ = info;
        peer_ready_ = true;
        peer_waiting_ = false;
        peer_cv_.notify_all();
      }
    }
    return;
  }
  case hybrid::p2p::MESSAGE_TYPE_PUNCH_NOTIFY: {
    if (!logged_in_.load()) {
      Fail("login required");
      return;
    }
    hybrid::p2p::PunchNotify incoming;
    if (!incoming.ParseFromString(envelope.payload()) || incoming.client_id().empty()) {
      Fail("invalid punch notify");
      return;
    }
    PeerInfo info;
    info.client_id = incoming.client_id();
    info.online = true;
    info.ipv4 = incoming.public_udp_ipv4();
    info.ipv4_port = incoming.public_udp_port() <= 65535
                         ? static_cast<unsigned short>(incoming.public_udp_port())
                         : 0;
    info.tcp_ip = incoming.public_tcp_ipv4();
    info.tcp_port = incoming.public_tcp_port() <= 65535
                        ? static_cast<unsigned short>(incoming.public_tcp_port())
                        : 0;
    LOG_INFO("punch notify {} udp {}:{} tcp {}:{}", info.client_id, info.ipv4, info.ipv4_port, info.tcp_ip, info.tcp_port);
    std::function<void(const PeerInfo &)> handler;
    {
      std::lock_guard<std::mutex> lock(peer_mu_);
      handler = punch_handler_;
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
  ws_->binary(true);
  ws_->async_write(net::buffer(queue_.front()),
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

void WssClient::SendHeartbeat() {
  if (closing_.load() || !logged_in_.load()) {
    return;
  }
  std::string public_ip;
  std::string public_tcp_ip;
  unsigned short public_port = 0;
  unsigned short public_tcp_port = 0;
  {
    std::lock_guard<std::mutex> lock(public_mu_);
    public_ip = public_ip_;
    public_port = public_port_;
    public_tcp_ip = public_tcp_ip_;
    public_tcp_port = public_tcp_port_;
  }
  std::string ipv6_address;
  unsigned short ipv6_port = 0;
  {
    std::lock_guard<std::mutex> lock(ipv6_mu_);
    ipv6_address = ipv6_address_;
    ipv6_port = lan_port_;
  }
  hybrid::p2p::Heartbeat heartbeat;
  heartbeat.set_client_time_ms(NowMs());
  heartbeat.set_public_udp_ip(public_ip);
  heartbeat.set_public_udp_port(public_port);
  heartbeat.set_public_tcp_ip(public_tcp_ip);
  heartbeat.set_public_tcp_port(public_tcp_port);
  heartbeat.set_ipv6(ipv6_address);
  heartbeat.set_ipv6_port(ipv6_port);
  const auto bytes =
      EncodeMessage(hybrid::p2p::MESSAGE_TYPE_HEARTBEAT, heartbeat);
  if (bytes.empty()) {
    Fail("encode heartbeat failed");
    return;
  }
  std::string client_id;
  {
    std::lock_guard<std::mutex> lock(settings_mu_);
    client_id = client_id_;
  }
  LOG_INFO("{} heartbeat udp {}:{} tcp {}:{} ipv6 [{}]:{}", client_id, public_ip, public_port, public_tcp_ip, public_tcp_port, ipv6_address, ipv6_port);
  Enqueue(bytes);
}

void WssClient::SetLoggedIn(bool logged_in) {
  {
    std::lock_guard<std::mutex> lock(heartbeat_mu_);
    logged_in_.store(logged_in);
  }
  heartbeat_cv_.notify_all();
}

void WssClient::RunHeartbeat() {
  while (!stopping_.load()) {
    {
      std::unique_lock<std::mutex> lock(heartbeat_mu_);
      heartbeat_cv_.wait(lock, [this] { return stopping_.load() || logged_in_.load(); });
    }
    if (stopping_.load()) {
      return;
    }
    while (!stopping_.load() && logged_in_.load()) {
      const auto next = std::chrono::steady_clock::now() + heartbeat_interval_;
      net::post(ioc_, [this] { SendHeartbeat(); });
      std::unique_lock<std::mutex> lock(heartbeat_mu_);
      heartbeat_cv_.wait_until(lock, next, [this] { return stopping_.load() || !logged_in_.load(); });
    }
  }
}
