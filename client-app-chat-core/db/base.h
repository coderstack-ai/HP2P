#ifndef HYBRID_CHAT_DB_BASE_H_
#define HYBRID_CHAT_DB_BASE_H_

#include "client-app-chat-core-export.h"
#include "sqlite3.h"

#include <cstdint>
#include <mutex>
#include <string>

// 基础库。保存登录过的账号、服务器和用户名。server 为空时写入默认服务器。
class BaseDb {
 public:
  static BaseDb& GetInstance();

  BaseDb(const BaseDb&) = delete;
  BaseDb& operator=(const BaseDb&) = delete;

  bool Open(const std::string& dir, std::string& error);
  void Close();
  bool IsOpen() const;

  bool SaveAccount(const std::string& client_id, const std::string& connect_host,
                    const std::string& server_name, std::int64_t now_ms, std::string& error);
  bool ListServers(ChatServer* items, int capacity, int* total, std::string& error);
  bool ListUsernames(ChatUsername* items, int capacity, int* total, std::string& error);

 private:
  class Statement {
   public:
    Statement() = default;
    explicit Statement(sqlite3_stmt* stmt) : stmt_(stmt) {}
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;
    Statement(Statement&& other) noexcept : stmt_(other.stmt_) { other.stmt_ = nullptr; }
    Statement& operator=(Statement&& other) noexcept {
      if (this != &other) {
        sqlite3_finalize(stmt_);
        stmt_ = other.stmt_;
        other.stmt_ = nullptr;
      }
      return *this;
    }
    ~Statement() { sqlite3_finalize(stmt_); }

    sqlite3_stmt* Get() const { return stmt_; }

   private:
    sqlite3_stmt* stmt_ = nullptr;
  };

  BaseDb() = default;
  ~BaseDb();

  static void CopyText(char* dest, std::size_t capacity, const unsigned char* text);
  bool Prepare(const char* sql, Statement& out, std::string& error);
  bool Exec(const char* sql, std::string& error);
  void CloseDb();
  bool OpenDb(const std::string& path, const char* schema, std::string& error);
  bool EnsureServers(std::string& error);

  mutable std::mutex mu_;
  sqlite3* db_ = nullptr;
};

#endif
