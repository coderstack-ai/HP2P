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
BOOL WINAPI OnConsoleCtrl(DWORD) {
  g_stop.store(true);
  return TRUE;
}

void EnableUtf8Console() {
  SetConsoleOutputCP(CP_UTF8);
  SetConsoleCP(CP_UTF8);
  std::setlocale(LC_ALL, ".UTF8");
}
#else
void OnSignal(int) { g_stop.store(true); }
#endif

void PrintUsage() {
  std::cout << "用法: server-core [--ws-port 端口] [--hole-port 端口] [--host 地址]\n"
            << "默认: --ws-port 9110 --hole-port 9111 --host 203.161.47.57\n";
}

} // namespace

int main(int argc, char **argv) {
#if defined(_WIN32)
  EnableUtf8Console();
#endif

  const std::string program_name = GetProgramName(argv[0]);
  LoggerInit("./" + program_name + ".log");

  unsigned short ws_port = 9110;
  unsigned short hole_port = 9111;
  std::string host = "203.161.47.57";
  try {
    const auto ParsePort = [](const char* text) {
      const int value = std::stoi(text);
      if (value < 0 || value > 65535) {
        throw std::runtime_error("端口超出范围");
      }
      return static_cast<unsigned short>(value);
    };
    for (int i = 1; i < argc; ++i) {
      const std::string arg = argv[i];
      if (arg == "--help" || arg == "-h") {
        PrintUsage();
        return 0;
      }
      if (arg == "--ws-port" || arg == "--hole-port" || arg == "--host") {
        if (i + 1 >= argc) {
          throw std::runtime_error("缺少参数值: " + arg);
        }
        if (arg == "--host") {
          host = argv[++i];
          continue;
        }
        const unsigned short value = ParsePort(argv[++i]);
        if (arg == "--ws-port") {
          ws_port = value;
        } else {
          hole_port = value;
        }
      } else {
        throw std::runtime_error("未知参数: " + arg);
      }
    }
  } catch (const std::exception &ex) {
    std::cerr << ex.what() << '\n';
    PrintUsage();
    return 1;
  }

  if (ServerCoreCreate(ws_port, hole_port, host.c_str(), nullptr, nullptr) != 0) {
    return 1;
  }
  std::cout << "WebSocket 监听 127.0.0.1:" << ws_port << " ，UDP/TCP 监听 0.0.0.0:" << hole_port;
  if (!host.empty()) {
    std::cout << " ，对外地址 " << host << ":" << hole_port;
  }
  std::cout << " ，按 Ctrl+C 退出" << std::endl;

#if defined(_WIN32)
  SetConsoleCtrlHandler(OnConsoleCtrl, TRUE);
#else
  std::signal(SIGINT, OnSignal);
  std::signal(SIGTERM, OnSignal);
#endif

  while (!g_stop.load()) {
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
  }
  return 0;
}
