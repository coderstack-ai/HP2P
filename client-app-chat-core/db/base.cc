#include "db/base.h"

#include "db/db_util.h"

#include <filesystem>

BaseDb& BaseDb::GetInstance() {
  static BaseDb instance;
  return instance;
}

BaseDb::~BaseDb() { Close(); }

bool BaseDb::Open(std::string& error) {
  std::lock_guard<std::mutex> lock(mu_);
  const auto dir = chat_db::DataDir();
  if (dir.empty()) {
    error = "无法获取数据库路径";
    return false;
  }
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  if (ec) {
    error = "无法创建数据库目录";
    return false;
  }
  const auto path = dir / "chat.db";
  const char* schema =
      "CREATE TABLE IF NOT EXISTS account ("
      "  client_id TEXT PRIMARY KEY,"
      "  display_name TEXT NOT NULL,"
      "  connect_host TEXT NOT NULL,"
      "  server_name TEXT NOT NULL,"
      "  port INTEGER NOT NULL,"
      "  updated_at_ms INTEGER NOT NULL);"
      "CREATE TABLE IF NOT EXISTS login_history ("
      "  client_id TEXT NOT NULL,"
      "  connect_host TEXT NOT NULL,"
      "  server_name TEXT NOT NULL,"
      "  updated_at_ms INTEGER NOT NULL,"
      "  PRIMARY KEY (client_id, connect_host, server_name));";
  if (!chat_db::OpenDb(db_, path.string(), schema, error)) {
    log_path_.clear();
    return false;
  }
  if (!chat_db::Exec(db_,
                     "INSERT OR IGNORE INTO login_history (client_id, connect_host, server_name, "
                     "updated_at_ms) SELECT client_id, connect_host, server_name, updated_at_ms "
                     "FROM account",
                     error)) {
    chat_db::CloseDb(db_);
    log_path_.clear();
    return false;
  }
  log_path_ = (dir / "chat-core.log").string();
  return true;
}

void BaseDb::Close() {
  std::lock_guard<std::mutex> lock(mu_);
  chat_db::CloseDb(db_);
  log_path_.clear();
}

bool BaseDb::IsOpen() const {
  std::lock_guard<std::mutex> lock(mu_);
  return db_ != nullptr;
}

std::string BaseDb::LogPath() const {
  std::lock_guard<std::mutex> lock(mu_);
  return log_path_;
}

bool BaseDb::SaveAccount(const std::string& client_id, const std::string& display_name,
                          const std::string& connect_host, const std::string& server_name, int port,
                          std::int64_t now_ms, std::string& error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  chat_db::Statement statement(nullptr);
  if (!chat_db::Prepare(db_,
                        "INSERT INTO account (client_id, display_name, connect_host, server_name, "
                        "port, updated_at_ms) VALUES (?, ?, ?, ?, ?, ?) "
                        "ON CONFLICT(client_id) DO UPDATE SET "
                        "connect_host = excluded.connect_host, server_name = excluded.server_name, "
                        "port = excluded.port, updated_at_ms = excluded.updated_at_ms",
                        statement, error)) {
    return false;
  }
  sqlite3_bind_text(statement.Get(), 1, client_id.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(statement.Get(), 2, display_name.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(statement.Get(), 3, connect_host.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(statement.Get(), 4, server_name.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_int(statement.Get(), 5, port);
  sqlite3_bind_int64(statement.Get(), 6, now_ms);
  if (sqlite3_step(statement.Get()) != SQLITE_DONE) {
    error = sqlite3_errmsg(db_);
    return false;
  }
  chat_db::Statement history(nullptr);
  if (!chat_db::Prepare(db_,
                        "INSERT INTO login_history (client_id, connect_host, server_name, "
                        "updated_at_ms) VALUES (?, ?, ?, ?) "
                        "ON CONFLICT(client_id, connect_host, server_name) DO UPDATE SET "
                        "updated_at_ms = excluded.updated_at_ms",
                        history, error)) {
    return false;
  }
  sqlite3_bind_text(history.Get(), 1, client_id.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(history.Get(), 2, connect_host.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(history.Get(), 3, server_name.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_int64(history.Get(), 4, now_ms);
  if (sqlite3_step(history.Get()) != SQLITE_DONE) {
    error = sqlite3_errmsg(db_);
    return false;
  }
  return true;
}

bool BaseDb::GetDisplayName(const std::string& client_id, std::string& display_name,
                            std::string& error) {
  std::lock_guard<std::mutex> lock(mu_);
  display_name.clear();
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  chat_db::Statement statement(nullptr);
  if (!chat_db::Prepare(db_, "SELECT display_name FROM account WHERE client_id = ?", statement,
                        error)) {
    return false;
  }
  sqlite3_bind_text(statement.Get(), 1, client_id.c_str(), -1, SQLITE_TRANSIENT);
  const int rc = sqlite3_step(statement.Get());
  if (rc == SQLITE_ROW) {
    const auto* text = sqlite3_column_text(statement.Get(), 0);
    if (text != nullptr) {
      display_name = reinterpret_cast<const char*>(text);
    }
    return true;
  }
  if (rc != SQLITE_DONE) {
    error = sqlite3_errmsg(db_);
    return false;
  }
  return true;
}

bool BaseDb::UpdateDisplayName(const std::string& client_id, const std::string& display_name,
                               std::int64_t now_ms, std::string& error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  chat_db::Statement statement(nullptr);
  if (!chat_db::Prepare(db_,
                        "UPDATE account SET display_name = ?, updated_at_ms = ? WHERE client_id = ?",
                        statement, error)) {
    return false;
  }
  sqlite3_bind_text(statement.Get(), 1, display_name.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_int64(statement.Get(), 2, now_ms);
  sqlite3_bind_text(statement.Get(), 3, client_id.c_str(), -1, SQLITE_TRANSIENT);
  if (sqlite3_step(statement.Get()) != SQLITE_DONE) {
    error = sqlite3_errmsg(db_);
    return false;
  }
  if (sqlite3_changes(db_) == 0) {
    error = "账号不存在";
    return false;
  }
  return true;
}

bool BaseDb::ListServers(ChatServer* items, int capacity, int* total, std::string& error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  chat_db::Statement statement(nullptr);
  if (!chat_db::Prepare(db_,
                        "SELECT connect_host, server_name FROM login_history "
                        "GROUP BY connect_host, server_name "
                        "ORDER BY MAX(updated_at_ms) DESC",
                        statement, error)) {
    return false;
  }
  int count = 0;
  int rc = SQLITE_OK;
  while ((rc = sqlite3_step(statement.Get())) == SQLITE_ROW) {
    if (items != nullptr && count < capacity) {
      chat_db::CopyText(items[count].connect_host, sizeof(items[count].connect_host),
                         sqlite3_column_text(statement.Get(), 0));
      chat_db::CopyText(items[count].server_name, sizeof(items[count].server_name),
                         sqlite3_column_text(statement.Get(), 1));
    }
    ++count;
  }
  if (rc != SQLITE_DONE) {
    error = sqlite3_errmsg(db_);
    return false;
  }
  *total = count;
  return true;
}

bool BaseDb::ListUsernames(ChatUsername* items, int capacity, int* total, std::string& error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  chat_db::Statement statement(nullptr);
  if (!chat_db::Prepare(db_,
                        "SELECT client_id FROM login_history "
                        "GROUP BY client_id "
                        "ORDER BY MAX(updated_at_ms) DESC",
                        statement, error)) {
    return false;
  }
  int count = 0;
  int rc = SQLITE_OK;
  while ((rc = sqlite3_step(statement.Get())) == SQLITE_ROW) {
    if (items != nullptr && count < capacity) {
      chat_db::CopyText(items[count].client_id, sizeof(items[count].client_id),
                         sqlite3_column_text(statement.Get(), 0));
    }
    ++count;
  }
  if (rc != SQLITE_DONE) {
    error = sqlite3_errmsg(db_);
    return false;
  }
  *total = count;
  return true;
}
