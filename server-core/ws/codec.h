#ifndef HYBRID_SERVER_CORE_CODEC_H_
#define HYBRID_SERVER_CORE_CODEC_H_

#include "ws/ws.pb.h"

#include <chrono>
#include <cstdint>
#include <string>

inline std::int64_t MessageTimeMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

template <typename Message>
std::string EncodeMessage(hybrid::p2p::MessageType type, const Message& message) {
  hybrid::p2p::Envelope envelope;
  envelope.set_type(type);
  envelope.set_time_ms(MessageTimeMs());
  if (!message.SerializeToString(envelope.mutable_payload())) {
    return {};
  }
  std::string bytes;
  if (!envelope.SerializeToString(&bytes)) {
    return {};
  }
  return bytes;
}

inline std::string EncodePayload(hybrid::p2p::MessageType type, const std::string& payload) {
  hybrid::p2p::Envelope envelope;
  envelope.set_type(type);
  envelope.set_time_ms(MessageTimeMs());
  envelope.set_payload(payload);
  std::string bytes;
  if (!envelope.SerializeToString(&bytes)) {
    return {};
  }
  return bytes;
}

#endif
