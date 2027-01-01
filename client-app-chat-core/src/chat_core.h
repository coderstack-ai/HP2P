#ifndef HYBRID_CHAT_CORE_H_
#define HYBRID_CHAT_CORE_H_

#include "client-app-chat-core-export.h"

#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

class ChatCore {
public:
  static ChatCore &GetInstance();

  ChatCore(const ChatCore &) = delete;
  ChatCore &operator=(const ChatCore &) = delete;

  int SetDataDir(const char *path);
  int Init();
  int Deinit();
  void Shutdown();
  int GetDataDir(char *buffer, int capacity);
  int FlushLogs();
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
  int SetCallHandler(ChatCoreCallFn fn, void *user);
  int SetStreamHandler(ChatCoreStreamFn fn, void *user);
  int GetSessionObj(const char *session_id, char *obj, int capacity);
  int SendCallSignal(const char *session_id, const char *action,
                     const char *call_id, const char *media);
  int SendStream(const char *account_id, int kind, const std::uint8_t *data,
                 std::uint32_t size);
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
  void OnMediaProgress(const char *account_id, const char *kind,
                       const char *name, std::uint32_t received,
                       std::uint32_t total);
  static void MediaProgressCallback(const char *account_id, const char *kind,
                                    const char *name, std::uint32_t received,
                                    std::uint32_t total, void *user);
  void OnMediaSendProgress(const char *account_id, const char *kind,
                           const char *name, std::uint32_t sent,
                           std::uint32_t total);
  static void MediaSendProgressCallback(const char *account_id, const char *kind,
                                        const char *name, std::uint32_t sent,
                                        std::uint32_t total, void *user);
  void OnStream(const char *account_id, int kind, const std::uint8_t *data,
                std::uint32_t size);
  static void StreamCallback(const char *account_id, int kind,
                             const std::uint8_t *data, std::uint32_t size,
                             void *user);
  bool HandleCallSignal(const std::string &sender, const std::string &body);
  std::string MediaBody(const std::string &kind, const std::string &name,
                        const std::string &path, int progress, bool receiving,
                        bool sending = false) const;
  std::string MediaKey(const std::string &sender, const std::string &kind,
                       const std::string &name) const;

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
  void QueueSend(std::int64_t message_id, std::vector<std::string> targets,
                 std::string payload);
  void QueueMediaSend(std::int64_t message_id, std::string obj,
                      std::string filename, std::string kind,
                      std::string source_path, std::string saved_path,
                      std::string bytes, bool is_group, ChatGroup group);
  void JoinSendThreads();
  bool UpdateMediaMessage(std::int64_t message_id, const std::string &kind,
                          const std::string &name, const std::string &path,
                          int progress, bool sending);

  struct IncomingMedia {
    std::int64_t message_id = 0;
    std::int64_t last_update_ms = 0;
    int last_percent = -1;
    std::string path;
  };

  std::mutex mu_;
  std::mutex send_threads_mu_;
  std::vector<std::thread> send_threads_;
  std::string error_;
  std::string client_id_;
  std::string display_name_;
  std::string db_dir_;
  std::string account_dir_;
  std::string data_dir_override_;
  bool logged_in_ = false;
  std::unordered_map<std::string, IncomingMedia> incoming_media_;
  std::unordered_map<std::string, IncomingMedia> outgoing_media_;
  ChatCoreCallFn call_fn_ = nullptr;
  void *call_user_ = nullptr;
  ChatCoreStreamFn stream_fn_ = nullptr;
  void *stream_user_ = nullptr;
};

#endif
