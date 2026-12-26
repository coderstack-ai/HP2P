#include "udp_server.h"

#include "logger.h"
#include "mul.h"
#include "udp_client.h"
#include "wss_client.h"

#include <boost/asio/ip/address.hpp>
#include <boost/asio/ip/udp.hpp>
#include <boost/asio/ip/v6_only.hpp>

#include <cstring>
#include <random>
#include <stdexcept>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <unistd.h>
#endif

namespace {

constexpr unsigned short kMinPort = 10000;
constexpr unsigned short kMaxPort = 20000;

std::string AddressString(const boost::asio::ip::address &address) {
  if (address.is_v6() && address.to_v6().is_v4_mapped()) {
    return boost::asio::ip::make_address_v4(boost::asio::ip::v4_mapped,
                                           address.to_v6())
        .to_string();
  }
  return address.to_string();
}

boost::asio::ip::udp::endpoint DualStackEndpoint(const std::string &ip,
                                                 unsigned short port) {
  boost::system::error_code ec;
  auto address = boost::asio::ip::make_address(ip, ec);
  if (ec) {
    return {};
  }
  if (address.is_v4()) {
    address = boost::asio::ip::make_address_v6(boost::asio::ip::v4_mapped,
                                              address.to_v4());
  }
  return {address, port};
}

int BindDualStack(unsigned short *port) {
  std::random_device device;
  std::mt19937 generator(device());
  std::uniform_int_distribution<unsigned short> dist(kMinPort, kMaxPort);

  constexpr int kMaxAttempts = kMaxPort - kMinPort + 1;
  for (int attempt = 0; attempt < kMaxAttempts; ++attempt) {
    const unsigned short candidate = dist(generator);
    boost::asio::io_context ioc;
    boost::asio::ip::udp::socket socket(ioc);
    boost::system::error_code ec;
    socket.open(boost::asio::ip::udp::v6(), ec);
    if (ec) {
      return -1;
    }
    socket.set_option(boost::asio::ip::v6_only(false), ec);
    socket.bind(
        boost::asio::ip::udp::endpoint(boost::asio::ip::udp::v6(), candidate),
        ec);
    if (ec) {
      continue;
    }
    socket.non_blocking(false, ec);
    const auto local = socket.local_endpoint(ec);
    if (ec) {
      return -1;
    }
    *port = local.port();
    const int fd = static_cast<int>(socket.native_handle());
    socket.release();
    return fd;
  }
  return -1;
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

} // namespace

UdpServer &UdpServer::GetInstance() {
  static UdpServer instance;
  return instance;
}

UdpServer::~UdpServer() { Stop(); }

void UdpServer::Start() {
  if (running_) {
    return;
  }
  closing_ = false;
  fd_ = BindDualStack(&port_);
  if (fd_ < 0) {
    throw std::runtime_error("udp server bind failed");
  }
  running_ = true;
  worker_ = std::thread([this] { RecvLoop(); });
  Mul::GetInstance().SetLanPort(port_);
  WssClient::GetInstance().SetLanPort(port_);
  UdpClient::GetInstance().SetLanPort(port_);
  LOG_INFO("udp server listen {}", port_);
}

unsigned short UdpServer::Port() const { return port_; }

void UdpServer::Stop() {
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

void UdpServer::SendTo(const std::string &ip, unsigned short port,
                       const std::string &bytes) {
  if (!running_ || fd_ < 0 || ip.empty() || port == 0 || bytes.empty()) {
    return;
  }
  const auto endpoint = DualStackEndpoint(ip, port);
  if (endpoint.port() == 0) {
    return;
  }
  sockaddr_in6 addr{};
  addr.sin6_family = AF_INET6;
  addr.sin6_port = htons(port);
  const auto bytes_addr = endpoint.address().to_v6().to_bytes();
  std::memcpy(&addr.sin6_addr, bytes_addr.data(), bytes_addr.size());
  std::lock_guard<std::mutex> lock(send_mu_);
  sendto(fd_, bytes.data(), static_cast<int>(bytes.size()), 0,
         reinterpret_cast<sockaddr *>(&addr), sizeof(addr));
}

void UdpServer::SetHandler(
    std::function<void(const std::string &ip, unsigned short port,
                       const std::string &bytes)>
        handler) {
  std::lock_guard<std::mutex> lock(handler_mu_);
  handler_ = std::move(handler);
}

void UdpServer::Dispatch(const std::string &ip, unsigned short port,
                         const std::string &bytes) {
  std::function<void(const std::string &, unsigned short, const std::string &)>
      handler;
  {
    std::lock_guard<std::mutex> lock(handler_mu_);
    handler = handler_;
  }
  if (handler) {
    handler(ip, port, bytes);
  }
}

void UdpServer::RecvLoop() {
  std::vector<char> buffer(65535);
  while (!closing_) {
    sockaddr_in6 remote{};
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
    boost::asio::ip::address_v6::bytes_type raw{};
    std::memcpy(raw.data(), &remote.sin6_addr, raw.size());
    const auto address = boost::asio::ip::address_v6(raw, remote.sin6_scope_id);
    std::string ip = AddressString(address);
    unsigned short port = ntohs(remote.sin6_port);
    std::string bytes(buffer.data(), static_cast<std::size_t>(n));
    if ((ip == "127.0.0.1" || ip == "::1") && bytes.size() >= 7 &&
        bytes.compare(0, 4, "HP2F") == 0) {
      const auto relay_port = static_cast<unsigned short>(
          (static_cast<unsigned char>(bytes[4]) << 8) |
          static_cast<unsigned char>(bytes[5]));
      const auto ip_len = static_cast<unsigned char>(bytes[6]);
      if (relay_port != 0 && ip_len > 0 &&
          bytes.size() >= static_cast<std::size_t>(7 + ip_len)) {
        ip = bytes.substr(7, ip_len);
        port = relay_port;
        bytes.erase(0, 7 + ip_len);
      }
    }
    Dispatch(ip, port, bytes);
  }
}
