#include "server-core-export.h"

#include "logger.h"
#include "tcp_server.h"
#include "udp_server.h"
#include "ws_server.h"

#include <iostream>
#include <stdexcept>

extern "C" int ServerCoreCreate(std::uint16_t ws_port, std::uint16_t udp_port, const char* host, ServerCoreBusinessFn fn, void* user) {
  try {
    (void)fn;
    (void)user;
    UdpServer::GetInstance().Start(udp_port);
    TcpServer::GetInstance().Start(udp_port);
    WsServer::GetInstance().Start(ws_port, udp_port, host == nullptr ? "" : host);
  } catch (const std::exception &ex) {
    LOG_ERROR("{}", ex.what());
    std::cerr << ex.what() << std::endl;
    return 1;
  }
  return 0;
}
