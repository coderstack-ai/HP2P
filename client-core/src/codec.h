#ifndef HYBRID_CLIENT_CORE_CODEC_H_
#define HYBRID_CLIENT_CORE_CODEC_H_

#include "session.pb.h"

#include <chrono>
#include <cstdint>
#include <string>

inline std::int64_t message_time_ms() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

template <typename Message>
std::string encode_message(hybrid::p2p::MessageType type, const Message& message) {
  hybrid::p2p::Envelope envelope;
  envelope.set_type(type);
  envelope.set_time_ms(message_time_ms());
  if (!message.SerializeToString(envelope.mutable_payload())) {
    return {};
  }
  std::string bytes;
  if (!envelope.SerializeToString(&bytes)) {
    return {};
  }
  return bytes;
}

inline std::string encode_payload(hybrid::p2p::MessageType type, const std::string& payload) {
  hybrid::p2p::Envelope envelope;
  envelope.set_type(type);
  envelope.set_time_ms(message_time_ms());
  envelope.set_payload(payload);
  std::string bytes;
  if (!envelope.SerializeToString(&bytes)) {
    return {};
  }
  return bytes;
}

#endif
