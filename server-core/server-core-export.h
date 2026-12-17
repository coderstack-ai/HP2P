#ifndef HYBRID_SERVER_CORE_EXPORT_H_
#define HYBRID_SERVER_CORE_EXPORT_H_

#include <stdint.h>

#if defined(_WIN32)
#  if defined(SERVER_CORE_BUILD)
#    define SERVER_CORE_API __declspec(dllexport)
#  else
#    define SERVER_CORE_API __declspec(dllimport)
#  endif
#else
#  define SERVER_CORE_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* 业务消息的 payload 原样回调，由调用方解码。data 只在回调期间有效。fn 可以为空。 */
typedef void (*ServerCoreBusinessFn)(const char* client_id, const uint8_t* data, uint32_t size, void* user);

/* 在 ws_port 上创建并启动 WebSocket 服务。进程结束时停止。成功返回 0。 */
SERVER_CORE_API int ServerCoreCreate(uint16_t ws_port, ServerCoreBusinessFn fn, void* user);

#ifdef __cplusplus
}
#endif

#endif  // HYBRID_SERVER_CORE_EXPORT_H_
