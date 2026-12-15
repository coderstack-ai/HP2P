#ifndef HYBRID_SERVER_CORE_LOG_H_
#define HYBRID_SERVER_CORE_LOG_H_

#include <iostream>
#include <string>

namespace hybrid::server {

inline void log_msg(const std::string& text) {
  std::cerr << "[server-core] " << text << '\n';
}

}  // namespace hybrid::server

#endif
