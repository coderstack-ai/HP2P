#include "db/account.h"

#include <cstring>
#include <filesystem>

AccountDb &AccountDb::GetInstance() {
  static AccountDb instance;
  return instance;
}

AccountDb::~AccountDb() { Close(); }

void AccountDb::CopyText(char *dest, std::size_t capacity,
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

bool AccountDb::Prepare(const char *sql, Statement &out, std::string &error) {
  sqlite3_stmt *stmt = nullptr;
  if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
    error = sqlite3_errmsg(db_);
    return false;
  }
  out = Statement(stmt);
  return true;
}

bool AccountDb::Exec(const char *sql, std::string &error) {
  char *message = nullptr;
  if (sqlite3_exec(db_, sql, nullptr, nullptr, &message) != SQLITE_OK) {
    error = message != nullptr ? message : "sqlite exec failed";
    sqlite3_free(message);
    return false;
  }
  return true;
}

void AccountDb::CloseDb() {
  if (db_ != nullptr) {
    sqlite3_close(db_);
    db_ = nullptr;
  }
}

bool AccountDb::OpenDb(const std::string &path, const char *schema,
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

bool AccountDb::Open(const std::string &dir, std::string &error) {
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
  const auto path = std::filesystem::path(dir) / "account.db";
  const char *schema = "CREATE TABLE IF NOT EXISTS friend ("
                       "  id TEXT PRIMARY KEY,"
                       "  name TEXT NOT NULL,"
                       "  display_name TEXT NOT NULL,"
                       "  added_at_ms INTEGER NOT NULL,"
                       "  updated_at_ms INTEGER NOT NULL);"
                       "CREATE TABLE IF NOT EXISTS conversation ("
                       "  peer_id TEXT PRIMARY KEY,"
                       "  title TEXT NOT NULL,"
                       "  last_message TEXT NOT NULL,"
                       "  updated_at_ms INTEGER NOT NULL);"
                       "CREATE TABLE IF NOT EXISTS message ("
                       "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
                       "  peer_id TEXT NOT NULL,"
                       "  sender_id TEXT NOT NULL,"
                       "  body TEXT NOT NULL,"
                       "  sent_at_ms INTEGER NOT NULL);"
                       "CREATE INDEX IF NOT EXISTS message_peer ON "
                       "message(peer_id, sent_at_ms);"
                       "CREATE TABLE IF NOT EXISTS setting ("
                       "  key TEXT PRIMARY KEY,"
                       "  value TEXT NULL,"
                       "  updated_at_ms INTEGER NOT NULL);"
                       "CREATE INDEX IF NOT EXISTS setting_key ON "
                       "setting(key);";
  return OpenDb(path.string(), schema, error);
}

void AccountDb::Close() {
  std::lock_guard<std::mutex> lock(mu_);
  CloseDb();
}

bool AccountDb::IsOpen() const {
  std::lock_guard<std::mutex> lock(mu_);
  return db_ != nullptr;
}

bool AccountDb::AddFriend(const std::string &friend_id,
                          const std::string &display_name, std::int64_t now_ms,
                          std::string &error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  if (!Exec("BEGIN IMMEDIATE", error)) {
    return false;
  }
  Statement friend_statement(nullptr);
  Statement conversation_statement(nullptr);
  const bool prepared =
      Prepare("INSERT INTO friend (id, name, display_name, added_at_ms, "
              "updated_at_ms) VALUES (?, ?, ?, ?, ?) ON CONFLICT(id) DO UPDATE "
              "SET display_name = excluded.display_name, "
              "updated_at_ms = excluded.updated_at_ms",
              friend_statement, error) &&
      Prepare("INSERT INTO conversation (peer_id, title, last_message, "
              "updated_at_ms) "
              "VALUES (?, ?, '', ?) ON CONFLICT(peer_id) DO UPDATE SET "
              "title = excluded.title",
              conversation_statement, error);
  if (!prepared) {
    const std::string failed = error;
    Exec("ROLLBACK", error);
    error = failed;
    return false;
  }
  sqlite3_bind_text(friend_statement.Get(), 1, friend_id.c_str(), -1,
                    SQLITE_TRANSIENT);
  sqlite3_bind_text(friend_statement.Get(), 2, friend_id.c_str(), -1,
                    SQLITE_TRANSIENT);
  sqlite3_bind_text(friend_statement.Get(), 3, display_name.c_str(), -1,
                    SQLITE_TRANSIENT);
  sqlite3_bind_int64(friend_statement.Get(), 4, now_ms);
  sqlite3_bind_int64(friend_statement.Get(), 5, now_ms);
  sqlite3_bind_text(conversation_statement.Get(), 1, friend_id.c_str(), -1,
                    SQLITE_TRANSIENT);
  sqlite3_bind_text(conversation_statement.Get(), 2, display_name.c_str(), -1,
                    SQLITE_TRANSIENT);
  sqlite3_bind_int64(conversation_statement.Get(), 3, now_ms);
  if (sqlite3_step(friend_statement.Get()) != SQLITE_DONE ||
      sqlite3_step(conversation_statement.Get()) != SQLITE_DONE) {
    error = sqlite3_errmsg(db_);
    std::string rollback_error;
    Exec("ROLLBACK", rollback_error);
    return false;
  }
  return Exec("COMMIT", error);
}

bool AccountDb::ListFriends(ChatFriend *items, int capacity, int *total,
                            std::string &error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  Statement statement(nullptr);
  if (!Prepare("SELECT id, name, display_name, added_at_ms, updated_at_ms "
               "FROM friend ORDER BY added_at_ms",
               statement, error)) {
    return false;
  }
  int count = 0;
  int rc = SQLITE_OK;
  while ((rc = sqlite3_step(statement.Get())) == SQLITE_ROW) {
    if (items != nullptr && count < capacity) {
      CopyText(items[count].friend_id, sizeof(items[count].friend_id),
               sqlite3_column_text(statement.Get(), 0));
      CopyText(items[count].name, sizeof(items[count].name),
               sqlite3_column_text(statement.Get(), 1));
      CopyText(items[count].display_name, sizeof(items[count].display_name),
               sqlite3_column_text(statement.Get(), 2));
      items[count].added_at_ms = sqlite3_column_int64(statement.Get(), 3);
      items[count].updated_at_ms = sqlite3_column_int64(statement.Get(), 4);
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

bool AccountDb::ListConversations(ChatConversation *items, int capacity,
                                  int *total, std::string &error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  Statement statement(nullptr);
  if (!Prepare("SELECT peer_id, title, last_message, updated_at_ms FROM "
               "conversation "
               "ORDER BY updated_at_ms DESC",
               statement, error)) {
    return false;
  }
  int count = 0;
  int rc = SQLITE_OK;
  while ((rc = sqlite3_step(statement.Get())) == SQLITE_ROW) {
    if (items != nullptr && count < capacity) {
      CopyText(items[count].peer_id, sizeof(items[count].peer_id),
               sqlite3_column_text(statement.Get(), 0));
      CopyText(items[count].title, sizeof(items[count].title),
               sqlite3_column_text(statement.Get(), 1));
      CopyText(items[count].last_message, sizeof(items[count].last_message),
               sqlite3_column_text(statement.Get(), 2));
      items[count].updated_at_ms = sqlite3_column_int64(statement.Get(), 3);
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

bool AccountDb::AddMessage(const std::string &peer_id,
                           const std::string &sender_id,
                           const std::string &body, const std::string &preview,
                           std::int64_t now_ms, std::string &error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  if (!Exec("BEGIN IMMEDIATE", error)) {
    return false;
  }
  Statement message_statement(nullptr);
  Statement conversation_statement(nullptr);
  const bool prepared =
      Prepare("INSERT INTO message (peer_id, sender_id, body, sent_at_ms) "
              "VALUES (?, ?, ?, ?)",
              message_statement, error) &&
      Prepare("INSERT INTO conversation (peer_id, title, last_message, "
              "updated_at_ms) "
              "VALUES (?, ?, ?, ?) ON CONFLICT(peer_id) DO UPDATE SET "
              "last_message = excluded.last_message, updated_at_ms = "
              "excluded.updated_at_ms",
              conversation_statement, error);
  if (!prepared) {
    const std::string failed = error;
    Exec("ROLLBACK", error);
    error = failed;
    return false;
  }
  sqlite3_bind_text(message_statement.Get(), 1, peer_id.c_str(), -1,
                    SQLITE_TRANSIENT);
  sqlite3_bind_text(message_statement.Get(), 2, sender_id.c_str(), -1,
                    SQLITE_TRANSIENT);
  sqlite3_bind_text(message_statement.Get(), 3, body.c_str(), -1,
                    SQLITE_TRANSIENT);
  sqlite3_bind_int64(message_statement.Get(), 4, now_ms);
  sqlite3_bind_text(conversation_statement.Get(), 1, peer_id.c_str(), -1,
                    SQLITE_TRANSIENT);
  sqlite3_bind_text(conversation_statement.Get(), 2, peer_id.c_str(), -1,
                    SQLITE_TRANSIENT);
  sqlite3_bind_text(conversation_statement.Get(), 3, preview.c_str(), -1,
                    SQLITE_TRANSIENT);
  sqlite3_bind_int64(conversation_statement.Get(), 4, now_ms);
  if (sqlite3_step(message_statement.Get()) != SQLITE_DONE ||
      sqlite3_step(conversation_statement.Get()) != SQLITE_DONE) {
    error = sqlite3_errmsg(db_);
    std::string rollback_error;
    Exec("ROLLBACK", rollback_error);
    return false;
  }
  return Exec("COMMIT", error);
}

bool AccountDb::ListMessages(const std::string &peer_id, ChatMessage *items,
                             int capacity, int *total, std::string &error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  Statement statement(nullptr);
  if (!Prepare("SELECT peer_id, sender_id, body, sent_at_ms FROM message "
               "WHERE peer_id = ? ORDER BY sent_at_ms ASC, id ASC",
               statement, error)) {
    return false;
  }
  sqlite3_bind_text(statement.Get(), 1, peer_id.c_str(), -1, SQLITE_TRANSIENT);
  int count = 0;
  int rc = SQLITE_OK;
  while ((rc = sqlite3_step(statement.Get())) == SQLITE_ROW) {
    if (items != nullptr && count < capacity) {
      CopyText(items[count].peer_id, sizeof(items[count].peer_id),
               sqlite3_column_text(statement.Get(), 0));
      CopyText(items[count].sender_id, sizeof(items[count].sender_id),
               sqlite3_column_text(statement.Get(), 1));
      CopyText(items[count].body, sizeof(items[count].body),
               sqlite3_column_text(statement.Get(), 2));
      items[count].sent_at_ms = sqlite3_column_int64(statement.Get(), 3);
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

bool AccountDb::SetSetting(const std::string &key, const std::string &value,
                           std::int64_t now_ms, std::string &error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  Statement statement(nullptr);
  if (!Prepare("INSERT INTO setting (key, value, updated_at_ms) VALUES (?, ?, ?) "
               "ON CONFLICT(key) DO UPDATE SET value = excluded.value, "
               "updated_at_ms = excluded.updated_at_ms",
               statement, error)) {
    return false;
  }
  sqlite3_bind_text(statement.Get(), 1, key.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(statement.Get(), 2, value.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_int64(statement.Get(), 3, now_ms);
  if (sqlite3_step(statement.Get()) != SQLITE_DONE) {
    error = sqlite3_errmsg(db_);
    return false;
  }
  return true;
}

bool AccountDb::GetSetting(const std::string &key, std::string &value,
                           std::string &error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  value.clear();
  Statement statement(nullptr);
  if (!Prepare("SELECT value FROM setting WHERE key = ?", statement, error)) {
    return false;
  }
  sqlite3_bind_text(statement.Get(), 1, key.c_str(), -1, SQLITE_TRANSIENT);
  const int rc = sqlite3_step(statement.Get());
  if (rc == SQLITE_DONE) {
    return true;
  }
  if (rc != SQLITE_ROW) {
    error = sqlite3_errmsg(db_);
    return false;
  }
  const unsigned char *text = sqlite3_column_text(statement.Get(), 0);
  if (text != nullptr) {
    value = reinterpret_cast<const char *>(text);
  }
  return true;
}
