
#include "logger.h"
#include "version.h"
#include <spdlog/async.h>
#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <vector>
std::shared_ptr<spdlog::logger> global_log;
std::atomic<bool> logger_is_init{false};

void LoggerClose() {
  if (!logger_is_init.load()) {
    return; // 如果未初始化，直接返回
  }
  if (global_log) {
    // 记录关闭日志（在关闭前记录）
    LOG_INFO("日志系统关闭");

    // 刷新所有日志
    global_log->flush();

    // 释放 logger
    global_log.reset();
  }

  // 关闭 spdlog 的异步线程池（对于 async logger 很重要）
  spdlog::shutdown();

  // 标记为未初始化
  logger_is_init.store(false);
}

void LoggerInit(std::string log_path) {
  spdlog::init_thread_pool(8192, 1);
  auto file_sink = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(
      log_path, 1024 * 1024 * 2, 5);
  auto console_sink = std::make_shared<spdlog::sinks::stdout_color_sink_mt>();
  std::vector<spdlog::sink_ptr> sinks{file_sink, console_sink};
  global_log = std::make_shared<spdlog::async_logger>(
      "file_logger", sinks.begin(), sinks.end(), spdlog::thread_pool(),
      spdlog::async_overflow_policy::block);
  global_log->set_level(spdlog::level::debug);
  global_log->flush_on(spdlog::level::debug);
  global_log->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%^%P:%t%$] [%^%l%$] %v");
  logger_is_init.store(true);
  LOG_INFO("日志初始化");
  std::string version = COMLETE_VERSION;
  LOG_INFO("软件版本:{}", version);

  atexit(LoggerClose);
}