#ifndef HYBRID_CHAT_DB_ACCOUNT_H_
#define HYBRID_CHAT_DB_ACCOUNT_H_

#include "client-app-chat-core-export.h"
#include "sqlite3.h"

#include <cstdint>
#include <mutex>
#include <string>

// 当前登录账号的库。保存好友、通讯记录、历史消息和设置。
class AccountDb {
public:
  static AccountDb &GetInstance();

  AccountDb(const AccountDb &) = delete;
  AccountDb &operator=(const AccountDb &) = delete;

  bool Open(const std::string &dir, const std::string &account_id,
            std::string &error);
  void Close();
  bool IsOpen() const;

  bool AddFriend(const std::string &friend_id, const std::string &display_name,
                 std::string &error);
  bool DeleteFriend(const std::string &friend_id, std::string &error);
  bool ListFriends(ChatFriend *items, int capacity, int *total,
                   std::string &error);
  bool ListConversations(ChatConversation *items, int capacity, int *total,
                         std::string &error);
  bool EnsureSession(const std::string &obj, std::string &session_id,
                     std::string &error);
  bool GetSessionObj(const std::string &session_id, std::string &obj,
                     std::string &error);
  bool AddMessage(const std::string &session_id, const std::string &body,
                  std::int64_t *id, std::string &error);
  bool AddReceivedMessage(const std::string &obj, const std::string &sender_id,
                          const std::string &body, std::string &error,
                          std::int64_t *id = nullptr);
  bool UpdateMessageBody(std::int64_t id, const std::string &body,
                         std::string &error);
  bool UpdateMessageStatus(std::int64_t id, int status, const std::string &via,
                           std::string &error);
  bool FailSendingMessages(std::string &error);
  bool ListMessages(const std::string &session_id, ChatMessage *items,
                    int capacity, int *total, std::string &error);
  bool SetSetting(const std::string &key, const std::string &value,
                  std::string &error);
  bool GetSetting(const std::string &key, std::string &value,
                  std::string &error);
  bool HasFriend(const std::string &friend_id, bool *found, std::string &error);
  bool AddGroup(const std::string &group_id, const std::string &title,
                const std::string &members, std::string &error);
  bool GetGroup(const std::string &group_id, ChatGroup *group, bool *found,
                std::string &error);
  bool SetGroupTitle(const std::string &group_id, const std::string &title,
                     std::string &error);
  bool DeleteGroup(const std::string &group_id, std::string &error);
  bool ListGroups(ChatGroup *items, int capacity, int *total,
                  std::string &error);

private:
  class Statement {
  public:
    Statement() = default;
    explicit Statement(sqlite3_stmt *stmt) : stmt_(stmt) {}
    Statement(const Statement &) = delete;
    Statement &operator=(const Statement &) = delete;
    Statement(Statement &&other) noexcept : stmt_(other.stmt_) {
      other.stmt_ = nullptr;
    }
    Statement &operator=(Statement &&other) noexcept {
      if (this != &other) {
        sqlite3_finalize(stmt_);
        stmt_ = other.stmt_;
        other.stmt_ = nullptr;
      }
      return *this;
    }
    ~Statement() { sqlite3_finalize(stmt_); }

    sqlite3_stmt *Get() const { return stmt_; }

  private:
    sqlite3_stmt *stmt_ = nullptr;
  };

  AccountDb() = default;
  ~AccountDb();

  static void CopyText(char *dest, std::size_t capacity,
                       const unsigned char *text);
  bool Prepare(const char *sql, Statement &out, std::string &error);
  bool Exec(const char *sql, std::string &error);
  void CloseDb();
  bool OpenDb(const std::string &path, const char *schema, std::string &error);
  bool LookupSessionObj(const std::string &session_id, std::string &obj,
                        std::string &error);
  bool EnsureSessionLocked(const std::string &obj, std::string *session_id,
                           std::string &error);
  bool InsertMessage(const std::string &obj, const std::string &sender_id,
                     const std::string &body, int status, std::int64_t *id,
                     std::string &error);

  mutable std::mutex mu_;
  sqlite3 *db_ = nullptr;
  std::string account_id_;
};

#endif
