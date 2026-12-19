#include "MulReceiver.h"

#include "logger.h"

#include <boost/asio/ip/multicast.hpp>

#include <stdexcept>

namespace {

void fail_start(const char* what, const boost::system::error_code& ec) {
  const auto message = std::string(what) + ": " + ec.message();
  LOG_ERROR("{}", message);
  throw std::runtime_error(message);
}

} // namespace

MulReceiver& MulReceiver::GetInstance() {
  static MulReceiver instance;
  return instance;
}

MulReceiver::MulReceiver() : socket_(ioc_) {}

MulReceiver::~MulReceiver() { stop_worker(); }

void MulReceiver::stop_worker() {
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

void MulReceiver::start(const std::string& group, unsigned short port,
                        std::function<void(const std::string& from, const std::string& payload)> handler) {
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

  {
    std::lock_guard<std::mutex> lock(handler_mu_);
    handler_ = std::move(handler);
  }
  closing_ = false;
  ioc_.restart();

  boost::system::error_code ec;
  socket_.open(boost::asio::ip::udp::v4(), ec);
  if (ec) {
    running_.store(false);
    fail_start("mul open", ec);
  }
  socket_.set_option(boost::asio::socket_base::reuse_address(true), ec);
  if (ec) {
    const auto option_ec = ec;
    socket_.close(ec);
    running_.store(false);
    fail_start("mul reuse", option_ec);
  }
  socket_.bind(boost::asio::ip::udp::endpoint(boost::asio::ip::udp::v4(), port), ec);
  if (ec) {
    const auto bind_ec = ec;
    socket_.close(ec);
    running_.store(false);
    fail_start("mul bind", bind_ec);
  }
  socket_.set_option(boost::asio::ip::multicast::join_group(address), ec);
  if (ec) {
    const auto join_ec = ec;
    socket_.close(ec);
    running_.store(false);
    fail_start("mul join", join_ec);
  }

  work_ = std::make_unique<boost::asio::executor_work_guard<boost::asio::io_context::executor_type>>(
      ioc_.get_executor());
  do_receive();
  worker_ = std::thread([this] { ioc_.run(); });
  LOG_INFO("mul recv {}:{}", group, port);
}

void MulReceiver::do_receive() {
  if (closing_) {
    return;
  }
  socket_.async_receive_from(
      boost::asio::buffer(buffer_), remote_,
      [this](const boost::system::error_code& ec, std::size_t bytes) { on_receive(ec, bytes); });
}

void MulReceiver::on_receive(const boost::system::error_code& ec, std::size_t bytes) {
  if (closing_) {
    return;
  }
  if (ec) {
    if (ec != boost::asio::error::operation_aborted) {
      LOG_INFO("mul recv: {}", ec.message());
      do_receive();
    }
    return;
  }

  const auto from = remote_.address().to_string() + ":" + std::to_string(remote_.port());
  LOG_INFO("{} mul", from);
  std::function<void(const std::string&, const std::string&)> handler;
  {
    std::lock_guard<std::mutex> lock(handler_mu_);
    handler = handler_;
  }
  if (handler) {
    handler(from, std::string(buffer_.data(), bytes));
  }
  do_receive();
}
