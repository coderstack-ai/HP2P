#ifndef HYBRID_SERVER_CORE_CODEC_H_
#define HYBRID_SERVER_CORE_CODEC_H_

#include "session.pb.h"

#include <string>

namespace hybrid::server {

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

}  // namespace hybrid::server

#endif
