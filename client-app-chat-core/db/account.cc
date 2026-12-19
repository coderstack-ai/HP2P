#include "db/account.h"

#include "db/db_util.h"

#include <filesystem>

AccountDb& AccountDb::GetInstance() {
  static AccountDb instance;
  return instance;
}

AccountDb::~AccountDb() { Close(); }

bool AccountDb::Open(const std::string& client_id, std::string& error) {
  std::lock_guard<std::mutex> lock(mu_);
  const auto dir = chat_db::DataDir();
  if (dir.empty() || client_id.empty()) {
    error = "无法获取数据库路径";
    return false;
  }
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  if (ec) {
    error = "无法创建数据库目录";
    return false;
  }
  const auto path = dir / (client_id + ".db");
  const char* schema =
      "CREATE TABLE IF NOT EXISTS friend ("
      "  friend_id TEXT PRIMARY KEY,"
      "  display_name TEXT NOT NULL,"
      "  added_at_ms INTEGER NOT NULL);"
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
      "CREATE INDEX IF NOT EXISTS message_peer ON message(peer_id, sent_at_ms);";
  return chat_db::OpenDb(db_, path.string(), schema, error);
}

void AccountDb::Close() {
  std::lock_guard<std::mutex> lock(mu_);
  chat_db::CloseDb(db_);
}

bool AccountDb::IsOpen() const {
  std::lock_guard<std::mutex> lock(mu_);
  return db_ != nullptr;
}

bool AccountDb::AddFriend(const std::string& friend_id, const std::string& display_name,
                           std::int64_t now_ms, std::string& error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  if (!chat_db::Exec(db_, "BEGIN IMMEDIATE", error)) {
    return false;
  }
  chat_db::Statement friend_statement(nullptr);
  chat_db::Statement conversation_statement(nullptr);
  const bool prepared =
      chat_db::Prepare(db_,
                       "INSERT INTO friend (friend_id, display_name, added_at_ms) "
                       "VALUES (?, ?, ?) ON CONFLICT(friend_id) DO UPDATE SET "
                       "display_name = excluded.display_name",
                       friend_statement, error) &&
      chat_db::Prepare(db_,
                       "INSERT INTO conversation (peer_id, title, last_message, updated_at_ms) "
                       "VALUES (?, ?, '', ?) ON CONFLICT(peer_id) DO UPDATE SET "
                       "title = excluded.title",
                       conversation_statement, error);
  if (!prepared) {
    const std::string failed = error;
    chat_db::Exec(db_, "ROLLBACK", error);
    error = failed;
    return false;
  }
  sqlite3_bind_text(friend_statement.Get(), 1, friend_id.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(friend_statement.Get(), 2, display_name.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_int64(friend_statement.Get(), 3, now_ms);
  sqlite3_bind_text(conversation_statement.Get(), 1, friend_id.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(conversation_statement.Get(), 2, display_name.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_int64(conversation_statement.Get(), 3, now_ms);
  if (sqlite3_step(friend_statement.Get()) != SQLITE_DONE ||
      sqlite3_step(conversation_statement.Get()) != SQLITE_DONE) {
    error = sqlite3_errmsg(db_);
    std::string rollback_error;
    chat_db::Exec(db_, "ROLLBACK", rollback_error);
    return false;
  }
  return chat_db::Exec(db_, "COMMIT", error);
}

bool AccountDb::ListFriends(ChatFriend* items, int capacity, int* total, std::string& error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  chat_db::Statement statement(nullptr);
  if (!chat_db::Prepare(db_, "SELECT friend_id, display_name FROM friend ORDER BY added_at_ms",
                        statement, error)) {
    return false;
  }
  int count = 0;
  int rc = SQLITE_OK;
  while ((rc = sqlite3_step(statement.Get())) == SQLITE_ROW) {
    if (items != nullptr && count < capacity) {
      chat_db::CopyText(items[count].friend_id, sizeof(items[count].friend_id),
                         sqlite3_column_text(statement.Get(), 0));
      chat_db::CopyText(items[count].display_name, sizeof(items[count].display_name),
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

bool AccountDb::ListConversations(ChatConversation* items, int capacity, int* total,
                                   std::string& error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  chat_db::Statement statement(nullptr);
  if (!chat_db::Prepare(db_,
                        "SELECT peer_id, title, last_message, updated_at_ms FROM conversation "
                        "ORDER BY updated_at_ms DESC",
                        statement, error)) {
    return false;
  }
  int count = 0;
  int rc = SQLITE_OK;
  while ((rc = sqlite3_step(statement.Get())) == SQLITE_ROW) {
    if (items != nullptr && count < capacity) {
      chat_db::CopyText(items[count].peer_id, sizeof(items[count].peer_id),
                         sqlite3_column_text(statement.Get(), 0));
      chat_db::CopyText(items[count].title, sizeof(items[count].title),
                         sqlite3_column_text(statement.Get(), 1));
      chat_db::CopyText(items[count].last_message, sizeof(items[count].last_message),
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

bool AccountDb::AddMessage(const std::string& peer_id, const std::string& sender_id,
                            const std::string& body, std::int64_t now_ms, std::string& error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  if (!chat_db::Exec(db_, "BEGIN IMMEDIATE", error)) {
    return false;
  }
  chat_db::Statement message_statement(nullptr);
  chat_db::Statement conversation_statement(nullptr);
  const bool prepared =
      chat_db::Prepare(db_,
                       "INSERT INTO message (peer_id, sender_id, body, sent_at_ms) VALUES (?, ?, ?, ?)",
                       message_statement, error) &&
      chat_db::Prepare(db_,
                       "INSERT INTO conversation (peer_id, title, last_message, updated_at_ms) "
                       "VALUES (?, ?, ?, ?) ON CONFLICT(peer_id) DO UPDATE SET "
                       "last_message = excluded.last_message, updated_at_ms = excluded.updated_at_ms",
                       conversation_statement, error);
  if (!prepared) {
    const std::string failed = error;
    chat_db::Exec(db_, "ROLLBACK", error);
    error = failed;
    return false;
  }
  sqlite3_bind_text(message_statement.Get(), 1, peer_id.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(message_statement.Get(), 2, sender_id.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(message_statement.Get(), 3, body.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_int64(message_statement.Get(), 4, now_ms);
  sqlite3_bind_text(conversation_statement.Get(), 1, peer_id.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(conversation_statement.Get(), 2, peer_id.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(conversation_statement.Get(), 3, body.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_int64(conversation_statement.Get(), 4, now_ms);
  if (sqlite3_step(message_statement.Get()) != SQLITE_DONE ||
      sqlite3_step(conversation_statement.Get()) != SQLITE_DONE) {
    error = sqlite3_errmsg(db_);
    std::string rollback_error;
    chat_db::Exec(db_, "ROLLBACK", rollback_error);
    return false;
  }
  return chat_db::Exec(db_, "COMMIT", error);
}

bool AccountDb::ListMessages(const std::string& peer_id, ChatMessage* items, int capacity,
                              int* total, std::string& error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  chat_db::Statement statement(nullptr);
  if (!chat_db::Prepare(db_,
                        "SELECT peer_id, sender_id, body, sent_at_ms FROM message "
                        "WHERE peer_id = ? ORDER BY sent_at_ms ASC, id ASC",
                        statement, error)) {
    return false;
  }
  sqlite3_bind_text(statement.Get(), 1, peer_id.c_str(), -1, SQLITE_TRANSIENT);
  int count = 0;
  int rc = SQLITE_OK;
  while ((rc = sqlite3_step(statement.Get())) == SQLITE_ROW) {
    if (items != nullptr && count < capacity) {
      chat_db::CopyText(items[count].peer_id, sizeof(items[count].peer_id),
                         sqlite3_column_text(statement.Get(), 0));
      chat_db::CopyText(items[count].sender_id, sizeof(items[count].sender_id),
                         sqlite3_column_text(statement.Get(), 1));
      chat_db::CopyText(items[count].body, sizeof(items[count].body),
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
