#ifndef HYBRID_CLIENT_CORE_EXPORT_H_
#define HYBRID_CLIENT_CORE_EXPORT_H_

#include <stdint.h>

#if defined(_WIN32)
#  if defined(CLIENT_CORE_BUILD)
#    define CLIENT_CORE_API __declspec(dllexport)
#  else
#    define CLIENT_CORE_API __declspec(dllimport)
#  endif
#else
#  define CLIENT_CORE_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* 业务消息的 payload 原样回调，由调用方解码。data 只在回调期间有效。fn 可以为空。 */
typedef void (*ClientCoreBusinessFn)(const uint8_t* data, uint32_t size, void* user);

/* 连接 host:port，发送登陆并保持心跳。已经连接时直接返回。成功返回 0。 */
CLIENT_CORE_API int ClientCoreCreate(const char* host, uint16_t port, const char* client_id,
                                     const char* display_name, ClientCoreBusinessFn fn, void* user);

/* 发送一条业务消息。payload 原样交给对端，由对端业务层解码。成功返回 0。 */
CLIENT_CORE_API int ClientCoreSend(const uint8_t* data, uint32_t size);

#ifdef __cplusplus
}
#endif

#endif  // HYBRID_CLIENT_CORE_EXPORT_H_
