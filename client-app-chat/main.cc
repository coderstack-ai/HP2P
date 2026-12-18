#include "client-core-export.h"

#include "logger.h"
#include "utils.h"
#include <atomic>
#include <chrono>
#include <clocale>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <thread>

#if !defined(_WIN32)
#include <csignal>
#endif

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

std::atomic<bool> g_stop{false};

#if defined(_WIN32)
BOOL WINAPI on_console_ctrl(DWORD) {
  g_stop.store(true);
  return TRUE;
}

void enable_utf8_console() {
  SetConsoleOutputCP(CP_UTF8);
  SetConsoleCP(CP_UTF8);
  std::setlocale(LC_ALL, ".UTF8");
}
#else
void on_signal(int) { g_stop.store(true); }
#endif

constexpr unsigned short kWssPort = 443;

void parse_server(const std::string& value, std::string& connect_host, std::string& server_name) {
  const auto at = value.find('@');
  if (at == std::string::npos) {
    if (value.empty()) {
      throw std::runtime_error("服务器地址为空");
    }
    connect_host = value;
    server_name = value;
    return;
  }
  connect_host = value.substr(0, at);
  server_name = value.substr(at + 1);
  if (connect_host.empty() || server_name.empty() || server_name.find('@') != std::string::npos) {
    throw std::runtime_error("服务器地址无效: " + value);
  }
}

bool is_client_id(const std::string& id) {
  if (id.size() < 6 || id.size() > 12) {
    return false;
  }
  for (const char ch : id) {
    if (ch < '0' || ch > '9') {
      return false;
    }
  }
  return true;
}

std::string random_client_id() {
  std::random_device device;
  std::mt19937 rng(device());
  std::uniform_int_distribution<int> length_dist(6, 12);
  std::uniform_int_distribution<int> first_dist(1, 9);
  std::uniform_int_distribution<int> digit_dist(0, 9);
  const int length = length_dist(rng);
  std::string id;
  id.reserve(static_cast<std::size_t>(length));
  id.push_back(static_cast<char>('0' + first_dist(rng)));
  for (int i = 1; i < length; ++i) {
    id.push_back(static_cast<char>('0' + digit_dist(rng)));
  }
  return id;
}

void print_usage() {
  std::cout << "用法: client-app-chat [--server 域名或IP@域名] [--id 6到12位数字] [--name 显示名]\n"
               "默认服务器: 121.196.149.66@hchat.0444.top\n";
}

} // namespace

int main(int argc, char **argv) {
#if defined(_WIN32)
  enable_utf8_console();
#endif

  const std::string program_name = GetProgramName(argv[0]);
  LoggerInit("./" + program_name + ".log");

  std::string connect_host = "121.196.149.66";
  std::string server_name = "hchat.0444.top";
  std::string client_id;
  std::string display_name = "client-1";
  try {
    for (int i = 1; i < argc; ++i) {
      const std::string arg = argv[i];
      if (arg == "--help" || arg == "-h") {
        print_usage();
        return 0;
      }
      if (arg == "--server" || arg == "--id" || arg == "--name") {
        if (i + 1 >= argc) {
          throw std::runtime_error("缺少参数值: " + arg);
        }
        const std::string value = argv[++i];
        if (arg == "--server") {
          parse_server(value, connect_host, server_name);
        } else if (arg == "--id") {
          if (!is_client_id(value)) {
            throw std::runtime_error("客户端id必须是6到12位数字");
          }
          client_id = value;
        } else {
          display_name = value;
        }
      } else {
        throw std::runtime_error("未知参数: " + arg);
      }
    }
    if (client_id.empty()) {
      client_id = random_client_id();
    }
  } catch (const std::exception &ex) {
    std::cerr << ex.what() << '\n';
    print_usage();
    return 1;
  }

  if (ClientCoreCreate(connect_host.c_str(), server_name.c_str(), kWssPort, client_id.c_str(),
                       display_name.c_str(), nullptr, nullptr) != 0) {
    return 1;
  }
  std::cout << "已连接 wss://" << server_name;
  if (connect_host != server_name) {
    std::cout << " （" << connect_host << "）";
  }
  std::cout << " ，客户端 " << client_id << " ，按 Ctrl+C 退出" << std::endl;

#if defined(_WIN32)
  SetConsoleCtrlHandler(on_console_ctrl, TRUE);
#else
  std::signal(SIGINT, on_signal);
  std::signal(SIGTERM, on_signal);
#endif

  while (!g_stop.load()) {
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
  }
  return 0;
}
