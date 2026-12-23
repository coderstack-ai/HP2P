# client-core

`client-core` 是客户端核心库。对外提供 C 接口，内部按职责拆成三块，彼此独立：

- `mul/`：局域网组播广播与接收
- `server/`：与服务器通讯，包括 WSS 和 UDP 打洞
- `user/`：与远程用户之间的 QUIC 消息收发

根目录只保留对外导出接口和构建文件。

## 目录

```
client-core/
  README.md
  CMakeLists.txt
  client-core-export.h
  client-core-export.cc
  mul/
  server/
  user/
```

## 根目录

| 文件 | 说明 |
| --- | --- |
| `client-core-export.h` | 对外 C 接口。创建客户端、发送业务消息、媒体和实时流，以及读取局域网用户。 |
| `client-core-export.cc` | C 接口实现。启动时依次拉起用户消息、局域网组播、服务器 UDP 和 WSS。 |
| `CMakeLists.txt` | 生成静态库 `client-core`。 |

### 对外接口

| 接口 | 功能 |
| --- | --- |
| `ClientCoreCreate` | 用连接地址、服务器名、客户端 ID、显示名和广播类型启动核心。 |
| `ClientCoreSend` | 向指定账户发送一条业务消息，文本也走这条接口。 |
| `ClientCoreSendMedia` | 向指定账户发送图片、视频、音频或文件。 |
| `ClientCoreSendStream` | 向指定账户发送一帧实时音频或视频。 |
| `ClientCoreSetMediaHandler` | 设置媒体接收回调。 |
| `ClientCoreSetStreamHandler` | 设置实时流接收回调。 |
| `ClientCoreGetLanUsers` | 读取当前局域网发现到的用户。 |
| `ClientCoreLastError` | 读取最近一次错误信息。 |

## mul/

负责局域网 IPv4 组播。向组播地址广播本机信息，并接收同一广播域里其他用户的宣告。组播地址是 `239.255.0.1`，端口是 `9112`。

| 文件 | 说明 |
| --- | --- |
| `mul.h` / `mul.cc` | 组播入口。启动发送和接收，保存本机局域网端口，并汇总当前发现到的用户。 |
| `mul_sender.h` / `mul_sender.cc` | 组播发送。周期性宣告本机 `client_id`、显示名、广播类型、服务器名和 `lan_port`。 |
| `mul_receiver.h` / `mul_receiver.cc` | 组播接收。解析其他用户的宣告，维护局域网用户列表，超时未再出现的用户会被清掉。 |

发现到的用户信息包括 `client_id`、显示名、局域网 IPv4 和 `lan_port`。

## server/

负责和服务器通讯。WSS 走登录、心跳和对端查询；UDP 负责向服务器打洞，并拿到公网映射地址。

| 文件 | 说明 |
| --- | --- |
| `wss_client.h` / `wss_client.cc` | WSS 客户端。连接服务器 443 端口，完成 TLS 和 WebSocket 握手，处理登录、心跳、对端查询和对端上线通知。 |
| `udp_client.h` / `udp_client.cc` | 服务器 UDP 客户端。向服务器 UDP 端口发心跳，根据应答记录公网 IPv4 和端口；也用于向对端发送打洞报文。 |

WSS 登录成功后，会把服务器下发的 UDP 端口交给 `UdpClient`。心跳应答里的公网地址会写回 WSS，供后续心跳上报。查询对端时，服务器返回对方的 IPv4、IPv4 端口、IPv6 和 IPv6 端口。

## user/

负责和远程用户收发消息。每个远程用户对应一条 QUIC 连接，按用户 ID 区分。业务消息、媒体文件和实时音视频都走 QUIC。

| 文件 | 说明 |
| --- | --- |
| `msg.h` / `msg.cc` | 用户消息入口。按远程用户 ID 管理 QUIC 连接，负责选路、建连、发送和接收回调。 |
| `quic/quic.h` / `quic/quic.cc` | QUIC 实现。包含监听、公共上下文、单用户连接，以及 QUIC 自己的 UDP client。 |
| `udp/udp_server.h` / `udp/udp_server.cc` | 本机 UDP 端口。绑定 `10000` 到 `20000` 之间的端口，接收 UDP 报文并交给上层处理。 |

### 消息路径

`Msg` 发送时按这个顺序找路：

1. 该远程用户已有可用 QUIC 连接，直接复用
2. 局域网发现到对方，用对方的 `lan_ipv4` 和 `lan_port` 建 QUIC
3. 服务器查到对方 IPv6，用 IPv6 地址和端口建 QUIC
4. 先 UDP 打洞，再用对方公网 IPv4 和端口建 QUIC

`QuicEngine` 只保留一份监听和公共上下文。`Msg` 用远程用户 ID 保存各自的 `QuicConn`。对端连进来时，先由监听收下，握手并识别用户 ID 后再挂到对应连接上。

QUIC 连接远程用户时，会带上对端 IPv4 或 IPv6 地址和端口，并创建自己的 UDP client。这个 UDP client 只服务 QUIC，和 `server/` 里连服务器的 `UdpClient` 分开。

## 启动顺序

`ClientCoreCreate` 的启动顺序是：

1. `Msg::Start`：启动用户侧 UDP 和 QUIC
2. `Mul::Start`：启动局域网组播发送和接收
3. `UdpClient::Start`：启动服务器 UDP 客户端
4. `WssClient::Start`：连接服务器并登录
