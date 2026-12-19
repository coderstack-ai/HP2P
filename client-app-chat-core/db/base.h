#ifndef HYBRID_CHAT_DB_BASE_H_
#define HYBRID_CHAT_DB_BASE_H_

#include "client-app-chat-core-export.h"
#include "sqlite3.h"

#include <cstdint>
#include <mutex>
#include <string>

// 基础库。保存登录过的账号、服务器和用户名。路径由内部维护。
class BaseDb {
 public:
  static BaseDb& GetInstance();

  BaseDb(const BaseDb&) = delete;
  BaseDb& operator=(const BaseDb&) = delete;

  bool Open(std::string& error);
  void Close();
  bool IsOpen() const;
  std::string LogPath() const;

  bool SaveAccount(const std::string& client_id, const std::string& display_name,
                    const std::string& connect_host, const std::string& server_name, int port,
                    std::int64_t now_ms, std::string& error);
  bool GetDisplayName(const std::string& client_id, std::string& display_name, std::string& error);
  bool UpdateDisplayName(const std::string& client_id, const std::string& display_name,
                          std::int64_t now_ms, std::string& error);
  bool ListServers(ChatServer* items, int capacity, int* total, std::string& error);
  bool ListUsernames(ChatUsername* items, int capacity, int* total, std::string& error);

 private:
  BaseDb() = default;
  ~BaseDb();

  mutable std::mutex mu_;
  sqlite3* db_ = nullptr;
  std::string log_path_;
};

#endif
