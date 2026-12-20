#include "msg.h"

#include "ipv6_server.h"
#include "mul.h"
#include "udp_client.h"
#include "logger.h"
#include "udp/udp.pb.h"

#include <boost/asio/connect.hpp>
#include <boost/asio/read.hpp>
#include <boost/asio/write.hpp>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <utility>

namespace {

constexpr std::size_t kMaxMessageBytes = 64 * 1024 * 1024;
constexpr std::size_t kChunkBytes = 1200;
constexpr auto kConnectTimeout = std::chrono::seconds(3);
constexpr auto kPunchTimeout = std::chrono::seconds(3);

std::int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

std::uint32_t ReadBe32(const char* data) {
  return (static_cast<std::uint32_t>(static_cast<unsigned char>(data[0])) << 24) |
         (static_cast<std::uint32_t>(static_cast<unsigned char>(data[1])) << 16) |
         (static_cast<std::uint32_t>(static_cast<unsigned char>(data[2])) << 8) |
         static_cast<std::uint32_t>(static_cast<unsigned char>(data[3]));
}

void WriteBe32(char* data, std::uint32_t value) {
  data[0] = static_cast<char>((value >> 24) & 0xff);
  data[1] = static_cast<char>((value >> 16) & 0xff);
  data[2] = static_cast<char>((value >> 8) & 0xff);
  data[3] = static_cast<char>(value & 0xff);
}

template <typename Message>
std::string EncodeDatagram(hybrid::udp::DatagramType type, const Message& message) {
  hybrid::udp::Datagram datagram;
  datagram.set_type(type);
  datagram.set_time_ms(NowMs());
  if (!message.SerializeToString(datagram.mutable_payload())) {
    return {};
  }
  std::string bytes;
  if (!datagram.SerializeToString(&bytes)) {
    return {};
  }
  return bytes;
}

}  // namespace

Msg& Msg::GetInstance() {
  static Msg instance;
  return instance;
}

Msg::Msg() : lan_acceptor_(ioc_) {}

Msg::~Msg() { StopWorker(); }

void Msg::StopWorker() {
  closing_ = true;
  work_.reset();
  ioc_.stop();
  boost::system::error_code ec;
  if (lan_acceptor_.is_open()) {
    lan_acceptor_.close(ec);
  }
  if (worker_.joinable()) {
    worker_.join();
  }
  running_ = false;
}

void Msg::Start(const std::string& client_id) {
  if (running_) {
    return;
  }
  if (!IsClientId(client_id)) {
    throw std::runtime_error("invalid client id");
  }
  client_id_ = client_id;
  closing_ = false;
  ioc_.restart();

  boost::system::error_code ec;
  lan_acceptor_.open(boost::asio::ip::tcp::v4(), ec);
  if (ec) {
    throw std::runtime_error(ec.message());
  }
  lan_acceptor_.set_option(boost::asio::socket_base::reuse_address(true), ec);
  lan_acceptor_.bind(boost::asio::ip::tcp::endpoint(boost::asio::ip::tcp::v4(), 0), ec);
  if (ec) {
    lan_acceptor_.close(ec);
    throw std::runtime_error(ec.message());
  }
  lan_acceptor_.listen(boost::asio::socket_base::max_listen_connections, ec);
  if (ec) {
    lan_acceptor_.close(ec);
    throw std::runtime_error(ec.message());
  }
  lan_port_ = lan_acceptor_.local_endpoint(ec).port();
  if (ec || lan_port_ == 0) {
    lan_acceptor_.close(ec);
    throw std::runtime_error("lan listen failed");
  }

  work_ = std::make_unique<boost::asio::executor_work_guard<boost::asio::io_context::executor_type>>(
      ioc_.get_executor());
  DoAccept();
  worker_ = std::thread([this] { ioc_.run(); });
  running_ = true;

  Ipv6Server::GetInstance().SetAcceptHandler(
      [this](boost::asio::ip::tcp::socket socket) { OnIpv6Accept(std::move(socket)); });
  UdpClient::GetInstance().SetPeerHandler(
      [this](const std::string& ip, unsigned short port, const std::string& bytes) {
        OnUdpPacket(ip, port, bytes);
      });
  WssClient::GetInstance().SetPeerInfoHandler([this](const PeerInfo& info) { OnPeerInfo(info); });
  LOG_INFO("msg lan listen {}", lan_port_);
}

void Msg::SetBusinessHandler(std::function<void(const std::string& payload)> handler) {
  std::lock_guard<std::mutex> lock(mu_);
  business_handler_ = std::move(handler);
}

void Msg::OnBusiness(const std::string& payload) { Deliver(payload); }

unsigned short Msg::LanPort() const { return lan_port_; }

void Msg::Send(const std::string& peer_id, std::string payload) {
  if (!running_) {
    throw std::runtime_error("not connected");
  }
  if (!IsClientId(peer_id) || payload.empty()) {
    throw std::runtime_error("invalid send");
  }
  if (payload.size() > kMaxMessageBytes) {
    throw std::runtime_error("message too large");
  }
  if (SendLink(peer_id, payload) || SendUdp(peer_id, payload)) {
    return;
  }

  std::string lan_ip;
  unsigned short lan_port = 0;
  if (FindLan(peer_id, &lan_ip, &lan_port) && ConnectTcp(lan_ip, lan_port, false, peer_id) &&
      SendLink(peer_id, payload)) {
    return;
  }

  const PeerInfo info = WssClient::GetInstance().QueryPeer(peer_id);
  if (!info.online) {
    throw std::runtime_error("对象不在线无法发送");
  }
  if (!info.ipv6.empty() && info.ipv6_port != 0 &&
      ConnectTcp(info.ipv6, info.ipv6_port, true, peer_id) && SendLink(peer_id, payload)) {
    return;
  }
  if (PunchAndWait(info) && SendUdp(peer_id, payload)) {
    return;
  }
  WssClient::GetInstance().SendRelay(peer_id, std::move(payload));
}

void Msg::DoAccept() {
  if (closing_) {
    return;
  }
  lan_acceptor_.async_accept([this](const boost::system::error_code& ec,
                                    boost::asio::ip::tcp::socket socket) {
    OnAccept(ec, std::move(socket));
  });
}

void Msg::OnAccept(const boost::system::error_code& ec, boost::asio::ip::tcp::socket socket) {
  if (closing_) {
    return;
  }
  if (!ec) {
    auto link = std::make_shared<Link>(ioc_);
    link->socket = std::move(socket);
    StartLink(std::move(link), true);
  }
  DoAccept();
}

void Msg::OnIpv6Accept(boost::asio::ip::tcp::socket socket) {
  boost::system::error_code ec;
  const auto native = socket.release(ec);
  if (ec) {
    return;
  }
  boost::asio::post(ioc_, [this, native] { AdoptSocket(native, true, true); });
}

void Msg::AdoptSocket(boost::asio::ip::tcp::socket::native_handle_type native, bool ipv6,
                      bool send_hello) {
  if (closing_) {
    boost::system::error_code ec;
    boost::asio::ip::tcp::socket leftover(ioc_);
    leftover.assign(ipv6 ? boost::asio::ip::tcp::v6() : boost::asio::ip::tcp::v4(), native, ec);
    leftover.close(ec);
    return;
  }
  auto link = std::make_shared<Link>(ioc_);
  boost::system::error_code ec;
  link->socket.assign(ipv6 ? boost::asio::ip::tcp::v6() : boost::asio::ip::tcp::v4(), native, ec);
  if (ec) {
    return;
  }
  StartLink(std::move(link), send_hello);
}

void Msg::StartLink(std::shared_ptr<Link> link, bool send_hello) {
  if (send_hello) {
    link->outgoing.push_back(EncodeFrame(client_id_));
    WriteLink(link);
  }
  ReadLink(std::move(link));
}

void Msg::ReadLink(std::shared_ptr<Link> link) {
  const std::size_t need = link->reading_size ? 4 : link->body_size;
  link->incoming.resize(need);
  boost::asio::async_read(link->socket, boost::asio::buffer(link->incoming),
                          [this, link](const boost::system::error_code& ec, std::size_t) {
                            OnLinkRead(link, ec);
                          });
}

void Msg::OnLinkRead(std::shared_ptr<Link> link, const boost::system::error_code& ec) {
  if (ec) {
    CloseLink(link);
    return;
  }
  if (link->reading_size) {
    link->body_size = ReadBe32(link->incoming.data());
    if (link->body_size == 0 || link->body_size > kMaxMessageBytes) {
      CloseLink(link);
      return;
    }
    link->reading_size = false;
    ReadLink(link);
    return;
  }

  const std::string body = link->incoming;
  link->reading_size = true;
  link->body_size = 0;
  if (!link->identified) {
    if (!IsClientId(body) || body == client_id_) {
      CloseLink(link);
      return;
    }
    link->identified = true;
    link->peer_id = body;
    AddLink(body, link);
    ReadLink(link);
    return;
  }
  Deliver(body);
  ReadLink(link);
}

void Msg::WriteLink(std::shared_ptr<Link> link) {
  link->writing = true;
  boost::asio::async_write(link->socket, boost::asio::buffer(link->outgoing.front()),
                           [this, link](const boost::system::error_code& ec, std::size_t) {
                             OnLinkWrite(link, ec);
                           });
}

void Msg::OnLinkWrite(std::shared_ptr<Link> link, const boost::system::error_code& ec) {
  if (ec) {
    CloseLink(link);
    return;
  }
  link->outgoing.pop_front();
  if (!link->outgoing.empty()) {
    WriteLink(link);
    return;
  }
  link->writing = false;
}

void Msg::CloseLink(std::shared_ptr<Link> link) {
  boost::system::error_code ec;
  if (link->socket.is_open()) {
    link->socket.close(ec);
  }
  if (link->peer_id.empty()) {
    return;
  }
  std::lock_guard<std::mutex> lock(mu_);
  const auto found = links_.find(link->peer_id);
  if (found != links_.end() && found->second == link) {
    links_.erase(found);
  }
}

void Msg::AddLink(const std::string& peer_id, std::shared_ptr<Link> link) {
  std::shared_ptr<Link> previous;
  {
    std::lock_guard<std::mutex> lock(mu_);
    previous = links_[peer_id];
    links_[peer_id] = link;
  }
  if (previous && previous != link) {
    boost::asio::post(ioc_, [this, previous] { CloseLink(previous); });
  }
}

bool Msg::SendLink(const std::string& peer_id, const std::string& payload) {
  std::shared_ptr<Link> link;
  {
    std::lock_guard<std::mutex> lock(mu_);
    const auto found = links_.find(peer_id);
    if (found == links_.end()) {
      return false;
    }
    link = found->second;
  }
  auto frame = EncodeFrame(payload);
  boost::asio::post(ioc_, [this, link, frame = std::move(frame)] {
    if (!link->socket.is_open()) {
      return;
    }
    link->outgoing.push_back(frame);
    if (!link->writing) {
      WriteLink(link);
    }
  });
  return true;
}

bool Msg::ConnectTcp(const std::string& host, unsigned short port, bool ipv6,
                     const std::string& peer_id) {
  try {
    boost::asio::io_context ioc;
    boost::asio::ip::tcp::resolver resolver(ioc);
    boost::asio::ip::tcp::socket socket(ioc);
    const auto results = resolver.resolve(host, std::to_string(port));
    boost::system::error_code connect_ec = boost::asio::error::would_block;
    boost::asio::async_connect(socket, results,
                               [&connect_ec](const boost::system::error_code& ec, const auto&) {
                                 connect_ec = ec;
                               });
    ioc.run_for(kConnectTimeout);
    if (connect_ec || !socket.is_open()) {
      return false;
    }
    const auto hello = EncodeFrame(client_id_);
    boost::asio::write(socket, boost::asio::buffer(hello));
    boost::system::error_code release_ec;
    const auto native = socket.release(release_ec);
    if (release_ec) {
      return false;
    }
    boost::asio::post(ioc_, [this, native, ipv6] { AdoptSocket(native, ipv6, false); });
    const auto deadline = std::chrono::steady_clock::now() + kConnectTimeout;
    while (std::chrono::steady_clock::now() < deadline) {
      {
        std::lock_guard<std::mutex> lock(mu_);
        const auto found = links_.find(peer_id);
        if (found != links_.end() && found->second->identified) {
          return true;
        }
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return false;
  } catch (const std::exception& ex) {
    LOG_INFO("connect {} {}:{} failed: {}", peer_id, host, port, ex.what());
    return false;
  }
}

bool Msg::FindLan(const std::string& peer_id, std::string* ipv4, unsigned short* port) {
  for (const auto& user : Mul::GetInstance().GetUsers()) {
    if (user.client_id == peer_id && !user.ipv4.empty() && user.msg_port != 0) {
      *ipv4 = user.ipv4;
      *port = user.msg_port;
      return true;
    }
  }
  return false;
}

void Msg::OnPeerInfo(const PeerInfo& info) {
  if (!info.online || info.client_id.empty() || info.client_id == client_id_) {
    return;
  }
  Punch(info);
}

void Msg::Punch(const PeerInfo& info) {
  if (info.ipv4.empty() || info.ipv4_port == 0) {
    return;
  }
  hybrid::udp::Punch punch;
  punch.set_client_id(client_id_);
  const auto bytes = EncodeDatagram(hybrid::udp::DATAGRAM_TYPE_PUNCH, punch);
  if (!bytes.empty()) {
    UdpClient::GetInstance().SendTo(info.ipv4, info.ipv4_port, bytes);
  }
}

bool Msg::PunchAndWait(const PeerInfo& info) {
  if (info.ipv4.empty() || info.ipv4_port == 0) {
    return false;
  }
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (udp_peers_.find(info.client_id) != udp_peers_.end()) {
      return true;
    }
  }
  const auto deadline = std::chrono::steady_clock::now() + kPunchTimeout;
  while (std::chrono::steady_clock::now() < deadline) {
    Punch(info);
    std::unique_lock<std::mutex> lock(punch_mu_);
    punch_cv_.wait_for(lock, std::chrono::milliseconds(200));
    std::lock_guard<std::mutex> peers_lock(mu_);
    if (udp_peers_.find(info.client_id) != udp_peers_.end()) {
      return true;
    }
  }
  return false;
}

void Msg::OnUdpPacket(const std::string& ip, unsigned short port, const std::string& bytes) {
  if (bytes.empty() || bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
    return;
  }
  hybrid::udp::Datagram datagram;
  if (!datagram.ParseFromArray(bytes.data(), static_cast<int>(bytes.size()))) {
    return;
  }
  boost::system::error_code ec;
  const auto address = boost::asio::ip::make_address(ip, ec);
  if (ec) {
    return;
  }
  const boost::asio::ip::udp::endpoint endpoint(address, port);

  if (datagram.type() == hybrid::udp::DATAGRAM_TYPE_PUNCH) {
    hybrid::udp::Punch punch;
    if (!punch.ParseFromString(datagram.payload()) || !IsClientId(punch.client_id())) {
      return;
    }
    {
      std::lock_guard<std::mutex> lock(mu_);
      udp_peers_[punch.client_id()] = endpoint;
    }
    punch_cv_.notify_all();
    hybrid::udp::Punch ack;
    ack.set_client_id(client_id_);
    const auto reply = EncodeDatagram(hybrid::udp::DATAGRAM_TYPE_PUNCH_ACK, ack);
    if (!reply.empty()) {
      UdpClient::GetInstance().SendTo(ip, port, reply);
    }
    return;
  }
  if (datagram.type() == hybrid::udp::DATAGRAM_TYPE_PUNCH_ACK) {
    hybrid::udp::Punch ack;
    if (!ack.ParseFromString(datagram.payload()) || !IsClientId(ack.client_id())) {
      return;
    }
    {
      std::lock_guard<std::mutex> lock(mu_);
      udp_peers_[ack.client_id()] = endpoint;
    }
    punch_cv_.notify_all();
    return;
  }
  if (datagram.type() != hybrid::udp::DATAGRAM_TYPE_DATA) {
    return;
  }
  hybrid::udp::Data data;
  if (!data.ParseFromString(datagram.payload()) || !IsClientId(data.from_id()) || data.count() == 0 ||
      data.index() >= data.count()) {
    return;
  }
  std::string payload;
  {
    std::lock_guard<std::mutex> lock(mu_);
    const std::string key = data.from_id() + ":" + std::to_string(data.msg_id());
    Assembly& assembly = assemblies_[key];
    if (assembly.count == 0) {
      assembly.count = data.count();
      assembly.chunks.assign(data.count(), {});
    }
    if (assembly.count != data.count() || !assembly.chunks[data.index()].empty()) {
      return;
    }
    assembly.chunks[data.index()] = data.chunk();
    ++assembly.received;
    if (assembly.received != assembly.count) {
      return;
    }
    for (const auto& chunk : assembly.chunks) {
      payload.append(chunk);
    }
    assemblies_.erase(key);
    udp_peers_[data.from_id()] = endpoint;
  }
  Deliver(payload);
}

bool Msg::SendUdp(const std::string& peer_id, const std::string& payload) {
  boost::asio::ip::udp::endpoint endpoint;
  std::uint32_t msg_id = 0;
  {
    std::lock_guard<std::mutex> lock(mu_);
    const auto found = udp_peers_.find(peer_id);
    if (found == udp_peers_.end()) {
      return false;
    }
    endpoint = found->second;
    msg_id = next_msg_id_++;
  }
  const std::uint32_t count =
      static_cast<std::uint32_t>((payload.size() + kChunkBytes - 1) / kChunkBytes);
  for (std::uint32_t index = 0; index < count; ++index) {
    const std::size_t offset = static_cast<std::size_t>(index) * kChunkBytes;
    const std::size_t size = std::min(kChunkBytes, payload.size() - offset);
    hybrid::udp::Data data;
    data.set_from_id(client_id_);
    data.set_msg_id(msg_id);
    data.set_index(index);
    data.set_count(count);
    data.set_chunk(payload.substr(offset, size));
    const auto bytes = EncodeDatagram(hybrid::udp::DATAGRAM_TYPE_DATA, data);
    if (bytes.empty()) {
      return false;
    }
    UdpClient::GetInstance().SendTo(endpoint.address().to_string(), endpoint.port(), bytes);
  }
  return true;
}

void Msg::Deliver(const std::string& payload) {
  std::function<void(const std::string&)> handler;
  {
    std::lock_guard<std::mutex> lock(mu_);
    handler = business_handler_;
  }
  if (handler) {
    handler(payload);
  }
}

std::string Msg::EncodeFrame(const std::string& payload) const {
  std::string frame(4 + payload.size(), '\0');
  WriteBe32(frame.data(), static_cast<std::uint32_t>(payload.size()));
  if (!payload.empty()) {
    std::memcpy(frame.data() + 4, payload.data(), payload.size());
  }
  return frame;
}

bool Msg::IsClientId(const std::string& id) const {
  if (id.size() < 6 || id.size() > 12) {
    return false;
  }
  for (char ch : id) {
    if (ch < '0' || ch > '9') {
      return false;
    }
  }
  return true;
}
