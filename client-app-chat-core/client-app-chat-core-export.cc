#include "client-app-chat-core-export.h"

#include "src/chat_core.h"

extern "C" int ChatCoreSetDataDir(const char *path) {
  return ChatCore::GetInstance().SetDataDir(path);
}

extern "C" int ChatCoreInit(void) { return ChatCore::GetInstance().Init(); }

extern "C" int ChatCoreDeinit(void) { return ChatCore::GetInstance().Deinit(); }

extern "C" void ChatCoreShutdown(void) { ChatCore::GetInstance().Shutdown(); }

extern "C" int ChatCoreGetDataDir(char *buffer, int capacity) {
  return ChatCore::GetInstance().GetDataDir(buffer, capacity);
}

extern "C" int ChatCoreFlushLogs(void) {
  return ChatCore::GetInstance().FlushLogs();
}

extern "C" int ChatCoreGetServers(ChatServer *items, int capacity, int *total) {
  return ChatCore::GetInstance().GetServers(items, capacity, total);
}

extern "C" int ChatCoreGetUsernames(ChatUsername *items, int capacity,
                                    int *total) {
  return ChatCore::GetInstance().GetUsernames(items, capacity, total);
}

extern "C" int ChatCoreLogin(const char *connect_host, const char *server_name,
                             const char *client_id, const char *display_name) {
  return ChatCore::GetInstance().Login(connect_host, server_name, client_id,
                                       display_name);
}

extern "C" int ChatCoreGetAccountName(char *buffer, int capacity) {
  return ChatCore::GetInstance().GetAccountName(buffer, capacity);
}

extern "C" int ChatCoreSetAccountName(const char *account_name) {
  return ChatCore::GetInstance().SetAccountName(account_name);
}

extern "C" int ChatCoreGetAccountSetting(const char *key, char *buffer,
                                         int capacity) {
  return ChatCore::GetInstance().GetAccountSetting(key, buffer, capacity);
}

extern "C" int ChatCoreSetAccountSetting(const char *key, const char *value) {
  return ChatCore::GetInstance().SetAccountSetting(key, value);
}

extern "C" int ChatCoreAddFriend(const char *friend_id,
                                 const char *display_name) {
  return ChatCore::GetInstance().AddFriend(friend_id, display_name);
}

extern "C" int ChatCoreDeleteFriend(const char *friend_id) {
  return ChatCore::GetInstance().DeleteFriend(friend_id);
}

extern "C" int ChatCoreGetFriends(ChatFriend *items, int capacity, int *total) {
  return ChatCore::GetInstance().GetFriends(items, capacity, total);
}

extern "C" int ChatCoreGetLanUsers(ChatLanUser *items, int capacity,
                                   int *total) {
  return ChatCore::GetInstance().GetLanUsers(items, capacity, total);
}

extern "C" int ChatCoreGetLanAdapters(ChatLanAdapter *items, int capacity,
                                      int *total) {
  return ChatCore::GetInstance().GetLanAdapters(items, capacity, total);
}

extern "C" int ChatCoreSetLanAdapter(const char *ipv4) {
  return ChatCore::GetInstance().SetLanAdapter(ipv4);
}

extern "C" int ChatCoreGetSessions(ChatConversation *items, int capacity,
                                   int *total) {
  return ChatCore::GetInstance().GetSessions(items, capacity, total);
}

extern "C" int ChatCoreEnsureSession(const char *obj, char *session_id,
                                     int capacity) {
  return ChatCore::GetInstance().EnsureSession(obj, session_id, capacity);
}

extern "C" int ChatCoreSendMessage(const char *session_id, const char *body) {
  return ChatCore::GetInstance().SendChatMessage(session_id, body);
}

extern "C" int ChatCoreSendFile(const char *session_id, const char *file_path) {
  return ChatCore::GetInstance().SendChatFile(session_id, file_path);
}

extern "C" int ChatCoreSendBytes(const char *session_id, const uint8_t *data,
                                 int size) {
  return ChatCore::GetInstance().SendChatBytes(session_id, data, size);
}

extern "C" int ChatCoreGetMessages(const char *session_id, ChatMessage *items,
                                   int capacity, int *total) {
  return ChatCore::GetInstance().GetMessages(session_id, items, capacity,
                                             total);
}

extern "C" int ChatCoreCreateGroup(const char *member_ids) {
  return ChatCore::GetInstance().CreateGroup(member_ids);
}

extern "C" int ChatCoreGetGroups(ChatGroup *items, int capacity, int *total) {
  return ChatCore::GetInstance().GetGroups(items, capacity, total);
}

extern "C" int ChatCoreSetGroupTitle(const char *group_id, const char *title) {
  return ChatCore::GetInstance().SetGroupTitle(group_id, title);
}

extern "C" int ChatCoreDeleteGroup(const char *group_id) {
  return ChatCore::GetInstance().DeleteGroup(group_id);
}

extern "C" int ChatCoreSetCallHandler(ChatCoreCallFn fn, void *user) {
  return ChatCore::GetInstance().SetCallHandler(fn, user);
}

extern "C" int ChatCoreSetStreamHandler(ChatCoreStreamFn fn, void *user) {
  return ChatCore::GetInstance().SetStreamHandler(fn, user);
}

extern "C" int ChatCoreGetSessionObj(const char *session_id, char *obj, int capacity) {
  return ChatCore::GetInstance().GetSessionObj(session_id, obj, capacity);
}

extern "C" int ChatCoreSendCallSignal(const char *session_id, const char *action, const char *call_id, const char *media) {
  return ChatCore::GetInstance().SendCallSignal(session_id, action, call_id, media);
}

extern "C" int ChatCoreSendStream(const char *account_id, int kind, const uint8_t *data, uint32_t size) {
  return ChatCore::GetInstance().SendStream(account_id, kind, data, size);
}

extern "C" int ChatCoreLastError(char *buffer, int capacity) {
  return ChatCore::GetInstance().LastError(buffer, capacity);
}
