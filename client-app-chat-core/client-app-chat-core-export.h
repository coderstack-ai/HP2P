#ifndef HYBRID_CLIENT_APP_CHAT_CORE_EXPORT_H_
#define HYBRID_CLIENT_APP_CHAT_CORE_EXPORT_H_

#include <stdint.h>

#if defined(_WIN32)
#if defined(CHAT_CORE_BUILD)
#define CHAT_CORE_API __declspec(dllexport)
#else
#define CHAT_CORE_API __declspec(dllimport)
#endif
#else
#define CHAT_CORE_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

#pragma pack(push, 1)

typedef struct ChatFriend {
  char friend_id[16];
  char name[128];
  char display_name[128];
  int64_t added_at_ms;
  int64_t updated_at_ms;
} ChatFriend;

typedef struct ChatLanUser {
  char client_id[16];
  char display_name[128];
} ChatLanUser;

typedef struct ChatConversation {
  char peer_id[16];
  char title[128];
  char last_message[256];
  int64_t updated_at_ms;
} ChatConversation;

typedef struct ChatServer {
  char connect_host[256];
  char server_name[256];
} ChatServer;

typedef struct ChatUsername {
  char client_id[16];
} ChatUsername;

typedef struct ChatMessage {
  char peer_id[16];
  char sender_id[16];
  char body[2048];
  int64_t sent_at_ms;
} ChatMessage;

#pragma pack(pop)

/* 打开数据库并建表。数据库路径由内部维护。成功返回 0。 */
CHAT_CORE_API int ChatCoreInit(void);

CHAT_CORE_API void ChatCoreShutdown(void);

/* 读取登录过的服务器，最近使用的在前。打开数据库后即可调用。成功返回 0。 */
CHAT_CORE_API int ChatCoreGetServers(ChatServer* items, int capacity, int* total);

/* 读取登录过的用户名，最近使用的在前。打开数据库后即可调用。成功返回 0。 */
CHAT_CORE_API int ChatCoreGetUsernames(ChatUsername* items, int capacity, int* total);

/* 连接服务器并记下本次登录的账号。成功返回 0。 */
CHAT_CORE_API int ChatCoreLogin(const char* connect_host, const char* server_name,
                                const char* client_id, const char* display_name);

/* 读取当前登录账号的名称。成功返回 0。 */
CHAT_CORE_API int ChatCoreGetDisplayName(char* buffer, int capacity);

/* 保存当前登录账号的名称。成功返回 0。 */
CHAT_CORE_API int ChatCoreSetDisplayName(const char* display_name);

/* 读取当前账号的设置。没有该 key 时返回空字符串。成功返回 0。 */
CHAT_CORE_API int ChatCoreGetSetting(const char* key, char* buffer, int capacity);

/* 保存当前账号的设置。成功返回 0。 */
CHAT_CORE_API int ChatCoreSetSetting(const char* key, const char* value);

/* 读取日志文件路径。成功返回 0。 */
CHAT_CORE_API int ChatCoreGetLogPath(char* buffer, int capacity);

/* 给当前登录账号添加好友，并建立一条通讯记录。成功返回 0。 */
CHAT_CORE_API int ChatCoreAddFriend(const char* friend_id, const char* display_name);

/* items 可容纳 capacity 条。total 返回实际条数。capacity 为 0 时只查询条数。成功返回 0。 */
CHAT_CORE_API int ChatCoreGetFriends(ChatFriend* items, int capacity, int* total);

/* 读取当前局域网搜索到的用户。成功返回 0。 */
CHAT_CORE_API int ChatCoreGetLanUsers(ChatLanUser* items, int capacity, int* total);

CHAT_CORE_API int ChatCoreGetConversations(ChatConversation* items, int capacity, int* total);

/* 向好友发送一条消息，并写入当前账号的本地数据库。成功返回 0。 */
CHAT_CORE_API int ChatCoreSendMessage(const char* peer_id, const char* body);

/* 向好友发送图片、视频或文件。file_path 为本地文件路径。成功返回 0。 */
CHAT_CORE_API int ChatCoreSendFile(const char* peer_id, const char* file_path);

/* 读取与某个好友的历史消息，按时间从早到晚。成功返回 0。 */
CHAT_CORE_API int ChatCoreGetMessages(const char* peer_id, ChatMessage* items, int capacity,
                                      int* total);

/* 把最近一次错误写成 UTF-8 字符串。成功返回 0。 */
CHAT_CORE_API int ChatCoreLastError(char* buffer, int capacity);

#ifdef __cplusplus
}
#endif

#endif
