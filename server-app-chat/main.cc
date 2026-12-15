#include "server-core.h"

#include <atomic>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

#if defined(_WIN32)
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#endif

namespace {

std::atomic<bool> g_stop{false};

#if defined(_WIN32)
BOOL WINAPI on_console_ctrl(DWORD) {
  g_stop.store(true);
  return TRUE;
}
#else
#include <csignal>
void on_signal(int) { g_stop.store(true); }
#endif

void print_usage() {
  std::cout << "用法: server-app-chat [--address IP] [--port 端口] [--threads 线程数] [--timeout-ms 毫秒]\n";
}

}  // namespace

int main(int argc, char** argv) {
  hybrid::server::Server::Config config;
  try {
    for (int i = 1; i < argc; ++i) {
      const std::string arg = argv[i];
      auto value = [&](const char* name) {
        if (i + 1 >= argc) {
          throw std::runtime_error(std::string("缺少参数值: ") + name);
        }
        return std::string(argv[++i]);
      };
      if (arg == "--help" || arg == "-h") {
        print_usage();
        return 0;
      }
      if (arg == "--address") {
        config.address = value("--address");
      } else if (arg == "--port") {
        config.port = static_cast<unsigned short>(std::stoi(value("--port")));
      } else if (arg == "--threads") {
        config.threads = std::stoi(value("--threads"));
      } else if (arg == "--timeout-ms") {
        config.heartbeat_timeout_ms = std::stoi(value("--timeout-ms"));
      } else {
        throw std::runtime_error("未知参数: " + arg);
      }
    }
  } catch (const std::exception& ex) {
    std::cerr << ex.what() << '\n';
    print_usage();
    return 1;
  }

  try {
    hybrid::server::Server server(config);
    server.set_on_online([](const hybrid::server::ClientInfo& client) {
      std::cout << "上线 " << client.client_id << " " << client.remote_endpoint << std::endl;
    });
    server.set_on_offline([](const hybrid::server::ClientInfo& client) {
      std::cout << "下线 " << client.client_id << " " << client.remote_endpoint << std::endl;
    });
    server.start();
    std::cout << "WebSocket 监听 " << server.listen_endpoint() << " ，按 Ctrl+C 退出" << std::endl;

#if defined(_WIN32)
    SetConsoleCtrlHandler(on_console_ctrl, TRUE);
#else
    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);
#endif

    while (!g_stop.load()) {
      std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    server.stop();
  } catch (const std::exception& ex) {
    std::cerr << ex.what() << '\n';
    return 1;
  }
  return 0;
}
