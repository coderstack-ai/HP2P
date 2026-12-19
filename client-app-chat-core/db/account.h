#ifndef HYBRID_CHAT_DB_ACCOUNT_H_
#define HYBRID_CHAT_DB_ACCOUNT_H_

#include "client-app-chat-core-export.h"
#include "sqlite3.h"

#include <cstdint>
#include <mutex>
#include <string>

// 当前登录账号的库。文件名是账号名。保存好友、通讯记录和历史消息。
class AccountDb {
 public:
  static AccountDb& GetInstance();

  AccountDb(const AccountDb&) = delete;
  AccountDb& operator=(const AccountDb&) = delete;

  bool Open(const std::string& client_id, std::string& error);
  void Close();
  bool IsOpen() const;

  bool AddFriend(const std::string& friend_id, const std::string& display_name,
                  std::int64_t now_ms, std::string& error);
  bool ListFriends(ChatFriend* items, int capacity, int* total, std::string& error);
  bool ListConversations(ChatConversation* items, int capacity, int* total, std::string& error);
  bool AddMessage(const std::string& peer_id, const std::string& sender_id, const std::string& body,
                   std::int64_t now_ms, std::string& error);
  bool ListMessages(const std::string& peer_id, ChatMessage* items, int capacity, int* total,
                     std::string& error);

 private:
  AccountDb() = default;
  ~AccountDb();

  mutable std::mutex mu_;
  sqlite3* db_ = nullptr;
};

#endif
