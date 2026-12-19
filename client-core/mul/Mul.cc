#include "Mul.h"

#include "MulReceiver.h"
#include "MulSender.h"

namespace {

constexpr const char* kGroup = "239.255.0.1";
constexpr unsigned short kPort = 9112;

} // namespace

Mul& Mul::GetInstance() {
  static Mul instance;
  return instance;
}

void Mul::start() {
  MulReceiver::GetInstance().start(kGroup, kPort, nullptr);
  MulSender::GetInstance().start(kGroup, kPort);
}
