#ifndef HYBRID_CLIENT_CORE_EXPORT_H_
#define HYBRID_CLIENT_CORE_EXPORT_H_

#include <stdint.h>

#define CLIENT_CORE_API

#ifdef __cplusplus
extern "C" {
#endif

/* 业务消息的 payload 原样回调，由调用方解码。data 只在回调期间有效。fn 可以为空。 */
typedef void (*ClientCoreBusinessFn)(const uint8_t *data, uint32_t size, void *user);

/* 收到图片、视频、音频或文件。kind 为 image、video、audio 或 file。data 只在回调期间有效。 */
typedef void (*ClientCoreMediaFn)(const char *account_id, const char *kind, const char *name, const uint8_t *data, uint32_t size, void *user);

/* 媒体开始接收和接收过程中的进度。received 和 total 的单位是字节。 */
typedef void (*ClientCoreMediaProgressFn)(const char *account_id, const char *kind, const char *name, uint32_t received, uint32_t total, void *user);

/* 收到实时流。kind 为 1 音频、2 视频。data 只在回调期间有效。 */
typedef void (*ClientCoreStreamFn)(const char *account_id, int kind, const uint8_t *data, uint32_t size, void *user);

CLIENT_CORE_API int ClientCoreInit();
/* 停止 Init 启动的组播、UDP 和 WSS 工作线程。成功返回 0。之后可以再次 Init。 */
CLIENT_CORE_API int ClientCoreDeinit();

/* 连接 connect_host 的 443 端口。server_name 用于 TLS 和 WebSocket Host。成功返回 0。 */
CLIENT_CORE_API int ClientCoreCreate(const char *connect_host, const char *server_name, const char *client_id, const char *client_name, const char *broadcast_type,
                                     ClientCoreBusinessFn fn);

/* 通过 QUIC 向指定账户发送一条业务消息，文本消息走这条接口。payload 原样交给对端，由对端业务层解码。成功返回 0。via 返回发送通道：LAN、IPV4、IPV6 或 UDP。 */
CLIENT_CORE_API int ClientCoreSend(const char *account_id, const uint8_t *data, uint32_t size, char *via, int via_capacity);

/* 设置媒体接收回调。成功返回 0。 */
CLIENT_CORE_API int ClientCoreSetMediaHandler(ClientCoreMediaFn fn, void *user);

/* 设置媒体接收进度回调。成功返回 0。 */
CLIENT_CORE_API int ClientCoreSetMediaProgressHandler(ClientCoreMediaProgressFn fn, void *user);

/* 设置媒体发送进度回调。sent 和 total 的单位是字节。成功返回 0。 */
CLIENT_CORE_API int ClientCoreSetMediaSendProgressHandler(ClientCoreMediaProgressFn fn, void *user);

/* 通过 QUIC 独立流发送图片、视频、音频或文件。多个文件可以同时传输。成功返回 0。 */
CLIENT_CORE_API int ClientCoreSendMedia(const char *account_id, const char *kind, const char *name, const uint8_t *data, uint32_t size, char *via, int via_capacity);

/* 设置实时流接收回调。成功返回 0。 */
CLIENT_CORE_API int ClientCoreSetStreamHandler(ClientCoreStreamFn fn, void *user);

/* 发送一帧实时音频或视频。kind 为 1 音频、2 视频。上一帧尚未送出时丢弃本帧。成功返回 0。 */
CLIENT_CORE_API int ClientCoreSendStream(const char *account_id, int kind, const uint8_t *data, uint32_t size);

/* 把最近一次错误写成 UTF-8 字符串。成功返回 0。 */
CLIENT_CORE_API int ClientCoreLastError(char *buffer, int capacity);

typedef struct ClientLanUser {
  char client_id[16];
  char display_name[128];
  char lan_ipv4[64];
  unsigned short lan_port;
} ClientLanUser;

/* 读取当前局域网搜索到的用户。items 可容纳 capacity 条。total 返回实际条数。capacity 为 0 时只查询条数。成功返回 0。 */
CLIENT_CORE_API int ClientCoreGetLanUsers(ClientLanUser *items, int capacity, int *total);

typedef struct ClientLanAdapter {
  char name[128];
  char ipv4[64];
} ClientLanAdapter;

/* 读取本机可用网卡。items 可容纳 capacity 条。total 返回实际条数。capacity 为 0 时只查询条数。成功返回 0。 */
CLIENT_CORE_API int ClientCoreGetLanAdapters(ClientLanAdapter *items, int capacity, int *total);

/* 指定组播使用的网卡 IPv4。空字符串表示使用全部网卡。成功返回 0。 */
CLIENT_CORE_API int ClientCoreSetLanAdapter(const char *ipv4);

#ifdef __cplusplus
}
#endif

#endif // HYBRID_CLIENT_CORE_EXPORT_H_
