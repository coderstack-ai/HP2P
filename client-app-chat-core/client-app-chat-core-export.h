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
} ChatFriend;

typedef struct ChatLanUser {
  char client_id[16];
  char display_name[128];
  char lan_ipv4[64];
  unsigned short lan_port;
} ChatLanUser;

typedef struct ChatLanAdapter {
  char name[128];
  char ipv4[64];
} ChatLanAdapter;

typedef struct ChatConversation {
  int64_t session_id;
  char obj[32];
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

/* 0 正在发送，1 已经发送，2 发送失败。via 为发送通道：LAN、IPV4、IPV6 或 UDP。 */
typedef struct ChatMessage {
  char obj[32];
  char sender_id[16];
  char body[2048];
  int64_t sent_at_ms;
  int status;
  char via[8];
} ChatMessage;

typedef struct ChatGroup {
  char group_id[32];
  char title[128];
  char members[512];
} ChatGroup;

#pragma pack(pop)

/* 指定数据库和日志目录。Init 之前调用。空路径表示使用默认目录。成功返回 0。 */
CHAT_CORE_API int ChatCoreSetDataDir(const char *path);

/* 打开数据库并建表。数据库路径由内部维护。成功返回 0。 */
CHAT_CORE_API int ChatCoreInit(void);

/* 停止客户端并关闭数据库。成功返回 0。之后可以再次 Init。 */
CHAT_CORE_API int ChatCoreDeinit(void);

CHAT_CORE_API void ChatCoreShutdown(void);

/* 读取当前数据库和日志目录。成功返回 0。 */
CHAT_CORE_API int ChatCoreGetDataDir(char *buffer, int capacity);

/* 把尚未落盘的日志写入文件。成功返回 0。 */
CHAT_CORE_API int ChatCoreFlushLogs(void);

/* 读取登录过的服务器，最近使用的在前。打开数据库后即可调用。成功返回 0。 */
CHAT_CORE_API int ChatCoreGetServers(ChatServer *items, int capacity,
                                     int *total);

/* 读取登录过的用户名，最近使用的在前。打开数据库后即可调用。成功返回 0。 */
CHAT_CORE_API int ChatCoreGetUsernames(ChatUsername *items, int capacity,
                                       int *total);

/* 连接服务器并记下本次登录的账号。成功返回 0。 */
CHAT_CORE_API int ChatCoreLogin(const char *connect_host,
                                const char *server_name, const char *client_id,
                                const char *display_name);

/* 读取当前登录账号的名称。成功返回 0。 */
CHAT_CORE_API int ChatCoreGetAccountName(char *buffer, int capacity);

/* 保存当前登录账号的名称。成功返回 0。 */
CHAT_CORE_API int ChatCoreSetAccountName(const char *account_name);

/* 读取当前账号的设置。没有该 key 时返回空字符串。成功返回 0。 */
CHAT_CORE_API int ChatCoreGetAccountSetting(const char *key, char *buffer,
                                            int capacity);

/* 保存当前账号的设置。成功返回 0。 */
CHAT_CORE_API int ChatCoreSetAccountSetting(const char *key, const char *value);

/* 给当前登录账号添加好友。成功返回 0。 */
CHAT_CORE_API int ChatCoreAddFriend(const char *friend_id,
                                    const char *display_name);

/* 删除好友，并去掉对应会话和消息。成功返回 0。 */
CHAT_CORE_API int ChatCoreDeleteFriend(const char *friend_id);

/* items 可容纳 capacity 条。total 返回实际条数。capacity 为 0
 * 时只查询条数。成功返回 0。 */
CHAT_CORE_API int ChatCoreGetFriends(ChatFriend *items, int capacity,
                                     int *total);

/* 读取当前局域网搜索到的用户。成功返回 0。 */
CHAT_CORE_API int ChatCoreGetLanUsers(ChatLanUser *items, int capacity,
                                      int *total);

/* 读取本机可用网卡。成功返回 0。 */
CHAT_CORE_API int ChatCoreGetLanAdapters(ChatLanAdapter *items, int capacity,
                                         int *total);

/* 保存并应用组播网卡。ipv4 为空时使用全部网卡。成功返回 0。 */
CHAT_CORE_API int ChatCoreSetLanAdapter(const char *ipv4);

/* 读取当前账号的会话列表，最近有消息的在前。成功返回 0。 */
CHAT_CORE_API int ChatCoreGetSessions(ChatConversation *items, int capacity,
                                      int *total);

/* 为用户或群组确保会话存在。session_id 返回会话 id。成功返回 0。 */
CHAT_CORE_API int ChatCoreEnsureSession(const char *obj, char *session_id,
                                        int capacity);

/* 通过 QUIC 向好友发送一条文本消息，并写入当前账号的本地数据库。成功返回 0。 */
CHAT_CORE_API int ChatCoreSendMessage(const char *session_id, const char *body);

/* 向好友发送图片、视频或文件。file_path 为本地文件路径。成功返回 0。 */
CHAT_CORE_API int ChatCoreSendFile(const char *session_id,
                                   const char *file_path);

/* 保存并发送一段文件内容。成功返回 0。 */
CHAT_CORE_API int ChatCoreSendBytes(const char *session_id, const uint8_t *data,
                                    int size);

/* 读取与某个好友的历史消息，按时间从早到晚。成功返回 0。 */
CHAT_CORE_API int ChatCoreGetMessages(const char *session_id,
                                      ChatMessage *items, int capacity,
                                      int *total);

/* 创建群组。member_ids 为逗号分隔的好友 id，至少 2 个。成功返回 0。 */
CHAT_CORE_API int ChatCoreCreateGroup(const char *member_ids);

/* 读取当前账号的群组。成功返回 0。 */
CHAT_CORE_API int ChatCoreGetGroups(ChatGroup *items, int capacity, int *total);

/* 设置群名称。只有创建者可以修改。成功返回 0。 */
CHAT_CORE_API int ChatCoreSetGroupTitle(const char *group_id,
                                        const char *title);

/* 删除群组，并去掉对应会话和消息。只有创建者可以删除。成功返回 0。 */
CHAT_CORE_API int ChatCoreDeleteGroup(const char *group_id);

/* 收到通话信令。action 为 invite、accept、reject、hangup 或 busy。media 为 audio 或 video。 */
typedef void (*ChatCoreCallFn)(const char *account_id, const char *action,
                               const char *call_id, const char *media,
                               void *user);

/* 收到实时流。kind 为 1 音频、2 视频。data 只在回调期间有效。 */
typedef void (*ChatCoreStreamFn)(const char *account_id, int kind,
                                 const uint8_t *data, uint32_t size,
                                 void *user);

/* 设置通话信令回调。fn 可以为空。成功返回 0。 */
CHAT_CORE_API int ChatCoreSetCallHandler(ChatCoreCallFn fn, void *user);

/* 设置实时流回调。fn 可以为空。成功返回 0。 */
CHAT_CORE_API int ChatCoreSetStreamHandler(ChatCoreStreamFn fn, void *user);

/* 读取会话对应的好友 id 或群组 id。成功返回 0。 */
CHAT_CORE_API int ChatCoreGetSessionObj(const char *session_id, char *obj,
                                        int capacity);

/* 向好友发送通话信令，不写入聊天记录。成功返回 0。 */
CHAT_CORE_API int ChatCoreSendCallSignal(const char *session_id,
                                         const char *action,
                                         const char *call_id,
                                         const char *media);

/* 发送一帧实时音频或视频。kind 为 1 音频、2 视频。成功返回 0。 */
CHAT_CORE_API int ChatCoreSendStream(const char *account_id, int kind,
                                     const uint8_t *data, uint32_t size);

/* 把最近一次错误写成 UTF-8 字符串。成功返回 0。 */
CHAT_CORE_API int ChatCoreLastError(char *buffer, int capacity);

#ifdef __cplusplus
}
#endif

#endif
