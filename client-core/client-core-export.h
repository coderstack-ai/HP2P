#ifndef HYBRID_CLIENT_CORE_EXPORT_H_
#define HYBRID_CLIENT_CORE_EXPORT_H_

#include <stdint.h>

#define CLIENT_CORE_API

#ifdef __cplusplus
extern "C" {
#endif

/* 业务消息的 payload 原样回调，由调用方解码。data 只在回调期间有效。fn 可以为空。 */
typedef void (*ClientCoreBusinessFn)(const uint8_t* data, uint32_t size, void* user);

/* 连接 connect_host 的 443 端口。server_name 用于 TLS 和 WebSocket Host，为空时与 connect_host 相同。成功返回 0。 */
CLIENT_CORE_API int ClientCoreCreate(const char* connect_host, const char* server_name,
                                     const char* client_id, const char* display_name,
                                     const char* broadcast_type, ClientCoreBusinessFn fn,
                                     void* user);

/* 向 peer_id 发送一条业务消息。payload 原样交给对端，由对端业务层解码。成功返回 0。 */
CLIENT_CORE_API int ClientCoreSend(const char* peer_id, const uint8_t* data, uint32_t size);

/* 把最近一次错误写成 UTF-8 字符串。成功返回 0。 */
CLIENT_CORE_API int ClientCoreLastError(char* buffer, int capacity);

typedef struct ClientLanUser {
  char client_id[16];
  char display_name[128];
} ClientLanUser;

/* 读取当前局域网搜索到的用户。items 可容纳 capacity 条。total 返回实际条数。capacity 为 0 时只查询条数。成功返回 0。 */
CLIENT_CORE_API int ClientCoreGetLanUsers(ClientLanUser* items, int capacity, int* total);

#ifdef __cplusplus
}
#endif

#endif  // HYBRID_CLIENT_CORE_EXPORT_H_
