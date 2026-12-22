#include "mul_receiver.h"

#include "json.hpp"
#include "logger.h"

#include <boost/asio/ip/multicast.hpp>

#include <chrono>
#include <stdexcept>

MulReceiver& MulReceiver::GetInstance() {
  static MulReceiver instance;
  return instance;
}

MulReceiver::MulReceiver() : socket_(ioc_) {}

MulReceiver::~MulReceiver() { StopWorker(); }

void MulReceiver::StopWorker() {
  closing_ = true;
  work_.reset();
  ioc_.stop();
  boost::system::error_code ec;
  if (socket_.is_open()) {
    socket_.close(ec);
  }
  if (worker_.joinable()) {
    worker_.join();
  }
  running_.store(false);
}

void MulReceiver::Start(const std::string& group, unsigned short port,
                        const std::string& client_id, const std::string& broadcast_type,
                        const std::string& server_name) {
  {
    std::lock_guard<std::mutex> lock(mu_);
    client_id_ = client_id;
    broadcast_type_ = broadcast_type;
    server_name_ = server_name;
  }
  if (running_.exchange(true)) {
    return;
  }
  if (port == 0) {
    running_.store(false);
    throw std::runtime_error("invalid multicast port");
  }

  boost::system::error_code address_ec;
  const auto address = boost::asio::ip::make_address_v4(group, address_ec);
  if (address_ec || !address.is_multicast()) {
    running_.store(false);
    throw std::runtime_error("invalid multicast address");
  }

  closing_ = false;
  ioc_.restart();

  boost::system::error_code ec;
  socket_.open(boost::asio::ip::udp::v4(), ec);
  if (ec) {
    running_.store(false);
    FailStart("mul open", ec);
  }
  socket_.set_option(boost::asio::socket_base::reuse_address(true), ec);
  if (ec) {
    const auto option_ec = ec;
    socket_.close(ec);
    running_.store(false);
    FailStart("mul reuse", option_ec);
  }
  socket_.bind(boost::asio::ip::udp::endpoint(boost::asio::ip::udp::v4(), port), ec);
  if (ec) {
    const auto bind_ec = ec;
    socket_.close(ec);
    running_.store(false);
    FailStart("mul bind", bind_ec);
  }
  socket_.set_option(boost::asio::ip::multicast::join_group(address), ec);
  if (ec) {
    const auto join_ec = ec;
    socket_.close(ec);
    running_.store(false);
    FailStart("mul join", join_ec);
  }

  work_ = std::make_unique<boost::asio::executor_work_guard<boost::asio::io_context::executor_type>>(
      ioc_.get_executor());
  DoReceive();
  worker_ = std::thread([this] { ioc_.run(); });
  LOG_INFO("mul recv {}:{}", group, port);
}

std::vector<MulClient> MulReceiver::GetUsers() {
  std::lock_guard<std::mutex> lock(mu_);
  ExpireUsers(NowMs());
  std::vector<MulClient> users;
  users.reserve(users_.size());
  for (const auto& entry : users_) {
    users.push_back(entry.second);
  }
  return users;
}

void MulReceiver::DoReceive() {
  if (closing_) {
    return;
  }
  socket_.async_receive_from(
      boost::asio::buffer(buffer_), remote_,
      [this](const boost::system::error_code& ec, std::size_t bytes) { OnReceive(ec, bytes); });
}

void MulReceiver::OnReceive(const boost::system::error_code& ec, std::size_t bytes) {
  if (closing_) {
    return;
  }
  if (ec) {
    if (ec != boost::asio::error::operation_aborted) {
      LOG_INFO("mul recv: {}", ec.message());
      DoReceive();
    }
    return;
  }

  const auto from = remote_.address().to_string() + ":" + std::to_string(remote_.port());
  LOG_INFO("{} mul", from);
  HandlePayload(std::string(buffer_.data(), bytes), remote_.address().to_string());
  DoReceive();
}

void MulReceiver::HandlePayload(const std::string& payload, const std::string& ipv4) {
  if (payload.rfind(packet_header_, 0) != 0) {
    return;
  }
  const auto body = nlohmann::json::parse(payload.substr(packet_header_.size()), nullptr, false);
  if (body.is_discarded() || !body.contains("id") || !body["id"].is_string()) {
    return;
  }
  const std::string client_id = body["id"].get<std::string>();
  std::string display_name;
  if (body.contains("name") && body["name"].is_string()) {
    display_name = body["name"].get<std::string>();
  }
  std::string broadcast_type;
  if (body.contains("type") && body["type"].is_string()) {
    broadcast_type = body["type"].get<std::string>();
  }
  std::string server_name;
  if (body.contains("server") && body["server"].is_string()) {
    server_name = body["server"].get<std::string>();
  }
  if (client_id.empty() || !IsClientId(client_id) || display_name.size() > 127) {
    return;
  }
  std::lock_guard<std::mutex> lock(mu_);
  if (client_id == client_id_ || broadcast_type != broadcast_type_ ||
      server_name != server_name_) {
    return;
  }
  unsigned short lan_port = 0;
  if (body.contains("lan_port") && body["lan_port"].is_number()) {
    const auto port = body["lan_port"].get<int>();
    if (port > 0 && port <= 65535) {
      lan_port = static_cast<unsigned short>(port);
    }
  }
  MulClient& user = users_[client_id];
  user.client_id = client_id;
  user.display_name = display_name;
  user.lan_ipv4 = ipv4;
  user.lan_port = lan_port;
  user.seen_at_ms = NowMs();
}

void MulReceiver::ExpireUsers(std::int64_t now_ms) {
  for (auto it = users_.begin(); it != users_.end();) {
    if (now_ms - it->second.seen_at_ms > lan_expire_ms_) {
      it = users_.erase(it);
    } else {
      ++it;
    }
  }
}

std::int64_t MulReceiver::NowMs() const {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

bool MulReceiver::IsClientId(const std::string& id) const {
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

void MulReceiver::FailStart(const char* what, const boost::system::error_code& ec) {
  const auto message = std::string(what) + ": " + ec.message();
  LOG_ERROR("{}", message);
  throw std::runtime_error(message);
}
