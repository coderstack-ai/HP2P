#include "db/base.h"

#include <cstring>
#include <filesystem>

BaseDb &BaseDb::GetInstance() {
  static BaseDb instance;
  return instance;
}

BaseDb::~BaseDb() { Close(); }

void BaseDb::CopyText(char *dest, std::size_t capacity,
                      const unsigned char *text) {
  if (capacity == 0) {
    return;
  }
  std::size_t length = 0;
  if (text != nullptr) {
    length = std::strlen(reinterpret_cast<const char *>(text));
  }
  if (length >= capacity) {
    length = capacity - 1;
    while (length > 0 && (text[length] & 0xc0) == 0x80) {
      --length;
    }
  }
  if (length > 0) {
    std::memcpy(dest, text, length);
  }
  dest[length] = '\0';
}

bool BaseDb::Prepare(const char *sql, Statement &out, std::string &error) {
  sqlite3_stmt *stmt = nullptr;
  if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
    error = sqlite3_errmsg(db_);
    return false;
  }
  out = Statement(stmt);
  return true;
}

bool BaseDb::Exec(const char *sql, std::string &error) {
  char *message = nullptr;
  if (sqlite3_exec(db_, sql, nullptr, nullptr, &message) != SQLITE_OK) {
    error = message != nullptr ? message : "sqlite exec failed";
    sqlite3_free(message);
    return false;
  }
  return true;
}

void BaseDb::CloseDb() {
  if (db_ != nullptr) {
    sqlite3_close(db_);
    db_ = nullptr;
  }
}

bool BaseDb::OpenDb(const std::string &path, const char *schema,
                    std::string &error) {
  CloseDb();
  if (sqlite3_open_v2(path.c_str(), &db_,
                      SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
                      nullptr) != SQLITE_OK) {
    error = db_ != nullptr ? sqlite3_errmsg(db_) : "sqlite open failed";
    CloseDb();
    return false;
  }
  return Exec(schema, error);
}

bool BaseDb::Open(const std::string &dir, std::string &error) {
  std::lock_guard<std::mutex> lock(mu_);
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
  const auto path = std::filesystem::path(dir) / "base.db";
  const char *schema = "CREATE TABLE IF NOT EXISTS account ("
                       "  client_id TEXT PRIMARY KEY,"
                       "  last_login_at_ms INTEGER NOT NULL,"
                       "  updated_at_ms INTEGER NOT NULL);"
                       "CREATE TABLE IF NOT EXISTS login_history ("
                       "  client_id TEXT NOT NULL,"
                       "  connect_host TEXT NOT NULL,"
                       "  server_name TEXT NOT NULL,"
                       "  last_login_at_ms INTEGER NOT NULL,"
                       "  updated_at_ms INTEGER NOT NULL,"
                       "  PRIMARY KEY (client_id, connect_host, server_name));";
  return OpenDb(path.string(), schema, error);
}

void BaseDb::Close() {
  std::lock_guard<std::mutex> lock(mu_);
  CloseDb();
}

bool BaseDb::IsOpen() const {
  std::lock_guard<std::mutex> lock(mu_);
  return db_ != nullptr;
}

bool BaseDb::SaveAccount(const std::string &client_id,
                         const std::string &connect_host,
                         const std::string &server_name, std::int64_t now_ms,
                         std::string &error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  Statement statement(nullptr);
  if (!Prepare("INSERT INTO account (client_id, last_login_at_ms, updated_at_ms) "
               "VALUES (?, ?, ?) "
               "ON CONFLICT(client_id) DO UPDATE SET "
               "last_login_at_ms = excluded.last_login_at_ms, "
               "updated_at_ms = excluded.updated_at_ms",
               statement, error)) {
    return false;
  }
  sqlite3_bind_text(statement.Get(), 1, client_id.c_str(), -1,
                    SQLITE_TRANSIENT);
  sqlite3_bind_int64(statement.Get(), 2, now_ms);
  sqlite3_bind_int64(statement.Get(), 3, now_ms);
  if (sqlite3_step(statement.Get()) != SQLITE_DONE) {
    error = sqlite3_errmsg(db_);
    return false;
  }
  Statement history(nullptr);
  if (!Prepare(
          "INSERT INTO login_history (client_id, connect_host, server_name, "
          "last_login_at_ms, updated_at_ms) VALUES (?, ?, ?, ?, ?) "
          "ON CONFLICT(client_id, connect_host, server_name) DO UPDATE SET "
          "last_login_at_ms = excluded.last_login_at_ms, "
          "updated_at_ms = excluded.updated_at_ms",
          history, error)) {
    return false;
  }
  sqlite3_bind_text(history.Get(), 1, client_id.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(history.Get(), 2, connect_host.c_str(), -1,
                    SQLITE_TRANSIENT);
  sqlite3_bind_text(history.Get(), 3, server_name.c_str(), -1,
                    SQLITE_TRANSIENT);
  sqlite3_bind_int64(history.Get(), 4, now_ms);
  sqlite3_bind_int64(history.Get(), 5, now_ms);
  if (sqlite3_step(history.Get()) != SQLITE_DONE) {
    error = sqlite3_errmsg(db_);
    return false;
  }
  return true;
}

bool BaseDb::ListServers(ChatServer *items, int capacity, int *total,
                         std::string &error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  Statement statement(nullptr);
  if (!Prepare("SELECT connect_host, server_name FROM ("
               "  SELECT connect_host, server_name, "
               "         MAX(last_login_at_ms) AS last_login_at_ms "
               "  FROM login_history "
               "  GROUP BY connect_host, server_name"
               ") ORDER BY last_login_at_ms DESC",
               statement, error)) {
    return false;
  }
  int count = 0;
  int rc = SQLITE_OK;
  while ((rc = sqlite3_step(statement.Get())) == SQLITE_ROW) {
    if (items != nullptr && count < capacity) {
      CopyText(items[count].connect_host, sizeof(items[count].connect_host),
               sqlite3_column_text(statement.Get(), 0));
      CopyText(items[count].server_name, sizeof(items[count].server_name),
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

bool BaseDb::ListUsernames(ChatUsername *items, int capacity, int *total,
                           std::string &error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  Statement statement(nullptr);
  if (!Prepare("SELECT client_id FROM ("
               "  SELECT client_id, MAX(last_login_at_ms) AS last_login_at_ms "
               "  FROM login_history "
               "  GROUP BY client_id"
               ") ORDER BY last_login_at_ms DESC",
               statement, error)) {
    return false;
  }
  int count = 0;
  int rc = SQLITE_OK;
  while ((rc = sqlite3_step(statement.Get())) == SQLITE_ROW) {
    if (items != nullptr && count < capacity) {
      CopyText(items[count].client_id, sizeof(items[count].client_id),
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
