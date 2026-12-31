#include "db/base.h"

#include <chrono>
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
                       "CREATE TABLE IF NOT EXISTS server ("
                       "  server_name TEXT PRIMARY KEY,"
                       "  last_login_at_ms INTEGER NOT NULL,"
                       "  updated_at_ms INTEGER NOT NULL);";
  if (!OpenDb(path.string(), schema, error)) {
    return false;
  }
  bool has_login_history = false;
  {
    Statement tables(nullptr);
    if (!Prepare("SELECT COUNT(*) FROM sqlite_master "
                 "WHERE type = 'table' AND name = 'login_history'",
                 tables, error)) {
      return false;
    }
    if (sqlite3_step(tables.Get()) != SQLITE_ROW) {
      error = sqlite3_errmsg(db_);
      return false;
    }
    has_login_history = sqlite3_column_int(tables.Get(), 0) > 0;
  }
  if (has_login_history) {
    if (!Exec("DROP TABLE IF EXISTS server", error)) {
      return false;
    }
    if (!Exec("ALTER TABLE login_history RENAME TO server", error)) {
      return false;
    }
  }
  bool has_connect_host = false;
  {
    Statement columns(nullptr);
    if (!Prepare("SELECT COUNT(*) FROM pragma_table_info('server') "
                 "WHERE name = 'connect_host'",
                 columns, error)) {
      return false;
    }
    if (sqlite3_step(columns.Get()) != SQLITE_ROW) {
      error = sqlite3_errmsg(db_);
      return false;
    }
    has_connect_host = sqlite3_column_int(columns.Get(), 0) > 0;
  }
  if (has_connect_host) {
    if (!Exec("CREATE TABLE server_new ("
              "  server_name TEXT PRIMARY KEY,"
              "  last_login_at_ms INTEGER NOT NULL,"
              "  updated_at_ms INTEGER NOT NULL);"
              "INSERT INTO server_new (server_name, last_login_at_ms, "
              "updated_at_ms) "
              "SELECT CASE WHEN connect_host = server_name THEN server_name "
              "ELSE connect_host || '@' || server_name END, "
              "MAX(last_login_at_ms), MAX(updated_at_ms) FROM server "
              "GROUP BY 1;"
              "DROP TABLE server;"
              "ALTER TABLE server_new RENAME TO server;",
              error)) {
      return false;
    }
  }
  return EnsureServers(error);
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
  const std::string stored_server =
      connect_host == server_name ? server_name
                                  : connect_host + "@" + server_name;
  Statement history(nullptr);
  if (!Prepare(
          "INSERT INTO server (server_name, last_login_at_ms, updated_at_ms) "
          "VALUES (?, ?, ?) "
          "ON CONFLICT(server_name) DO UPDATE SET "
          "last_login_at_ms = excluded.last_login_at_ms, "
          "updated_at_ms = excluded.updated_at_ms",
          history, error)) {
    return false;
  }
  sqlite3_bind_text(history.Get(), 1, stored_server.c_str(), -1,
                    SQLITE_TRANSIENT);
  sqlite3_bind_int64(history.Get(), 2, now_ms);
  sqlite3_bind_int64(history.Get(), 3, now_ms);
  if (sqlite3_step(history.Get()) != SQLITE_DONE) {
    error = sqlite3_errmsg(db_);
    return false;
  }
  return true;
}

bool BaseDb::EnsureServers(std::string &error) {
  Statement statement(nullptr);
  if (!Prepare("SELECT COUNT(*) FROM server", statement, error)) {
    return false;
  }
  if (sqlite3_step(statement.Get()) != SQLITE_ROW) {
    error = sqlite3_errmsg(db_);
    return false;
  }
  if (sqlite3_column_int(statement.Get(), 0) > 0) {
    return true;
  }
  const auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::system_clock::now().time_since_epoch())
                          .count();
  Statement insert(nullptr);
  if (!Prepare("INSERT INTO server (server_name, last_login_at_ms, "
               "updated_at_ms) VALUES (?, ?, ?)",
               insert, error)) {
    return false;
  }
  sqlite3_bind_text(insert.Get(), 1, "localhost", -1, SQLITE_STATIC);
  sqlite3_bind_int64(insert.Get(), 2, now_ms);
  sqlite3_bind_int64(insert.Get(), 3, now_ms);
  if (sqlite3_step(insert.Get()) != SQLITE_DONE) {
    error = sqlite3_errmsg(db_);
    return false;
  }
  sqlite3_reset(insert.Get());
  sqlite3_clear_bindings(insert.Get());
  sqlite3_bind_text(insert.Get(), 1, "chat.hp2p.online", -1, SQLITE_STATIC);
  sqlite3_bind_int64(insert.Get(), 2, now_ms - 1);
  sqlite3_bind_int64(insert.Get(), 3, now_ms - 1);
  if (sqlite3_step(insert.Get()) != SQLITE_DONE) {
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
  if (!EnsureServers(error)) {
    return false;
  }
  if (!Prepare("SELECT server_name FROM server "
               "ORDER BY last_login_at_ms DESC",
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

bool BaseDb::ListUsernames(ChatUsername *items, int capacity, int *total,
                           std::string &error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  Statement statement(nullptr);
  if (!Prepare("SELECT client_id FROM account "
               "ORDER BY last_login_at_ms DESC",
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
