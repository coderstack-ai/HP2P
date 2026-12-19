#include "mul.h"

#include "mul_receiver.h"
#include "mul_sender.h"

Mul& Mul::GetInstance() {
  static Mul instance;
  return instance;
}

void Mul::Start(const std::string& client_id, const std::string& display_name) {
  client_id_ = client_id;
  display_name_ = display_name;
  MulReceiver::GetInstance().Start(group_, port_, client_id);
  MulSender::GetInstance().Start(group_, port_, client_id, display_name);
}

std::vector<MulUser> Mul::GetUsers() {
  std::vector<MulUser> users;
  for (const auto& client : MulReceiver::GetInstance().GetUsers()) {
    users.push_back(MulUser{client.client_id, client.display_name});
  }
  return users;
}
