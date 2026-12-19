#include "MulSender.h"

#include "logger.h"

#include <boost/asio/ip/multicast.hpp>

#include <stdexcept>
#include <utility>

namespace {

constexpr std::size_t kMaxDatagramBytes = 2048;
constexpr int kLanHops = 1;

void fail_start(const char* what, const boost::system::error_code& ec) {
  const auto message = std::string(what) + ": " + ec.message();
  LOG_ERROR("{}", message);
  throw std::runtime_error(message);
}

} // namespace

MulSender& MulSender::GetInstance() {
  static MulSender instance;
  return instance;
}

MulSender::MulSender() : socket_(ioc_) {}

MulSender::~MulSender() { stop_worker(); }

void MulSender::stop_worker() {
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

void MulSender::start(const std::string& group, unsigned short port) {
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
    fail_start("mul open", ec);
  }
  socket_.set_option(boost::asio::ip::multicast::hops(kLanHops), ec);
  if (ec) {
    const auto option_ec = ec;
    socket_.close(ec);
    running_.store(false);
    fail_start("mul hops", option_ec);
  }
  socket_.set_option(boost::asio::ip::multicast::enable_loopback(true), ec);
  if (ec) {
    const auto option_ec = ec;
    socket_.close(ec);
    running_.store(false);
    fail_start("mul loopback", option_ec);
  }

  work_ = std::make_unique<boost::asio::executor_work_guard<boost::asio::io_context::executor_type>>(
      ioc_.get_executor());
  worker_ = std::thread([this] { ioc_.run(); });
  LOG_INFO("mul send {}:{}", group, port);
}

void MulSender::send(std::string payload) {
  if (!running_.load()) {
    throw std::runtime_error("multicast sender not started");
  }
  if (payload.size() > kMaxDatagramBytes) {
    throw std::runtime_error("multicast message too large");
  }
  boost::asio::post(ioc_, [this, payload = std::move(payload)] {
    if (closing_) {
      return;
    }
    queue_.push_back(std::move(payload));
    if (!writing_) {
      start_write();
    }
  });
}

void MulSender::start_write() {
  writing_ = true;
  socket_.async_send_to(boost::asio::buffer(queue_.front()), target_,
                        [this](const boost::system::error_code& ec, std::size_t) { on_send(ec); });
}

void MulSender::on_send(const boost::system::error_code& ec) {
  if (closing_) {
    return;
  }
  if (ec) {
    LOG_INFO("mul send: {}", ec.message());
  }
  queue_.pop_front();
  if (!queue_.empty()) {
    start_write();
    return;
  }
  writing_ = false;
}
