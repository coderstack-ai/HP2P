#include "tcp_client.h"

#include "logger.h"
#include "udp/udp.pb.h"
#include "wss_client.h"

#include <boost/asio/buffer.hpp>
#include <boost/asio/error.hpp>
#include <boost/asio/ip/address.hpp>
#include <boost/asio/post.hpp>
#include <boost/asio/read.hpp>
#include <boost/asio/write.hpp>

#include <algorithm>
#include <chrono>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

#ifdef _WIN32
#include <winsock2.h>
#else
#include <sys/socket.h>
#endif

namespace {

constexpr std::uint32_t kMaxFrameBytes = 2048;
constexpr std::uint32_t kMaxPeerFrameBytes = 64 * 1024 * 1024;

std::uint32_t ReadLength(const unsigned char *data) {
  return (static_cast<std::uint32_t>(data[0]) << 24) | (static_cast<std::uint32_t>(data[1]) << 16) |
         (static_cast<std::uint32_t>(data[2]) << 8) | static_cast<std::uint32_t>(data[3]);
}

void WriteLength(std::uint32_t length, unsigned char *data) {
  data[0] = static_cast<unsigned char>((length >> 24) & 0xff);
  data[1] = static_cast<unsigned char>((length >> 16) & 0xff);
  data[2] = static_cast<unsigned char>((length >> 8) & 0xff);
  data[3] = static_cast<unsigned char>(length & 0xff);
}

std::string FrameBytes(const std::string &payload) {
  std::string frame(4 + payload.size(), '\0');
  WriteLength(static_cast<std::uint32_t>(payload.size()), reinterpret_cast<unsigned char *>(frame.data()));
  if (!payload.empty()) {
    std::copy(payload.begin(), payload.end(), frame.begin() + 4);
  }
  return frame;
}

} // namespace

class TcpPeerSession : public std::enable_shared_from_this<TcpPeerSession> {
public:
  TcpPeerSession(TcpClient *owner, boost::asio::ip::tcp::socket socket, std::string ip, unsigned short port)
      : owner_(owner), socket_(std::move(socket)), ip_(std::move(ip)), port_(port) {}

  void Start() {
    boost::system::error_code ec;
    socket_.set_option(boost::asio::socket_base::keep_alive(true), ec);
    DoReadLength();
  }

  void Send(const std::string &bytes) {
    if (bytes.empty() || bytes.size() > kMaxPeerFrameBytes || closed_) {
      return;
    }
    write_queue_.push_back(FrameBytes(bytes));
    if (!writing_) {
      DoWrite();
    }
  }

  void Close() {
    if (closed_) {
      return;
    }
    closed_ = true;
    boost::system::error_code ec;
    socket_.close(ec);
  }

  const std::string &Ip() const { return ip_; }
  unsigned short Port() const { return port_; }

private:
  void DoReadLength() {
    auto self = shared_from_this();
    boost::asio::async_read(socket_, boost::asio::buffer(length_bytes_), [this, self](const boost::system::error_code &ec, std::size_t) { OnReadLength(ec); });
  }

  void OnReadLength(const boost::system::error_code &ec) {
    if (ec) {
      Fail(ec);
      return;
    }
    const auto length = ReadLength(length_bytes_.data());
    if (length == 0 || length > kMaxPeerFrameBytes) {
      LOG_INFO("tcp peer {}:{} invalid frame {}", ip_, port_, length);
      Fail(boost::asio::error::invalid_argument);
      return;
    }
    payload_.assign(length, 0);
    DoReadPayload();
  }

  void DoReadPayload() {
    auto self = shared_from_this();
    boost::asio::async_read(socket_, boost::asio::buffer(payload_), [this, self](const boost::system::error_code &ec, std::size_t) { OnReadPayload(ec); });
  }

  void OnReadPayload(const boost::system::error_code &ec) {
    if (ec) {
      Fail(ec);
      return;
    }
    owner_->OnPeerPacket(ip_, port_, std::string(payload_.data(), payload_.size()));
    DoReadLength();
  }

  void DoWrite() {
    if (write_queue_.empty() || closed_) {
      writing_ = false;
      return;
    }
    writing_ = true;
    auto self = shared_from_this();
    boost::asio::async_write(socket_, boost::asio::buffer(write_queue_.front()), [this, self](const boost::system::error_code &ec, std::size_t) {
      if (ec) {
        Fail(ec);
        return;
      }
      write_queue_.pop_front();
      DoWrite();
    });
  }

  void Fail(const boost::system::error_code &ec) {
    if (closed_) {
      return;
    }
    if (ec != boost::asio::error::operation_aborted && ec != boost::asio::error::eof) {
      LOG_INFO("tcp peer {}:{} {}", ip_, port_, ec.message());
    }
    Close();
    owner_->OnPeerClosed(ip_, port_, this);
  }

  TcpClient *owner_ = nullptr;
  boost::asio::ip::tcp::socket socket_;
  std::string ip_;
  unsigned short port_ = 0;
  std::array<unsigned char, 4> length_bytes_{};
  std::vector<char> payload_;
  std::deque<std::string> write_queue_;
  bool writing_ = false;
  bool closed_ = false;
};

std::int64_t TcpClient::NowMs() const { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }

std::string TcpClient::EndpointIp(const boost::asio::ip::tcp::endpoint &endpoint) const {
  const auto address = endpoint.address();
  if (address.is_v6() && address.to_v6().is_v4_mapped()) {
    return boost::asio::ip::make_address_v4(boost::asio::ip::v4_mapped, address.to_v6()).to_string();
  }
  return address.to_string();
}

bool TcpClient::IsIpv4Endpoint(const boost::asio::ip::tcp::endpoint &endpoint) const {
  const auto address = endpoint.address();
  return address.is_v4() || (address.is_v6() && address.to_v6().is_v4_mapped());
}

std::string TcpClient::PeerKey(const std::string &ip, unsigned short port) const { return ip + ":" + std::to_string(port); }

void TcpClient::EnableReuse(boost::asio::ip::tcp::socket &socket) {
  boost::system::error_code ec;
  socket.set_option(boost::asio::socket_base::reuse_address(true), ec);
#ifndef _WIN32
#ifdef SO_REUSEPORT
  const int yes = 1;
  setsockopt(socket.native_handle(), SOL_SOCKET, SO_REUSEPORT, &yes, sizeof(yes));
#endif
#endif
}

void TcpClient::EnableReuse(boost::asio::ip::tcp::acceptor &acceptor) {
  boost::system::error_code ec;
  acceptor.set_option(boost::asio::socket_base::reuse_address(true), ec);
#ifndef _WIN32
#ifdef SO_REUSEPORT
  const int yes = 1;
  setsockopt(acceptor.native_handle(), SOL_SOCKET, SO_REUSEPORT, &yes, sizeof(yes));
#endif
#endif
}

TcpClient &TcpClient::GetInstance() {
  static TcpClient instance;
  return instance;
}

TcpClient::TcpClient() : resolver_(ioc_), socket_(ioc_), punch_acceptor_(ioc_), timer_(ioc_) { Start(); }

TcpClient::~TcpClient() { StopWorker(); }

void TcpClient::Start() {
  if (worker_.joinable()) {
    return;
  }
  stopping_.store(false);
  closing_.store(false);
  loop_started_.store(false);
  connected_.store(false);
  running_.store(true);
  ioc_.restart();
  work_ = std::make_unique<boost::asio::executor_work_guard<boost::asio::io_context::executor_type>>(ioc_.get_executor());
  worker_ = std::thread([this] { Run(); });
  heartbeat_worker_ = std::thread([this] { RunHeartbeat(); });
}

void TcpClient::Shutdown() { StopWorker(); }

void TcpClient::Run() {
  {
    std::unique_lock<std::mutex> lock(server_mu_);
    ready_cv_.wait(lock, [this] { return stopping_.load() || (!server_host_.empty() && server_port_ != 0); });
    if (stopping_.load()) {
      return;
    }
  }
  loop_started_.store(true);
  BeginConnect();
  ioc_.run();
}

void TcpClient::StopWorker() {
  stopping_.store(true);
  closing_.store(true);
  SetConnected(false);
  ready_cv_.notify_all();
  work_.reset();
  ioc_.stop();
  boost::system::error_code ec;
  timer_.cancel();
  {
    std::lock_guard<std::mutex> lock(socket_mu_);
    if (socket_.is_open()) {
      socket_.close(ec);
    }
  }
  if (punch_acceptor_.is_open()) {
    punch_acceptor_.close(ec);
  }
  {
    std::lock_guard<std::mutex> lock(peer_mu_);
    for (auto &item : peers_) {
      if (item.second) {
        item.second->Close();
      }
    }
    peers_.clear();
    pending_peer_bytes_.clear();
    connecting_peers_.clear();
  }
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    local_port_ = 0;
    punch_port_ = 0;
  }
  if (heartbeat_worker_.joinable()) {
    heartbeat_worker_.join();
  }
  if (worker_.joinable()) {
    worker_.join();
  }
  running_.store(false);
}

void TcpClient::Fail(const std::string &reason) {
  if (stopping_.load()) {
    return;
  }
  if (closing_.exchange(true)) {
    return;
  }
  SetConnected(false);
  timer_.cancel();
  ++resolve_id_;
  boost::system::error_code ec;
  {
    std::lock_guard<std::mutex> lock(socket_mu_);
    if (socket_.is_open()) {
      socket_.close(ec);
    }
  }
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    local_port_ = 0;
  }
  if (!reason.empty()) {
    LOG_INFO("{} tcp close: {}", remote_.empty() ? server_host_ : remote_, reason);
  }
  ArmReconnect();
}

void TcpClient::ArmReconnect() {
  if (stopping_.load()) {
    return;
  }
  std::string host;
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    host = server_host_;
  }
  LOG_INFO("{} tcp reconnect after {}s", host, reconnect_interval_.count());
  timer_.expires_after(reconnect_interval_);
  timer_.async_wait([this](const boost::system::error_code &ec) { OnReconnect(ec); });
}

void TcpClient::OnReconnect(const boost::system::error_code &ec) {
  if (ec || stopping_.load()) {
    return;
  }
  BeginConnect();
}

void TcpClient::BeginConnect() {
  closing_.store(false);
  SetConnected(false);
  std::string host;
  unsigned short port = 0;
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    remote_.clear();
    server_ = {};
    host = server_host_;
    port = server_port_;
  }
  if (!host.empty() && port != 0) {
    DoResolve();
  }
}

void TcpClient::Restart() {
  if (stopping_.load()) {
    return;
  }
  SetConnected(false);
  timer_.cancel();
  ++resolve_id_;
  boost::system::error_code ec;
  {
    std::lock_guard<std::mutex> lock(socket_mu_);
    if (socket_.is_open()) {
      socket_.close(ec);
    }
  }
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    remote_.clear();
    server_ = {};
    local_port_ = 0;
  }
  LOG_INFO("tcp reconnect with new host or port");
  BeginConnect();
}

void TcpClient::SetServerHostPort(const std::string &host, unsigned short port) {
  if (host.empty()) {
    throw std::runtime_error("invalid tcp host");
  }
  if (port == 0) {
    throw std::runtime_error("invalid tcp port");
  }
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    server_host_ = host;
    server_port_ = port;
  }
  ready_cv_.notify_all();
  if (loop_started_.load() && !stopping_.load()) {
    boost::asio::post(ioc_, [this] { Restart(); });
  }
}

unsigned short TcpClient::LocalPort() const {
  std::lock_guard<std::mutex> lock(server_mu_);
  return local_port_;
}

void TcpClient::SetHandler(std::function<void(const std::string &ip, unsigned short port, const std::string &bytes)> handler) {
  std::lock_guard<std::mutex> lock(handler_mu_);
  handler_ = std::move(handler);
}

bool TcpClient::HasPeer(const std::string &ip, unsigned short port) const {
  std::lock_guard<std::mutex> lock(peer_mu_);
  const auto found = peers_.find(PeerKey(ip, port));
  return found != peers_.end() && found->second;
}

void TcpClient::PunchTo(const std::string &ip, unsigned short port, const std::string &bytes) {
  if (ip.empty() || port == 0 || bytes.empty() || stopping_.load()) {
    return;
  }
  boost::asio::post(ioc_, [this, ip, port, bytes] {
    if (stopping_.load()) {
      return;
    }
    EnsurePunchListen();
    const auto key = PeerKey(ip, port);
    std::shared_ptr<TcpPeerSession> session;
    {
      std::lock_guard<std::mutex> lock(peer_mu_);
      const auto found = peers_.find(key);
      if (found != peers_.end()) {
        session = found->second;
      }
    }
    if (session) {
      session->Send(bytes);
      return;
    }
    {
      std::lock_guard<std::mutex> lock(peer_mu_);
      pending_peer_bytes_[key].push_back(bytes);
      if (connecting_peers_[key]) {
        return;
      }
      connecting_peers_[key] = true;
    }

    unsigned short local_port = 0;
    {
      std::lock_guard<std::mutex> lock(server_mu_);
      local_port = local_port_;
    }
    if (local_port == 0) {
      std::lock_guard<std::mutex> lock(peer_mu_);
      connecting_peers_[key] = false;
      LOG_INFO("tcp punch local port missing {}:{}", ip, port);
      return;
    }

    auto socket = std::make_shared<boost::asio::ip::tcp::socket>(ioc_);
    boost::system::error_code ec;
    socket->open(boost::asio::ip::tcp::v4(), ec);
    if (ec) {
      std::lock_guard<std::mutex> lock(peer_mu_);
      connecting_peers_[key] = false;
      LOG_INFO("tcp punch open {}:{} {}", ip, port, ec.message());
      return;
    }
    EnableReuse(*socket);
    socket->bind(boost::asio::ip::tcp::endpoint(boost::asio::ip::tcp::v4(), local_port), ec);
    if (ec) {
      socket->close(ec);
      std::lock_guard<std::mutex> lock(peer_mu_);
      connecting_peers_[key] = false;
      LOG_INFO("tcp punch bind {}:{} local {} {}", ip, port, local_port, ec.message());
      return;
    }
    boost::system::error_code address_ec;
    const auto address = boost::asio::ip::make_address(ip, address_ec);
    if (address_ec) {
      socket->close(ec);
      std::lock_guard<std::mutex> lock(peer_mu_);
      connecting_peers_[key] = false;
      LOG_INFO("tcp punch invalid address {}:{}", ip, port);
      return;
    }
    LOG_INFO("tcp punch connect local {} remote {}:{}", local_port, ip, port);
    socket->async_connect(boost::asio::ip::tcp::endpoint(address, port), [this, socket, ip, port, key](const boost::system::error_code &connect_ec) {
      {
        std::lock_guard<std::mutex> lock(peer_mu_);
        connecting_peers_[key] = false;
      }
      if (connect_ec) {
        LOG_INFO("tcp punch connect {}:{} {}", ip, port, connect_ec.message());
        boost::system::error_code close_ec;
        socket->close(close_ec);
        std::lock_guard<std::mutex> lock(peer_mu_);
        pending_peer_bytes_.erase(key);
        return;
      }
      AttachPeer(ip, port, std::move(*socket));
    });
  });
}

void TcpClient::OpenSocket() {
  if (socket_.is_open()) {
    return;
  }
  boost::system::error_code ec;
  socket_.open(boost::asio::ip::tcp::v4(), ec);
  if (ec) {
    Fail(ec.message());
    return;
  }
  EnableReuse(socket_);
  socket_.bind(boost::asio::ip::tcp::endpoint(boost::asio::ip::tcp::v4(), 0), ec);
  if (ec) {
    socket_.close(ec);
    Fail(ec.message());
    return;
  }
  boost::system::error_code local_ec;
  const auto local = socket_.local_endpoint(local_ec);
  if (!local_ec) {
    {
      std::lock_guard<std::mutex> lock(server_mu_);
      local_port_ = local.port();
    }
    LOG_INFO("tcp local {}:{}", EndpointIp(local), local.port());
    EnsurePunchListen();
  }
}

void TcpClient::EnsurePunchListen() {
  unsigned short local_port = 0;
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    local_port = local_port_;
  }
  if (local_port == 0 || stopping_.load()) {
    return;
  }
  if (punch_acceptor_.is_open() && punch_port_ == local_port) {
    return;
  }
  boost::system::error_code ec;
  if (punch_acceptor_.is_open()) {
    punch_acceptor_.close(ec);
  }
  punch_acceptor_.open(boost::asio::ip::tcp::v4(), ec);
  if (ec) {
    LOG_INFO("tcp punch listen open: {}", ec.message());
    return;
  }
  EnableReuse(punch_acceptor_);
  punch_acceptor_.bind(boost::asio::ip::tcp::endpoint(boost::asio::ip::tcp::v4(), local_port), ec);
  if (ec) {
    LOG_INFO("tcp punch listen bind {}: {}", local_port, ec.message());
    punch_acceptor_.close(ec);
    return;
  }
  punch_acceptor_.listen(boost::asio::socket_base::max_listen_connections, ec);
  if (ec) {
    LOG_INFO("tcp punch listen: {}", ec.message());
    punch_acceptor_.close(ec);
    return;
  }
  punch_port_ = local_port;
  LOG_INFO("tcp punch listen {}", local_port);
  DoAccept();
}

void TcpClient::DoAccept() {
  if (!punch_acceptor_.is_open() || stopping_.load()) {
    return;
  }
  punch_acceptor_.async_accept([this](const boost::system::error_code &ec, boost::asio::ip::tcp::socket socket) { OnAccept(ec, std::move(socket)); });
}

void TcpClient::OnAccept(const boost::system::error_code &ec, boost::asio::ip::tcp::socket socket) {
  if (stopping_.load()) {
    return;
  }
  if (ec) {
    if (ec != boost::asio::error::operation_aborted) {
      LOG_INFO("tcp punch accept: {}", ec.message());
    }
    return;
  }
  boost::system::error_code remote_ec;
  const auto remote = socket.remote_endpoint(remote_ec);
  if (remote_ec) {
    LOG_INFO("tcp punch accept remote: {}", remote_ec.message());
  } else {
    const auto ip = EndpointIp(remote);
    LOG_INFO("tcp punch accept {}:{}", ip, remote.port());
    AttachPeer(ip, remote.port(), std::move(socket));
  }
  DoAccept();
}

void TcpClient::AttachPeer(const std::string &ip, unsigned short port, boost::asio::ip::tcp::socket socket) {
  const auto key = PeerKey(ip, port);
  auto session = std::make_shared<TcpPeerSession>(this, std::move(socket), ip, port);
  std::deque<std::string> pending;
  {
    std::lock_guard<std::mutex> lock(peer_mu_);
    const auto found = peers_.find(key);
    if (found != peers_.end() && found->second) {
      session->Close();
      return;
    }
    peers_[key] = session;
    pending = std::move(pending_peer_bytes_[key]);
    pending_peer_bytes_.erase(key);
    connecting_peers_[key] = false;
  }
  session->Start();
  for (const auto &bytes : pending) {
    session->Send(bytes);
  }
  LOG_INFO("tcp peer ready {}:{}", ip, port);
}

void TcpClient::OnPeerClosed(const std::string &ip, unsigned short port, TcpPeerSession *session) {
  std::lock_guard<std::mutex> lock(peer_mu_);
  const auto key = PeerKey(ip, port);
  const auto found = peers_.find(key);
  if (found != peers_.end() && found->second.get() == session) {
    peers_.erase(found);
  }
}

void TcpClient::OnPeerPacket(const std::string &ip, unsigned short port, const std::string &bytes) {
  std::function<void(const std::string &, unsigned short, const std::string &)> handler;
  {
    std::lock_guard<std::mutex> lock(handler_mu_);
    handler = handler_;
  }
  if (handler) {
    handler(ip, port, bytes);
  }
}

void TcpClient::DoResolve() {
  const auto resolve_id = ++resolve_id_;
  std::string host;
  unsigned short port = 0;
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    host = server_host_;
    port = server_port_;
  }
  resolver_.async_resolve(host, std::to_string(port), [this, resolve_id](const boost::system::error_code &ec, boost::asio::ip::tcp::resolver::results_type results) {
    OnResolve(resolve_id, ec, std::move(results));
  });
}

void TcpClient::OnResolve(std::uint64_t id, const boost::system::error_code &ec, boost::asio::ip::tcp::resolver::results_type results) {
  if (closing_.load() || stopping_.load() || id != resolve_id_) {
    return;
  }
  if (ec) {
    Fail(ec.message());
    return;
  }
  auto chosen = results.end();
  for (auto it = results.begin(); it != results.end(); ++it) {
    if (IsIpv4Endpoint(it->endpoint())) {
      chosen = it;
      break;
    }
  }
  if (chosen == results.end()) {
    chosen = results.begin();
  }
  if (chosen == results.end()) {
    Fail("tcp resolve failed");
    return;
  }

  {
    std::lock_guard<std::mutex> lock(server_mu_);
    server_ = chosen->endpoint();
    remote_ = EndpointIp(server_) + ":" + std::to_string(server_.port());
  }
  DoConnect();
}

void TcpClient::DoConnect() {
  OpenSocket();
  if (!socket_.is_open()) {
    return;
  }
  boost::asio::ip::tcp::endpoint server;
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    server = server_;
  }
  const auto resolve_id = resolve_id_;
  socket_.async_connect(server, [this, resolve_id](const boost::system::error_code &ec) { OnConnect(resolve_id, ec); });
}

void TcpClient::OnConnect(std::uint64_t id, const boost::system::error_code &ec) {
  if (closing_.load() || stopping_.load() || id != resolve_id_) {
    return;
  }
  if (ec) {
    Fail(ec.message());
    return;
  }
  LOG_INFO("tcp connect {}", remote_);
  SetConnected(true);
  DoReadLength();
}

void TcpClient::DoReadLength() {
  if (closing_.load() || stopping_.load() || !socket_.is_open()) {
    return;
  }
  const auto resolve_id = resolve_id_;
  boost::asio::async_read(socket_, boost::asio::buffer(length_bytes_),
                          [this, resolve_id](const boost::system::error_code &ec, std::size_t) { OnReadLength(resolve_id, ec); });
}

void TcpClient::OnReadLength(std::uint64_t id, const boost::system::error_code &ec) {
  if (stopping_.load() || id != resolve_id_) {
    return;
  }
  if (ec) {
    if (ec != boost::asio::error::operation_aborted && !closing_.load()) {
      Fail(ec.message());
    }
    return;
  }
  const auto length = ReadLength(length_bytes_.data());
  if (length == 0 || length > kMaxFrameBytes) {
    Fail("invalid tcp frame");
    return;
  }
  recv_buffer_.assign(length, 0);
  DoReadPayload();
}

void TcpClient::DoReadPayload() {
  const auto resolve_id = resolve_id_;
  boost::asio::async_read(socket_, boost::asio::buffer(recv_buffer_),
                          [this, resolve_id](const boost::system::error_code &ec, std::size_t) { OnReadPayload(resolve_id, ec); });
}

void TcpClient::OnReadPayload(std::uint64_t id, const boost::system::error_code &ec) {
  if (stopping_.load() || id != resolve_id_) {
    return;
  }
  if (ec) {
    if (ec != boost::asio::error::operation_aborted && !closing_.load()) {
      Fail(ec.message());
    }
    return;
  }
  OnServerPacket(std::string(recv_buffer_.data(), recv_buffer_.size()));
  DoReadLength();
}

void TcpClient::OnServerPacket(const std::string &bytes) {
  std::string remote;
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    remote = remote_;
  }
  hybrid::udp::Datagram datagram;
  hybrid::udp::HeartbeatAck ack;
  if (bytes.empty() || bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()) || !datagram.ParseFromArray(bytes.data(), static_cast<int>(bytes.size()))) {
    LOG_INFO("{} tcp: invalid server packet", remote);
    return;
  }
  if (datagram.type() != hybrid::udp::DATAGRAM_TYPE_HEARTBEAT_ACK) {
    LOG_INFO("{} tcp: unexpected server packet {}", remote, static_cast<int>(datagram.type()));
    return;
  }
  if (!ack.ParseFromString(datagram.payload()) || ack.public_ip().empty() || ack.public_port() == 0 || ack.public_port() > 65535) {
    LOG_INFO("{} tcp: invalid heartbeat ack", remote);
    return;
  }
  LOG_INFO("{} tcp mapped {}:{}", remote, ack.public_ip(), ack.public_port());
  WssClient::GetInstance().SetPublicTcpAddress(ack.public_ip(), static_cast<unsigned short>(ack.public_port()));
}

void TcpClient::SetConnected(bool connected) {
  {
    std::lock_guard<std::mutex> lock(heartbeat_mu_);
    connected_.store(connected);
  }
  heartbeat_cv_.notify_all();
}

void TcpClient::RunHeartbeat() {
  while (!stopping_.load()) {
    {
      std::unique_lock<std::mutex> lock(heartbeat_mu_);
      heartbeat_cv_.wait(lock, [this] { return stopping_.load() || connected_.load(); });
    }
    if (stopping_.load()) {
      return;
    }
    while (!stopping_.load() && connected_.load()) {
      const auto next = std::chrono::steady_clock::now() + heartbeat_interval_;
      SendHeartbeat();
      std::unique_lock<std::mutex> lock(heartbeat_mu_);
      heartbeat_cv_.wait_until(lock, next, [this] { return stopping_.load() || !connected_.load(); });
    }
  }
}

void TcpClient::SendHeartbeat() {
  unsigned short server_port = 0;
  {
    std::lock_guard<std::mutex> lock(server_mu_);
    server_port = server_port_;
  }
  if (closing_.load() || stopping_.load() || !connected_.load() || server_port == 0) {
    return;
  }
  hybrid::udp::Heartbeat heartbeat;
  heartbeat.set_client_time_ms(NowMs());
  auto outbound = EncodeDatagram(hybrid::udp::DATAGRAM_TYPE_HEARTBEAT, heartbeat);
  if (outbound.empty() || outbound.size() > kMaxFrameBytes) {
    std::string host;
    std::string remote;
    {
      std::lock_guard<std::mutex> lock(server_mu_);
      host = server_host_;
      remote = remote_;
    }
    LOG_INFO("{} tcp: encode heartbeat failed", remote.empty() ? host : remote);
    return;
  }
  write_buffer_.assign(4 + outbound.size(), 0);
  WriteLength(static_cast<std::uint32_t>(outbound.size()), write_buffer_.data());
  std::copy(outbound.begin(), outbound.end(), write_buffer_.begin() + 4);
  boost::system::error_code send_ec;
  {
    std::lock_guard<std::mutex> lock(socket_mu_);
    if (!socket_.is_open() || !connected_.load()) {
      return;
    }
    boost::asio::write(socket_, boost::asio::buffer(write_buffer_), send_ec);
  }
  if (send_ec) {
    const auto reason = send_ec.message();
    boost::asio::post(ioc_, [this, reason] { Fail(reason); });
  }
}
