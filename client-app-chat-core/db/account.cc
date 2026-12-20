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
                       "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
                       "  account TEXT NOT NULL UNIQUE,"
                       "  name TEXT NOT NULL,"
                       "  display_name TEXT NOT NULL);"
                       "CREATE TABLE IF NOT EXISTS chat_group ("
                       "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
                       "  group_id TEXT NOT NULL UNIQUE,"
                       "  title TEXT NOT NULL,"
                       "  members TEXT NOT NULL);"
                       "CREATE TABLE IF NOT EXISTS session ("
                       "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
                       "  obj TEXT NOT NULL UNIQUE);"
                       "CREATE TABLE IF NOT EXISTS message ("
                       "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
                       "  obj TEXT NOT NULL,"
                       "  sender_id TEXT NOT NULL,"
                       "  body TEXT NOT NULL,"
                       "  sent_at_ms INTEGER NOT NULL);"
                       "CREATE INDEX IF NOT EXISTS message_obj ON "
                       "message(obj, sent_at_ms);"
                       "CREATE TABLE IF NOT EXISTS setting ("
                       "  key TEXT PRIMARY KEY,"
                       "  value TEXT NULL);"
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
                          const std::string &display_name, std::string &error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  Statement statement(nullptr);
  if (!Prepare("INSERT INTO friend (account, name, display_name) "
               "VALUES (?, ?, ?) ON CONFLICT(account) DO "
               "UPDATE SET display_name = excluded.display_name",
               statement, error)) {
    return false;
  }
  sqlite3_bind_text(statement.Get(), 1, friend_id.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(statement.Get(), 2, friend_id.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(statement.Get(), 3, display_name.c_str(), -1,
                    SQLITE_TRANSIENT);
  if (sqlite3_step(statement.Get()) != SQLITE_DONE) {
    error = sqlite3_errmsg(db_);
    return false;
  }
  return true;
}

bool AccountDb::DeleteFriend(const std::string &friend_id, std::string &error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  if (!Exec("BEGIN IMMEDIATE", error)) {
    return false;
  }
  Statement friend_statement(nullptr);
  Statement session_statement(nullptr);
  Statement message_statement(nullptr);
  const bool prepared =
      Prepare("DELETE FROM friend WHERE account = ?", friend_statement,
              error) &&
      Prepare("DELETE FROM session WHERE obj = ?", session_statement, error) &&
      Prepare("DELETE FROM message WHERE obj = ?", message_statement, error);
  if (!prepared) {
    const std::string failed = error;
    Exec("ROLLBACK", error);
    error = failed;
    return false;
  }
  sqlite3_bind_text(friend_statement.Get(), 1, friend_id.c_str(), -1,
                    SQLITE_TRANSIENT);
  sqlite3_bind_text(session_statement.Get(), 1, friend_id.c_str(), -1,
                    SQLITE_TRANSIENT);
  sqlite3_bind_text(message_statement.Get(), 1, friend_id.c_str(), -1,
                    SQLITE_TRANSIENT);
  if (sqlite3_step(friend_statement.Get()) != SQLITE_DONE) {
    error = sqlite3_errmsg(db_);
    std::string rollback_error;
    Exec("ROLLBACK", rollback_error);
    return false;
  }
  if (sqlite3_changes(db_) == 0) {
    std::string rollback_error;
    Exec("ROLLBACK", rollback_error);
    error = "好友不存在";
    return false;
  }
  if (sqlite3_step(session_statement.Get()) != SQLITE_DONE ||
      sqlite3_step(message_statement.Get()) != SQLITE_DONE) {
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
  if (!Prepare("SELECT account, name, display_name FROM friend ORDER BY id",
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
  if (!Prepare(
          "SELECT s.obj, "
          "CASE "
          "  WHEN g.group_id IS NOT NULL THEN g.title "
          "  WHEN f.display_name IS NOT NULL AND f.display_name != '' "
          "    THEN f.display_name "
          "  WHEN f.name IS NOT NULL AND f.name != '' THEN f.name "
          "  ELSE s.obj "
          "END, "
          "IFNULL((SELECT m.body FROM message m WHERE m.obj = s.obj "
          "        ORDER BY m.sent_at_ms DESC, m.id DESC LIMIT 1), ''), "
          "IFNULL((SELECT m.sent_at_ms FROM message m WHERE m.obj = s.obj "
          "        ORDER BY m.sent_at_ms DESC, m.id DESC LIMIT 1), 0) "
          "FROM session s "
          "LEFT JOIN chat_group g ON g.group_id = s.obj "
          "LEFT JOIN friend f ON f.account = s.obj "
          "ORDER BY 4 DESC, s.id DESC",
          statement, error)) {
    return false;
  }
  int count = 0;
  int rc = SQLITE_OK;
  while ((rc = sqlite3_step(statement.Get())) == SQLITE_ROW) {
    if (items != nullptr && count < capacity) {
      CopyText(items[count].obj, sizeof(items[count].obj),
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

bool AccountDb::EnsureSession(const std::string &obj, std::string &error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  Statement statement(nullptr);
  if (!Prepare("INSERT INTO session (obj) VALUES (?) "
               "ON CONFLICT(obj) DO NOTHING",
               statement, error)) {
    return false;
  }
  sqlite3_bind_text(statement.Get(), 1, obj.c_str(), -1, SQLITE_TRANSIENT);
  if (sqlite3_step(statement.Get()) != SQLITE_DONE) {
    error = sqlite3_errmsg(db_);
    return false;
  }
  return true;
}

bool AccountDb::AddMessage(const std::string &obj,
                           const std::string &sender_id,
                           const std::string &body, std::int64_t now_ms,
                           std::string &error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  if (!Exec("BEGIN IMMEDIATE", error)) {
    return false;
  }
  Statement message_statement(nullptr);
  Statement session_statement(nullptr);
  const bool prepared =
      Prepare("INSERT INTO message (obj, sender_id, body, sent_at_ms) "
              "VALUES (?, ?, ?, ?)",
              message_statement, error) &&
      Prepare("INSERT INTO session (obj) VALUES (?) "
              "ON CONFLICT(obj) DO NOTHING",
              session_statement, error);
  if (!prepared) {
    const std::string failed = error;
    Exec("ROLLBACK", error);
    error = failed;
    return false;
  }
  sqlite3_bind_text(message_statement.Get(), 1, obj.c_str(), -1,
                    SQLITE_TRANSIENT);
  sqlite3_bind_text(message_statement.Get(), 2, sender_id.c_str(), -1,
                    SQLITE_TRANSIENT);
  sqlite3_bind_text(message_statement.Get(), 3, body.c_str(), -1,
                    SQLITE_TRANSIENT);
  sqlite3_bind_int64(message_statement.Get(), 4, now_ms);
  sqlite3_bind_text(session_statement.Get(), 1, obj.c_str(), -1,
                    SQLITE_TRANSIENT);
  if (sqlite3_step(message_statement.Get()) != SQLITE_DONE ||
      sqlite3_step(session_statement.Get()) != SQLITE_DONE) {
    error = sqlite3_errmsg(db_);
    std::string rollback_error;
    Exec("ROLLBACK", rollback_error);
    return false;
  }
  return Exec("COMMIT", error);
}

bool AccountDb::ListMessages(const std::string &obj, ChatMessage *items,
                             int capacity, int *total, std::string &error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  Statement statement(nullptr);
  if (!Prepare("SELECT obj, sender_id, body, sent_at_ms FROM message "
               "WHERE obj = ? ORDER BY sent_at_ms ASC, id ASC",
               statement, error)) {
    return false;
  }
  sqlite3_bind_text(statement.Get(), 1, obj.c_str(), -1, SQLITE_TRANSIENT);
  int count = 0;
  int rc = SQLITE_OK;
  while ((rc = sqlite3_step(statement.Get())) == SQLITE_ROW) {
    if (items != nullptr && count < capacity) {
      CopyText(items[count].obj, sizeof(items[count].obj),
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
                           std::string &error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  Statement statement(nullptr);
  if (!Prepare("INSERT INTO setting (key, value) VALUES (?, ?) "
               "ON CONFLICT(key) DO UPDATE SET value = excluded.value",
               statement, error)) {
    return false;
  }
  sqlite3_bind_text(statement.Get(), 1, key.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(statement.Get(), 2, value.c_str(), -1, SQLITE_TRANSIENT);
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

bool AccountDb::HasFriend(const std::string &friend_id, bool *found,
                          std::string &error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  if (found == nullptr) {
    error = "参数无效";
    return false;
  }
  *found = false;
  Statement statement(nullptr);
  if (!Prepare("SELECT 1 FROM friend WHERE account = ? LIMIT 1", statement,
               error)) {
    return false;
  }
  sqlite3_bind_text(statement.Get(), 1, friend_id.c_str(), -1,
                    SQLITE_TRANSIENT);
  const int rc = sqlite3_step(statement.Get());
  if (rc == SQLITE_DONE) {
    return true;
  }
  if (rc != SQLITE_ROW) {
    error = sqlite3_errmsg(db_);
    return false;
  }
  *found = true;
  return true;
}

bool AccountDb::AddGroup(const std::string &group_id, const std::string &title,
                         const std::string &members, std::string &error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  Statement statement(nullptr);
  if (!Prepare("INSERT INTO chat_group (group_id, title, members) "
               "VALUES (?, ?, ?)",
               statement, error)) {
    return false;
  }
  sqlite3_bind_text(statement.Get(), 1, group_id.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(statement.Get(), 2, title.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(statement.Get(), 3, members.c_str(), -1, SQLITE_TRANSIENT);
  if (sqlite3_step(statement.Get()) != SQLITE_DONE) {
    error = sqlite3_errmsg(db_);
    return false;
  }
  return true;
}

bool AccountDb::GetGroup(const std::string &group_id, ChatGroup *group,
                         bool *found, std::string &error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  if (found == nullptr) {
    error = "参数无效";
    return false;
  }
  *found = false;
  Statement statement(nullptr);
  if (!Prepare("SELECT group_id, title, members FROM chat_group "
               "WHERE group_id = ? LIMIT 1",
               statement, error)) {
    return false;
  }
  sqlite3_bind_text(statement.Get(), 1, group_id.c_str(), -1, SQLITE_TRANSIENT);
  const int rc = sqlite3_step(statement.Get());
  if (rc == SQLITE_DONE) {
    return true;
  }
  if (rc != SQLITE_ROW) {
    error = sqlite3_errmsg(db_);
    return false;
  }
  if (group != nullptr) {
    CopyText(group->group_id, sizeof(group->group_id),
             sqlite3_column_text(statement.Get(), 0));
    CopyText(group->title, sizeof(group->title),
             sqlite3_column_text(statement.Get(), 1));
    CopyText(group->members, sizeof(group->members),
             sqlite3_column_text(statement.Get(), 2));
  }
  *found = true;
  return true;
}

bool AccountDb::SetGroupTitle(const std::string &group_id,
                              const std::string &title, std::string &error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  Statement statement(nullptr);
  if (!Prepare("UPDATE chat_group SET title = ? WHERE group_id = ?", statement,
               error)) {
    return false;
  }
  sqlite3_bind_text(statement.Get(), 1, title.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(statement.Get(), 2, group_id.c_str(), -1, SQLITE_TRANSIENT);
  if (sqlite3_step(statement.Get()) != SQLITE_DONE) {
    error = sqlite3_errmsg(db_);
    return false;
  }
  if (sqlite3_changes(db_) == 0) {
    error = "群组不存在";
    return false;
  }
  return true;
}

bool AccountDb::DeleteGroup(const std::string &group_id, std::string &error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  if (!Exec("BEGIN IMMEDIATE", error)) {
    return false;
  }
  Statement group_statement(nullptr);
  Statement session_statement(nullptr);
  Statement message_statement(nullptr);
  const bool prepared =
      Prepare("DELETE FROM chat_group WHERE group_id = ?", group_statement,
              error) &&
      Prepare("DELETE FROM session WHERE obj = ?", session_statement, error) &&
      Prepare("DELETE FROM message WHERE obj = ?", message_statement, error);
  if (!prepared) {
    const std::string failed = error;
    Exec("ROLLBACK", error);
    error = failed;
    return false;
  }
  sqlite3_bind_text(group_statement.Get(), 1, group_id.c_str(), -1,
                    SQLITE_TRANSIENT);
  sqlite3_bind_text(session_statement.Get(), 1, group_id.c_str(), -1,
                    SQLITE_TRANSIENT);
  sqlite3_bind_text(message_statement.Get(), 1, group_id.c_str(), -1,
                    SQLITE_TRANSIENT);
  if (sqlite3_step(group_statement.Get()) != SQLITE_DONE) {
    error = sqlite3_errmsg(db_);
    std::string rollback_error;
    Exec("ROLLBACK", rollback_error);
    return false;
  }
  if (sqlite3_changes(db_) == 0) {
    std::string rollback_error;
    Exec("ROLLBACK", rollback_error);
    error = "群组不存在";
    return false;
  }
  if (sqlite3_step(session_statement.Get()) != SQLITE_DONE ||
      sqlite3_step(message_statement.Get()) != SQLITE_DONE) {
    error = sqlite3_errmsg(db_);
    std::string rollback_error;
    Exec("ROLLBACK", rollback_error);
    return false;
  }
  return Exec("COMMIT", error);
}

bool AccountDb::ListGroups(ChatGroup *items, int capacity, int *total,
                           std::string &error) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_ == nullptr) {
    error = "数据库未打开";
    return false;
  }
  Statement statement(nullptr);
  if (!Prepare("SELECT group_id, title, members FROM "
               "chat_group ORDER BY id DESC",
               statement, error)) {
    return false;
  }
  int count = 0;
  int rc = SQLITE_OK;
  while ((rc = sqlite3_step(statement.Get())) == SQLITE_ROW) {
    if (items != nullptr && count < capacity) {
      CopyText(items[count].group_id, sizeof(items[count].group_id),
               sqlite3_column_text(statement.Get(), 0));
      CopyText(items[count].title, sizeof(items[count].title),
               sqlite3_column_text(statement.Get(), 1));
      CopyText(items[count].members, sizeof(items[count].members),
               sqlite3_column_text(statement.Get(), 2));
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
