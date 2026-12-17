#ifndef HYBRID_CLIENT_CORE_CODEC_H_
#define HYBRID_CLIENT_CORE_CODEC_H_

#include "session.pb.h"

#include <string>

template <typename Message>
std::string encode_message(hybrid::p2p::MessageType type, const Message& message) {
  hybrid::p2p::Envelope envelope;
  envelope.set_type(type);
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
  envelope.set_payload(payload);
  std::string bytes;
  if (!envelope.SerializeToString(&bytes)) {
    return {};
  }
  return bytes;
}

#endif
