#include "mul_sender.h"

#include "json.hpp"
#include "logger.h"

#include <boost/asio/ip/multicast.hpp>

#include <chrono>
#include <exception>
#include <stdexcept>
#include <utility>

MulSender &MulSender::GetInstance() {
  static MulSender instance;
  return instance;
}

MulSender::MulSender() : socket_(ioc_) {}

MulSender::~MulSender() { StopWorker(); }

void MulSender::StopWorker() {
  closing_ = true;
  if (announce_thread_.joinable()) {
    announce_thread_.join();
  }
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

void MulSender::Start(const std::string &group, unsigned short port,
                      const std::string &client_id,
                      const std::string &display_name,
                      const std::string &broadcast_type,
                      const std::string &server_name) {
  if (client_id.empty()) {
    throw std::runtime_error("client id is empty");
  }
  {
    std::lock_guard<std::mutex> lock(identity_mu_);
    client_id_ = client_id;
    display_name_ = display_name;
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
  writing_ = false;
  queue_.clear();
  target_ = boost::asio::ip::udp::endpoint(address, port);
  ioc_.restart();

  boost::system::error_code ec;
  socket_.open(boost::asio::ip::udp::v4(), ec);
  if (ec) {
    running_.store(false);
    FailStart("mul open", ec);
  }
  socket_.set_option(boost::asio::ip::multicast::hops(lan_hops_), ec);
  if (ec) {
    const auto option_ec = ec;
    socket_.close(ec);
    running_.store(false);
    FailStart("mul hops", option_ec);
  }
  socket_.set_option(boost::asio::ip::multicast::enable_loopback(true), ec);
  if (ec) {
    const auto option_ec = ec;
    socket_.close(ec);
    running_.store(false);
    FailStart("mul loopback", option_ec);
  }

  work_ = std::make_unique<
      boost::asio::executor_work_guard<boost::asio::io_context::executor_type>>(
      ioc_.get_executor());
  worker_ = std::thread([this] { ioc_.run(); });
  announce_thread_ = std::thread([this] { AnnounceLoop(); });
  LOG_INFO("mul send {}:{}", group, port);
}

void MulSender::SetLanPort(unsigned short lan_port) {
  std::lock_guard<std::mutex> lock(identity_mu_);
  lan_port_ = lan_port;
}

void MulSender::AnnounceLoop() {
  while (!closing_ && running_.load()) {
    Announce();
    for (int i = 0; i < 300 && !closing_ && running_.load(); ++i) {
      std::this_thread::sleep_for(
          std::chrono::milliseconds(announce_interval_ms_ / 300));
    }
  }
}

void MulSender::Announce() {
  std::string payload;
  {
    std::lock_guard<std::mutex> lock(identity_mu_);
    if (client_id_.empty() || lan_port_ == 0) {
      return;
    }
    nlohmann::json body;
    body["id"] = client_id_;
    body["name"] = display_name_;
    body["type"] = broadcast_type_;
    body["server"] = server_name_;
    body["lan_port"] = lan_port_;
    payload = packet_header_ + body.dump();
  }
  try {
    Send(std::move(payload));
  } catch (const std::exception &ex) {
    LOG_ERROR("mul announce failed: {}", ex.what());
  }
}

void MulSender::Send(std::string payload) {
  if (!running_.load()) {
    throw std::runtime_error("multicast sender not started");
  }
  if (payload.size() > max_datagram_bytes_) {
    throw std::runtime_error("multicast message too large");
  }
  boost::asio::post(ioc_, [this, payload = std::move(payload)] {
    if (closing_) {
      return;
    }
    queue_.push_back(std::move(payload));
    if (!writing_) {
      StartWrite();
    }
  });
}

void MulSender::StartWrite() {
  writing_ = true;
  socket_.async_send_to(
      boost::asio::buffer(queue_.front()), target_,
      [this](const boost::system::error_code &ec, std::size_t) { OnSend(ec); });
}

void MulSender::OnSend(const boost::system::error_code &ec) {
  if (closing_) {
    return;
  }
  if (ec) {
    LOG_INFO("mul send: {}", ec.message());
  }
  queue_.pop_front();
  if (!queue_.empty()) {
    StartWrite();
    return;
  }
  writing_ = false;
}

void MulSender::FailStart(const char *what,
                          const boost::system::error_code &ec) {
  const auto message = std::string(what) + ": " + ec.message();
  LOG_ERROR("{}", message);
  throw std::runtime_error(message);
}
