#ifndef HYBRID_CHAT_CORE_H_
#define HYBRID_CHAT_CORE_H_

#include "client-app-chat-core-export.h"

#include <cstdint>
#include <mutex>
#include <string>

class ChatCore {
public:
  static ChatCore &GetInstance();

  ChatCore(const ChatCore &) = delete;
  ChatCore &operator=(const ChatCore &) = delete;

  int Init();
  int Deinit();
  void Shutdown();
  int GetServers(ChatServer *items, int capacity, int *total);
  int GetUsernames(ChatUsername *items, int capacity, int *total);
  int Login(const char *connect_host, const char *server_name,
            const char *client_id, const char *display_name);

  int GetAccountName(char *buffer, int capacity);
  int SetAccountName(const char *account_name);
  int GetAccountSetting(const char *key, char *buffer, int capacity);
  int SetAccountSetting(const char *key, const char *value);
  int AddFriend(const char *friend_id, const char *display_name);
  int DeleteFriend(const char *friend_id);
  int GetFriends(ChatFriend *items, int capacity, int *total);
  int GetLanUsers(ChatLanUser *items, int capacity, int *total);
  int GetLanAdapters(ChatLanAdapter *items, int capacity, int *total);
  int SetLanAdapter(const char *ipv4);
  int GetSessions(ChatConversation *items, int capacity, int *total);
  int EnsureSession(const char *obj, char *session_id, int capacity);
  int SendChatMessage(const char *session_id, const char *body);
  int SendChatFile(const char *session_id, const char *file_path);
  int SendChatBytes(const char *session_id, const std::uint8_t *data, int size);
  int GetMessages(const char *session_id, ChatMessage *items, int capacity,
                  int *total);
  int CreateGroup(const char *member_ids);
  int GetGroups(ChatGroup *items, int capacity, int *total);
  int SetGroupTitle(const char *group_id, const char *title);
  int DeleteGroup(const char *group_id);
  int LastError(char *buffer, int capacity);

private:
  ChatCore() = default;

  void OnBusiness(const std::uint8_t *data, std::uint32_t size);
  static void BusinessCallback(const std::uint8_t *data, std::uint32_t size,
                               void *user);
  void OnMedia(const char *account_id, const char *kind, const char *name,
               const std::uint8_t *data, std::uint32_t size);
  static void MediaCallback(const char *account_id, const char *kind,
                            const char *name, const std::uint8_t *data,
                            std::uint32_t size, void *user);

  int Fail(const std::string &error);
  void ClearError();
  std::string FileKind(const std::string &filename) const;
  std::string SafeFileName(const std::string &filename) const;
  std::string MediaPreview(const std::string &kind,
                           const std::string &filename) const;
  bool SaveMediaFile(const std::string &filename, const std::string &bytes,
                     std::string &path, std::string &error) const;
  int SendStoredMedia(const char *session_id, const std::string &filename,
                      const std::string &bytes,
                      std::unique_lock<std::mutex> &lock);
  bool ReadFileBytes(const std::string &path, std::string &bytes,
                     std::string &error) const;
  std::string ResolveDataDir() const;
  bool ResolveSession(const char *session_id, std::string &obj,
                      std::string &error);
  bool LoadGroup(const std::string &group_id, ChatGroup *group,
                 std::string &error);
  bool IsOwnGroup(const std::string &group_id) const;
  bool SendPayload(const std::string &account_id, const std::string &payload,
                   std::string &error, std::string *via);
  bool SendMediaPayload(const std::string &account_id, const std::string &kind,
                        const std::string &name, const std::string &bytes,
                        std::string &error, std::string *via);
  void NotifyGroupMembers(const std::string &members, const std::string &body);
  int SendToGroup(const char *session_id, const ChatGroup &group,
                  const std::string &stored_body, const std::string &wire_body,
                  std::unique_lock<std::mutex> &lock);
  int FinishOutgoing(std::int64_t message_id, bool sent, const std::string &via,
                     const std::string &send_error);

  std::mutex mu_;
  std::string error_;
  std::string client_id_;
  std::string display_name_;
  std::string db_dir_;
  std::string account_dir_;
  bool logged_in_ = false;
};

#endif
