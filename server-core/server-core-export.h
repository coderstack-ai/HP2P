#ifndef HYBRID_SERVER_CORE_EXPORT_H_
#define HYBRID_SERVER_CORE_EXPORT_H_

#include <stdint.h>

#define SERVER_CORE_API

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*ServerCoreBusinessFn)(const char* client_id, const uint8_t* data, uint32_t size, void* user);

/* 启动 WebSocket、UDP 和 TCP 服务。host 与 udp_port 写入登陆应答，供客户端连接 UDP 和 TCP。进程结束时停止。成功返回 0。fn 和 user 保留，当前不使用。 */
SERVER_CORE_API int ServerCoreCreate(uint16_t ws_port, uint16_t udp_port, const char* host, ServerCoreBusinessFn fn, void* user);

#ifdef __cplusplus
}
#endif

#endif  // HYBRID_SERVER_CORE_EXPORT_H_
