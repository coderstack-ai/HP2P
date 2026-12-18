#include "server-core-export.h"

#include "logger.h"
#include "utils.h"
#include <atomic>
#include <chrono>
#include <clocale>
#include <iostream>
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

void print_usage() {
  std::cout << "用法: server-app-chat [--ws-port 端口] [--udp-port 端口]\n"
            << "默认: --ws-port 9110 --udp-port 9111\n";
}

} // namespace

int main(int argc, char **argv) {
#if defined(_WIN32)
  enable_utf8_console();
#endif

  const std::string program_name = GetProgramName(argv[0]);
  LoggerInit("./" + program_name + ".log");

  unsigned short ws_port = 9110;
  unsigned short udp_port = 9111;
  try {
    const auto parse_port = [](const char* text) {
      const int value = std::stoi(text);
      if (value < 0 || value > 65535) {
        throw std::runtime_error("端口超出范围");
      }
      return static_cast<unsigned short>(value);
    };
    for (int i = 1; i < argc; ++i) {
      const std::string arg = argv[i];
      if (arg == "--help" || arg == "-h") {
        print_usage();
        return 0;
      }
      if (arg == "--ws-port" || arg == "--udp-port") {
        if (i + 1 >= argc) {
          throw std::runtime_error("缺少参数值: " + arg);
        }
        const unsigned short value = parse_port(argv[++i]);
        if (arg == "--ws-port") {
          ws_port = value;
        } else {
          udp_port = value;
        }
      } else {
        throw std::runtime_error("未知参数: " + arg);
      }
    }
  } catch (const std::exception &ex) {
    std::cerr << ex.what() << '\n';
    print_usage();
    return 1;
  }

  if (ServerCoreCreate(ws_port, udp_port, nullptr, nullptr) != 0) {
    return 1;
  }
  std::cout << "WebSocket 监听 127.0.0.1:" << ws_port << " ，UDP 监听 0.0.0.0:" << udp_port
            << " ，按 Ctrl+C 退出" << std::endl;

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
