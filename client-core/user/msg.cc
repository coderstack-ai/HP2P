#include "msg.h"

#include "logger.h"
#include "mul.h"
#include "quic.h"
#include "tcp_client.h"
#include "udp/udp.pb.h"
#include "udp_client.h"
#include "udp_server.h"

#include <chrono>
#include <condition_variable>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <thread>

namespace {

constexpr auto kPunchTimeout = std::chrono::seconds(3);

std::int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

template <typename Message>
std::string EncodeDatagram(hybrid::udp::DatagramType type,
                           const Message &message) {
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

std::mutex punch_mu;
std::condition_variable punch_cv;

} // namespace

Msg &Msg::GetInstance() {
  static Msg instance;
  return instance;
}

void Msg::SetClientId(const std::string &client_id) {
  if (!IsClientId(client_id)) {
    throw std::runtime_error("invalid client id");
  }
  client_id_ = client_id;
  if (started_ && !running_) {
    StartQuic();
  }
}

void Msg::Start() {
  if (started_) {
    return;
  }
  UdpServer::GetInstance().Start();
  UdpServer::GetInstance().SetHandler(
      [this](const std::string &ip, unsigned short port,
             const std::string &bytes) { OnUdpPacket(ip, port, bytes); });
  UdpClient::GetInstance().SetHandler(
      [this](const std::string &ip, unsigned short port,
             const std::string &bytes) { OnWanPacket(ip, port, bytes); });
  TcpClient::GetInstance().SetHandler(
      [this](const std::string &ip, unsigned short port,
             const std::string &bytes) { OnTcpPacket(ip, port, bytes); });
  started_ = true;
  if (IsClientId(client_id_)) {
    StartQuic();
  }
}

void Msg::StartQuic() {
  if (running_) {
    return;
  }
  QuicEngine::GetInstance().SetMessageHandler(
      [this](const std::string &payload) { Deliver(payload); });
  QuicEngine::GetInstance().SetAcceptHandler(
      [this](std::shared_ptr<QuicConn> conn) { OnQuicAccepted(std::move(conn)); });
  QuicEngine::GetInstance().SetPumpHandler([this] { PumpQuic(); });
  QuicEngine::GetInstance().Start(client_id_);
  lan_port_ = QuicEngine::GetInstance().Port();
  Mul::GetInstance().SetLanPort(lan_port_);
  WssClient::GetInstance().SetLanPort(lan_port_);
  WssClient::GetInstance().SetPunchHandler([this](const PeerInfo &info) {
    if (info.online) {
      PunchBack(info);
    }
  });
  running_ = true;
  LOG_INFO("msg lan listen {}", lan_port_);
}

void Msg::Shutdown() {
  if (!started_) {
    return;
  }
  started_ = false;
  running_ = false;
  QuicEngine::GetInstance().Stop();
  UdpServer::GetInstance().SetHandler(nullptr);
  UdpClient::GetInstance().SetHandler(nullptr);
  TcpClient::GetInstance().SetHandler(nullptr);
  UdpServer::GetInstance().Stop();
  {
    std::lock_guard<std::mutex> lock(mu_);
    quic_conns_.clear();
    pending_quic_.clear();
    udp_peers_.clear();
    tcp_peers_.clear();
    tcp_addrs_.clear();
  }
  lan_port_ = 0;
}

void Msg::SetBusinessHandler(
    std::function<void(const std::string &payload)> handler) {
  std::lock_guard<std::mutex> lock(mu_);
  business_handler_ = std::move(handler);
}

void Msg::SetMediaHandler(
    std::function<void(const std::string &, const std::string &,
                       const std::string &, const std::string &)>
        handler) {
  QuicEngine::GetInstance().SetMediaHandler(std::move(handler));
}

void Msg::SetMediaProgressHandler(
    std::function<void(const std::string &, const std::string &,
                       const std::string &, std::uint32_t, std::uint32_t)>
        handler) {
  QuicEngine::GetInstance().SetMediaProgressHandler(std::move(handler));
}

void Msg::SetMediaSendProgressHandler(
    std::function<void(const std::string &, const std::string &,
                       const std::string &, std::uint32_t, std::uint32_t)>
        handler) {
  QuicEngine::GetInstance().SetMediaSendProgressHandler(std::move(handler));
}

void Msg::SetStreamHandler(
    std::function<void(const std::string &, int, const std::uint8_t *,
                       std::uint32_t)>
        handler) {
  QuicEngine::GetInstance().SetStreamHandler(std::move(handler));
}

unsigned short Msg::LanPort() const { return lan_port_; }

std::shared_ptr<QuicConn> Msg::FindQuic(const std::string &account_id) {
  std::lock_guard<std::mutex> lock(mu_);
  const auto found = quic_conns_.find(account_id);
  if (found == quic_conns_.end() || !found->second || !found->second->Ready()) {
    return nullptr;
  }
  if (found->second->Via() == "TCP" &&
      !TcpClient::GetInstance().HasPeer(found->second->PeerIp(),
                                        found->second->PeerPort())) {
    return nullptr;
  }
  return found->second;
}

void Msg::DropQuic(const std::string &account_id) {
  std::shared_ptr<QuicConn> conn;
  {
    std::lock_guard<std::mutex> lock(mu_);
    const auto found = quic_conns_.find(account_id);
    if (found == quic_conns_.end()) {
      return;
    }
    conn = found->second;
    quic_conns_.erase(found);
  }
  if (conn) {
    conn->Close();
  }
}

bool Msg::ConnectQuic(const std::string &account_id, const std::string &ip,
                      unsigned short port, bool ipv6, const std::string &via,
                      bool punch) {
  auto conn = std::make_shared<QuicConn>(client_id_);
  {
    std::lock_guard<std::mutex> lock(mu_);
    quic_conns_[account_id] = conn;
  }
  const bool ok = punch ? conn->ConnectPunched(account_id, ip, port, via)
                        : conn->Connect(account_id, ip, port, ipv6, via);
  if (ok) {
    return true;
  }
  std::lock_guard<std::mutex> lock(mu_);
  const auto found = quic_conns_.find(account_id);
  if (found != quic_conns_.end() && found->second == conn) {
    quic_conns_.erase(found);
  }
  return false;
}

bool Msg::EnsureQuic(const std::string &account_id, std::string *via,
                     std::string *error) {
  std::lock_guard<std::mutex> connect_lock(connect_mu_);
  if (auto conn = FindQuic(account_id)) {
    if (via != nullptr) {
      *via = conn->Via();
    }
    return true;
  }

  std::string lan_ip;
  unsigned short lan_port = 0;
  if (FindLan(account_id, &lan_ip, &lan_port)) {
    LOG_INFO("ensure quic lan {} {}:{}", account_id, lan_ip, lan_port);
    if (ConnectQuic(account_id, lan_ip, lan_port, false, "LAN", false)) {
      if (via != nullptr) {
        *via = "LAN";
      }
      return true;
    }
    LOG_ERROR("ensure quic lan connect failed {} {}:{}", account_id, lan_ip,
              lan_port);
  } else {
    LOG_INFO("ensure quic lan miss {}", account_id);
  }

  for (int i = 0; i < 20; ++i) {
    std::string public_ip;
    unsigned short public_port = 0;
    if (WssClient::GetInstance().GetPublicAddress(&public_ip, &public_port)) {
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  WssClient::GetInstance().ReportAddress();

  PeerInfo peer;
  if (!WssClient::GetInstance().QueryPeer(account_id, &peer)) {
    LOG_ERROR("peer query failed {}", account_id);
    if (error != nullptr) {
      *error = "无法建立连接";
    }
    return false;
  }
  if (!peer.online) {
    LOG_ERROR("用户{}不在线", account_id);
    if (error != nullptr) {
      *error = "用户" + account_id + "不在线";
    }
    return false;
  }
  LOG_INFO("ensure quic peer {} udp {}:{} tcp {}:{} [{}]:{}", account_id, peer.ipv4,
           peer.ipv4_port, peer.tcp_ip, peer.tcp_port, peer.ipv6, peer.ipv6_port);
  if (!peer.ipv6.empty() && peer.ipv6_port != 0) {
    LOG_INFO("ensure quic ipv6 {} [{}]:{}", account_id, peer.ipv6, peer.ipv6_port);
    if (ConnectQuic(account_id, peer.ipv6, peer.ipv6_port, true, "IPV6", false)) {
      if (via != nullptr) {
        *via = "IPV6";
      }
      return true;
    }
    LOG_ERROR("ensure quic ipv6 connect failed {} [{}]:{}", account_id, peer.ipv6,
              peer.ipv6_port);
  } else {
    LOG_INFO("ensure quic ipv6 miss {} [{}]:{}", account_id, peer.ipv6,
             peer.ipv6_port);
  }
  {
    std::string tcp_ip;
    unsigned short tcp_port = 0;
    if (FindTcp(account_id, &tcp_ip, &tcp_port) &&
        TcpClient::GetInstance().HasPeer(tcp_ip, tcp_port)) {
      LOG_INFO("ensure quic tcp {} {}:{}", account_id, tcp_ip, tcp_port);
      if (ConnectQuic(account_id, tcp_ip, tcp_port, false, "TCP", true)) {
        if (via != nullptr) {
          *via = "TCP";
        }
        return true;
      }
      LOG_ERROR("ensure quic tcp connect failed {} {}:{}", account_id, tcp_ip,
                tcp_port);
    }
  }
  if (peer.ipv4_port != 0 && !peer.ipv4.empty()) {
    LOG_INFO("ensure quic udp punch {} {}:{}", account_id, peer.ipv4,
             peer.ipv4_port);
    if (!PunchAndWait(peer)) {
      LOG_ERROR("ensure quic udp punch failed {} {}:{}", account_id, peer.ipv4,
                peer.ipv4_port);
    } else if (ConnectQuic(account_id, peer.ipv4, peer.ipv4_port, false, "UDP",
                           true)) {
      if (via != nullptr) {
        *via = "UDP";
      }
      return true;
    } else {
      LOG_ERROR("ensure quic peer connect failed {} {}:{}", account_id, peer.ipv4,
                peer.ipv4_port);
    }
  } else {
    LOG_INFO("ensure quic udp miss {} {}:{}", account_id, peer.ipv4,
             peer.ipv4_port);
  }
  for (int i = 0; i < 20; ++i) {
    std::string public_tcp_ip;
    unsigned short public_tcp_port = 0;
    if (WssClient::GetInstance().GetPublicTcpAddress(&public_tcp_ip,
                                                     &public_tcp_port)) {
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  WssClient::GetInstance().ReportAddress();
  if (peer.tcp_port != 0 && !peer.tcp_ip.empty()) {
    LOG_INFO("ensure quic tcp punch {} {}:{}", account_id, peer.tcp_ip,
             peer.tcp_port);
    if (!PunchTcpAndWait(peer)) {
      LOG_ERROR("ensure quic tcp punch failed {} {}:{}", account_id, peer.tcp_ip,
                peer.tcp_port);
    } else if (ConnectQuic(account_id, peer.tcp_ip, peer.tcp_port, false, "TCP",
                           true)) {
      if (via != nullptr) {
        *via = "TCP";
      }
      return true;
    } else {
      LOG_ERROR("ensure quic tcp connect failed {} {}:{}", account_id,
                peer.tcp_ip, peer.tcp_port);
    }
  } else {
    LOG_INFO("ensure quic tcp miss {} {}:{}", account_id, peer.tcp_ip,
             peer.tcp_port);
  }
  if (error != nullptr) {
    *error = "无法建立连接";
  }
  return false;
}

std::string Msg::Send(const std::string &account_id, std::string payload) {
  if (!running_) {
    throw std::runtime_error("not connected");
  }
  if (account_id.empty() || payload.empty()) {
    throw std::runtime_error("invalid send");
  }
  std::string via;
  std::string error;
  auto conn = FindQuic(account_id);
  if ((!conn && EnsureQuic(account_id, &via, &error))) {
    conn = FindQuic(account_id);
  } else if (conn && via.empty()) {
    via = conn->Via();
  }
  if (conn && conn->SendAppMessage(payload)) {
    return via.empty() ? "LAN" : via;
  }
  if (conn) {
    DropQuic(account_id);
    via.clear();
    error.clear();
    if (EnsureQuic(account_id, &via, &error)) {
      conn = FindQuic(account_id);
      if (conn && conn->SendAppMessage(payload)) {
        return via.empty() ? "LAN" : via;
      }
    }
  }
  throw std::runtime_error(error.empty() ? "无法建立连接" : error);
}

std::string Msg::SendMedia(const std::string &account_id,
                           const std::string &kind, const std::string &name,
                           const std::string &bytes) {
  if (!running_) {
    throw std::runtime_error("not connected");
  }
  if (account_id.empty() || kind.empty() || name.empty() || bytes.empty()) {
    throw std::runtime_error("invalid media");
  }
  std::string via;
  std::string error;
  auto conn = FindQuic(account_id);
  if ((!conn && EnsureQuic(account_id, &via, &error))) {
    conn = FindQuic(account_id);
  } else if (conn && via.empty()) {
    via = conn->Via();
  }
  if (conn && conn->SendMedia(kind, name, bytes)) {
    return via.empty() ? "LAN" : via;
  }
  if (conn) {
    DropQuic(account_id);
    via.clear();
    error.clear();
    if (EnsureQuic(account_id, &via, &error)) {
      conn = FindQuic(account_id);
      if (conn && conn->SendMedia(kind, name, bytes)) {
        return via.empty() ? "LAN" : via;
      }
    }
  }
  throw std::runtime_error(error.empty() ? "quic media send failed" : error);
}

bool Msg::SendRealtime(const std::string &account_id, int kind,
                       const std::uint8_t *data, std::uint32_t size) {
  if (!running_ || account_id.empty() || (kind != 1 && kind != 2)) {
    return false;
  }
  std::string via;
  std::string error;
  auto conn = FindQuic(account_id);
  if (!conn && EnsureQuic(account_id, &via, &error)) {
    conn = FindQuic(account_id);
  }
  if (conn && conn->SendRealtime(kind, data, size)) {
    return true;
  }
  if (!conn) {
    return false;
  }
  DropQuic(account_id);
  if (!EnsureQuic(account_id, &via, &error)) {
    return false;
  }
  conn = FindQuic(account_id);
  return conn && conn->SendRealtime(kind, data, size);
}

bool Msg::FindLan(const std::string &account_id, std::string *ipv4,
                  unsigned short *port) {
  const auto users = Mul::GetInstance().GetUsers();
  for (const auto &user : users) {
    if (user.client_id == account_id && !user.lan_ipv4.empty() &&
        user.lan_port != 0) {
      *ipv4 = user.lan_ipv4;
      *port = user.lan_port;
      return true;
    }
  }
  LOG_INFO("find lan miss {} users={}", account_id, users.size());
  for (const auto &user : users) {
    LOG_INFO("find lan user {} {}:{}", user.client_id, user.lan_ipv4,
             user.lan_port);
  }
  return false;
}

void Msg::Punch(const PeerInfo &info) {
  if (info.ipv4.empty() || info.ipv4_port == 0) {
    return;
  }
  hybrid::udp::Punch punch;
  punch.set_client_id(client_id_);
  const auto bytes = EncodeDatagram(hybrid::udp::DATAGRAM_TYPE_PUNCH, punch);
  if (bytes.empty()) {
    LOG_ERROR("punch encode failed {} {}:{}", info.client_id, info.ipv4,
              info.ipv4_port);
    return;
  }
  LOG_INFO("punch send {} local {} remote {}:{} bytes={}", info.client_id,
           UdpClient::GetInstance().LocalPort(), info.ipv4, info.ipv4_port,
           bytes.size());
  UdpClient::GetInstance().SendTo(info.ipv4, info.ipv4_port, bytes);
}

void Msg::PunchBack(const PeerInfo &info) {
  if ((info.ipv4.empty() || info.ipv4_port == 0) &&
      (info.tcp_ip.empty() || info.tcp_port == 0)) {
    LOG_ERROR("punch notify missing address {}", info.client_id);
    return;
  }
  if (!info.ipv4.empty() && info.ipv4_port != 0) {
    LOG_INFO("punch back {} local {} remote {}:{}", info.client_id,
             UdpClient::GetInstance().LocalPort(), info.ipv4, info.ipv4_port);
    std::thread([this, info] {
      const auto deadline = std::chrono::steady_clock::now() + kPunchTimeout;
      while (running_ && std::chrono::steady_clock::now() < deadline) {
        Punch(info);
        std::unique_lock<std::mutex> lock(punch_mu);
        punch_cv.wait_for(lock, std::chrono::milliseconds(200));
        std::lock_guard<std::mutex> peers_lock(mu_);
        if (udp_peers_.find(info.client_id) != udp_peers_.end()) {
          LOG_INFO("punch back ok {}", info.client_id);
          return;
        }
      }
      LOG_ERROR("punch back timeout {} {}:{}", info.client_id, info.ipv4,
                info.ipv4_port);
    }).detach();
  }
  PunchTcpBack(info);
}

void Msg::PunchTcp(const PeerInfo &info) {
  if (info.tcp_ip.empty() || info.tcp_port == 0) {
    return;
  }
  hybrid::udp::Punch punch;
  punch.set_client_id(client_id_);
  const auto bytes = EncodeDatagram(hybrid::udp::DATAGRAM_TYPE_PUNCH, punch);
  if (bytes.empty()) {
    LOG_ERROR("tcp punch encode failed {} {}:{}", info.client_id, info.tcp_ip,
              info.tcp_port);
    return;
  }
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (tcp_peers_.find(info.client_id) == tcp_peers_.end()) {
      tcp_addrs_[info.client_id] = {info.tcp_ip, info.tcp_port};
    }
  }
  LOG_INFO("tcp punch send {} local {} remote {}:{} bytes={}", info.client_id,
           TcpClient::GetInstance().LocalPort(), info.tcp_ip, info.tcp_port,
           bytes.size());
  TcpClient::GetInstance().PunchTo(info.tcp_ip, info.tcp_port, bytes);
}

void Msg::PunchTcpBack(const PeerInfo &info) {
  if (info.tcp_ip.empty() || info.tcp_port == 0) {
    return;
  }
  LOG_INFO("tcp punch back {} local {} remote {}:{}", info.client_id,
           TcpClient::GetInstance().LocalPort(), info.tcp_ip, info.tcp_port);
  std::thread([this, info] {
    const auto deadline = std::chrono::steady_clock::now() + kPunchTimeout;
    while (running_ && std::chrono::steady_clock::now() < deadline) {
      PunchTcp(info);
      std::unique_lock<std::mutex> lock(punch_mu);
      punch_cv.wait_for(lock, std::chrono::milliseconds(200));
      std::lock_guard<std::mutex> peers_lock(mu_);
      if (tcp_peers_.find(info.client_id) != tcp_peers_.end()) {
        LOG_INFO("tcp punch back ok {}", info.client_id);
        return;
      }
    }
    LOG_ERROR("tcp punch back timeout {} {}:{}", info.client_id, info.tcp_ip,
              info.tcp_port);
  }).detach();
}

bool Msg::PunchTcpAndWait(const PeerInfo &info) {
  if (info.tcp_ip.empty() || info.tcp_port == 0) {
    return false;
  }
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (tcp_peers_.find(info.client_id) != tcp_peers_.end()) {
      if (tcp_addrs_.find(info.client_id) == tcp_addrs_.end()) {
        tcp_addrs_[info.client_id] = {info.tcp_ip, info.tcp_port};
      }
      const auto addr = tcp_addrs_[info.client_id];
      if (TcpClient::GetInstance().HasPeer(addr.first, addr.second)) {
        return true;
      }
      tcp_peers_.erase(info.client_id);
    }
  }
  LOG_INFO("tcp punch start {} local {} remote {}:{}", info.client_id,
           TcpClient::GetInstance().LocalPort(), info.tcp_ip, info.tcp_port);
  WssClient::GetInstance().RequestPunch(info.client_id);
  const auto deadline = std::chrono::steady_clock::now() + kPunchTimeout;
  while (std::chrono::steady_clock::now() < deadline) {
    PunchTcp(info);
    std::unique_lock<std::mutex> lock(punch_mu);
    punch_cv.wait_for(lock, std::chrono::milliseconds(200));
    std::lock_guard<std::mutex> peers_lock(mu_);
    if (tcp_peers_.find(info.client_id) != tcp_peers_.end()) {
      LOG_INFO("tcp punch ok {}", info.client_id);
      return true;
    }
  }
  LOG_ERROR("tcp punch timeout {} {}:{}", info.client_id, info.tcp_ip,
            info.tcp_port);
  return false;
}

bool Msg::FindTcp(const std::string &account_id, std::string *ip,
                  unsigned short *port) {
  std::lock_guard<std::mutex> lock(mu_);
  if (tcp_peers_.find(account_id) == tcp_peers_.end()) {
    return false;
  }
  const auto found = tcp_addrs_.find(account_id);
  if (found == tcp_addrs_.end() || found->second.first.empty() ||
      found->second.second == 0) {
    return false;
  }
  if (ip != nullptr) {
    *ip = found->second.first;
  }
  if (port != nullptr) {
    *port = found->second.second;
  }
  return true;
}

bool Msg::PunchAndWait(const PeerInfo &info) {
  if (info.ipv4.empty() || info.ipv4_port == 0) {
    return false;
  }
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (udp_peers_.find(info.client_id) != udp_peers_.end()) {
      return true;
    }
  }
  LOG_INFO("punch start {} local {} remote {}:{}", info.client_id,
           UdpClient::GetInstance().LocalPort(), info.ipv4, info.ipv4_port);
  WssClient::GetInstance().RequestPunch(info.client_id);
  const auto deadline = std::chrono::steady_clock::now() + kPunchTimeout;
  while (std::chrono::steady_clock::now() < deadline) {
    Punch(info);
    std::unique_lock<std::mutex> lock(punch_mu);
    punch_cv.wait_for(lock, std::chrono::milliseconds(200));
    std::lock_guard<std::mutex> peers_lock(mu_);
    if (udp_peers_.find(info.client_id) != udp_peers_.end()) {
      LOG_INFO("punch ok {}", info.client_id);
      return true;
    }
  }
  LOG_ERROR("punch timeout {} {}:{}", info.client_id, info.ipv4, info.ipv4_port);
  return false;
}

void Msg::OnQuicAccepted(std::shared_ptr<QuicConn> conn) {
  if (!conn) {
    return;
  }
  std::lock_guard<std::mutex> lock(mu_);
  pending_quic_.push_back(std::move(conn));
}

void Msg::PumpQuic() {
  std::vector<std::shared_ptr<QuicConn>> pending;
  std::vector<std::shared_ptr<QuicConn>> conns;
  {
    std::lock_guard<std::mutex> lock(mu_);
    pending = pending_quic_;
    for (const auto &item : quic_conns_) {
      if (item.second) {
        conns.push_back(item.second);
      }
    }
  }
  for (const auto &conn : pending) {
    conn->Pump();
  }
  for (const auto &conn : conns) {
    conn->Pump();
  }

  std::vector<std::shared_ptr<QuicConn>> dead;
  {
    std::lock_guard<std::mutex> lock(mu_);
    for (auto it = pending_quic_.begin(); it != pending_quic_.end();) {
      if ((*it)->Closed()) {
        dead.push_back(*it);
        it = pending_quic_.erase(it);
        continue;
      }
      if (!(*it)->Ready()) {
        ++it;
        continue;
      }
      const std::string account_id = (*it)->AccountId();
      const auto found = quic_conns_.find(account_id);
      if (found == quic_conns_.end() || !found->second ||
          !found->second->Ready()) {
        quic_conns_[account_id] = *it;
      }
      it = pending_quic_.erase(it);
    }
    for (auto it = quic_conns_.begin(); it != quic_conns_.end();) {
      auto &conn = it->second;
      const bool tcp_gone =
          conn && conn->Via() == "TCP" &&
          !TcpClient::GetInstance().HasPeer(conn->PeerIp(), conn->PeerPort());
      if (!conn || conn->Closed() || tcp_gone) {
        if (conn) {
          dead.push_back(conn);
        }
        it = quic_conns_.erase(it);
        continue;
      }
      ++it;
    }
  }
  for (const auto &conn : dead) {
    conn->Close();
  }
}

std::shared_ptr<QuicConn> Msg::FindPunchConn(const std::string &ip,
                                            unsigned short port) {
  std::lock_guard<std::mutex> lock(mu_);
  for (const auto &item : quic_conns_) {
    if (item.second && item.second->UsesPunch() &&
        item.second->MatchesPeer(ip, port)) {
      return item.second;
    }
  }
  return nullptr;
}

void Msg::OnWanPacket(const std::string &ip, unsigned short port,
                      const std::string &bytes) {
  hybrid::udp::Datagram datagram;
  if (!bytes.empty() &&
      bytes.size() <= static_cast<std::size_t>(std::numeric_limits<int>::max()) &&
      datagram.ParseFromArray(bytes.data(), static_cast<int>(bytes.size())) &&
      (datagram.type() == hybrid::udp::DATAGRAM_TYPE_PUNCH ||
       datagram.type() == hybrid::udp::DATAGRAM_TYPE_PUNCH_ACK)) {
    OnUdpPacket(ip, port, bytes);
    return;
  }
  if (auto conn = FindPunchConn(ip, port)) {
    conn->OnDatagram(ip, port, bytes);
    return;
  }
  LOG_INFO("wan udp quic {}:{} bytes={}", ip, port, bytes.size());
  QuicEngine::GetInstance().OnWanDatagram(ip, port, bytes);
}

void Msg::OnUdpPacket(const std::string &ip, unsigned short port,
                      const std::string &bytes) {
  if (bytes.empty() || bytes.size() > static_cast<std::size_t>(
                                          std::numeric_limits<int>::max())) {
    return;
  }
  hybrid::udp::Datagram datagram;
  if (!datagram.ParseFromArray(bytes.data(), static_cast<int>(bytes.size()))) {
    OnWanPacket(ip, port, bytes);
    return;
  }

  if (datagram.type() == hybrid::udp::DATAGRAM_TYPE_PUNCH) {
    hybrid::udp::Punch punch;
    if (!punch.ParseFromString(datagram.payload()) ||
        !IsClientId(punch.client_id())) {
      LOG_ERROR("punch invalid {}:{} id={}", ip, port, punch.client_id());
      return;
    }
    LOG_INFO("punch recv {} {}:{}", punch.client_id(), ip, port);
    {
      std::lock_guard<std::mutex> lock(mu_);
      udp_peers_[punch.client_id()] = true;
    }
    punch_cv.notify_all();
    hybrid::udp::Punch ack;
    ack.set_client_id(client_id_);
    const auto reply =
        EncodeDatagram(hybrid::udp::DATAGRAM_TYPE_PUNCH_ACK, ack);
    if (!reply.empty()) {
      LOG_INFO("punch ack send {} {}:{}", punch.client_id(), ip, port);
      UdpClient::GetInstance().SendTo(ip, port, reply);
    }
    return;
  }
  if (datagram.type() == hybrid::udp::DATAGRAM_TYPE_PUNCH_ACK) {
    hybrid::udp::Punch ack;
    if (!ack.ParseFromString(datagram.payload()) ||
        !IsClientId(ack.client_id())) {
      LOG_ERROR("punch ack invalid {}:{} id={}", ip, port, ack.client_id());
      return;
    }
    LOG_INFO("punch ack recv {} {}:{}", ack.client_id(), ip, port);
    {
      std::lock_guard<std::mutex> lock(mu_);
      udp_peers_[ack.client_id()] = true;
    }
    punch_cv.notify_all();
    return;
  }
  OnWanPacket(ip, port, bytes);
}

void Msg::OnWanTcpPacket(const std::string &ip, unsigned short port,
                         const std::string &bytes) {
  if (auto conn = FindPunchConn(ip, port)) {
    conn->OnDatagram(ip, port, bytes);
    return;
  }
  LOG_INFO("wan tcp quic {}:{} bytes={}", ip, port, bytes.size());
  QuicEngine::GetInstance().OnWanTcpDatagram(ip, port, bytes);
}

void Msg::OnTcpPacket(const std::string &ip, unsigned short port,
                      const std::string &bytes) {
  if (bytes.empty() || bytes.size() > static_cast<std::size_t>(
                                          std::numeric_limits<int>::max())) {
    return;
  }
  hybrid::udp::Datagram datagram;
  if (!datagram.ParseFromArray(bytes.data(), static_cast<int>(bytes.size())) ||
      (datagram.type() != hybrid::udp::DATAGRAM_TYPE_PUNCH &&
       datagram.type() != hybrid::udp::DATAGRAM_TYPE_PUNCH_ACK)) {
    OnWanTcpPacket(ip, port, bytes);
    return;
  }

  if (datagram.type() == hybrid::udp::DATAGRAM_TYPE_PUNCH) {
    hybrid::udp::Punch punch;
    if (!punch.ParseFromString(datagram.payload()) ||
        !IsClientId(punch.client_id())) {
      LOG_ERROR("tcp punch invalid {}:{} id={}", ip, port, punch.client_id());
      return;
    }
    LOG_INFO("tcp punch recv {} {}:{}", punch.client_id(), ip, port);
    {
      std::lock_guard<std::mutex> lock(mu_);
      tcp_peers_[punch.client_id()] = true;
      tcp_addrs_[punch.client_id()] = {ip, port};
    }
    punch_cv.notify_all();
    hybrid::udp::Punch ack;
    ack.set_client_id(client_id_);
    const auto reply =
        EncodeDatagram(hybrid::udp::DATAGRAM_TYPE_PUNCH_ACK, ack);
    if (!reply.empty()) {
      LOG_INFO("tcp punch ack send {} {}:{}", punch.client_id(), ip, port);
      TcpClient::GetInstance().PunchTo(ip, port, reply);
    }
    return;
  }
  if (datagram.type() == hybrid::udp::DATAGRAM_TYPE_PUNCH_ACK) {
    hybrid::udp::Punch ack;
    if (!ack.ParseFromString(datagram.payload()) ||
        !IsClientId(ack.client_id())) {
      LOG_ERROR("tcp punch ack invalid {}:{} id={}", ip, port, ack.client_id());
      return;
    }
    LOG_INFO("tcp punch ack recv {} {}:{}", ack.client_id(), ip, port);
    {
      std::lock_guard<std::mutex> lock(mu_);
      tcp_peers_[ack.client_id()] = true;
      tcp_addrs_[ack.client_id()] = {ip, port};
    }
    punch_cv.notify_all();
    return;
  }
  OnWanTcpPacket(ip, port, bytes);
}

void Msg::Deliver(const std::string &payload) {
  std::function<void(const std::string &)> handler;
  {
    std::lock_guard<std::mutex> lock(mu_);
    handler = business_handler_;
  }
  if (handler) {
    handler(payload);
  }
}

bool Msg::IsClientId(const std::string &id) const {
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
