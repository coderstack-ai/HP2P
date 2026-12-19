#ifndef HYBRID_CHAT_CORE_H_
#define HYBRID_CHAT_CORE_H_

#include "client-app-chat-core-export.h"

#include <cstdint>
#include <mutex>
#include <string>

class ChatCore {
 public:
  static ChatCore& GetInstance();

  ChatCore(const ChatCore&) = delete;
  ChatCore& operator=(const ChatCore&) = delete;

  int Init();
  void Shutdown();
  int GetServers(ChatServer* items, int capacity, int* total);
  int GetUsernames(ChatUsername* items, int capacity, int* total);
  int Login(const char* connect_host, const char* server_name, const char* client_id,
            const char* display_name);
  int GetDisplayName(char* buffer, int capacity);
  int SetDisplayName(const char* display_name);
  int GetSetting(const char* key, char* buffer, int capacity);
  int SetSetting(const char* key, const char* value);
  int GetLogPath(char* buffer, int capacity);
  int AddFriend(const char* friend_id, const char* display_name);
  int GetFriends(ChatFriend* items, int capacity, int* total);
  int GetLanUsers(ChatLanUser* items, int capacity, int* total);
  int GetConversations(ChatConversation* items, int capacity, int* total);
  int SendChatMessage(const char* peer_id, const char* body);
  int SendChatFile(const char* peer_id, const char* file_path);
  int GetMessages(const char* peer_id, ChatMessage* items, int capacity, int* total);
  int LastError(char* buffer, int capacity);

 private:
  ChatCore() = default;

  void OnBusiness(const std::uint8_t* data, std::uint32_t size);
  static void BusinessCallback(const std::uint8_t* data, std::uint32_t size, void* user);

  int Fail(const std::string& error);
  void ClearError();
  std::string FileKind(const std::string& filename) const;
  std::string SafeFileName(const std::string& filename) const;
  std::string MediaPreview(const std::string& kind, const std::string& filename) const;
  bool SaveMediaFile(const std::string& filename, const std::string& bytes, std::string& path,
                     std::string& error) const;
  bool ReadFileBytes(const std::string& path, std::string& bytes, std::string& error) const;
  std::string ResolveDataDir() const;

  std::mutex mu_;
  std::string error_;
  std::string client_id_;
  std::string display_name_;
  std::string db_dir_;
  std::string account_dir_;
  bool logged_in_ = false;
};

#endif
