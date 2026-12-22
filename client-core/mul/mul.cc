#include "mul.h"

#include "mul_receiver.h"
#include "mul_sender.h"

Mul& Mul::GetInstance() {
  static Mul instance;
  return instance;
}

void Mul::Start(const std::string& client_id, const std::string& display_name,
                const std::string& broadcast_type, const std::string& server_name) {
  client_id_ = client_id;
  display_name_ = display_name;
  broadcast_type_ = broadcast_type;
  server_name_ = server_name;
  MulReceiver::GetInstance().Start(group_, port_, client_id, broadcast_type, server_name);
  MulSender::GetInstance().Start(group_, port_, client_id, display_name, broadcast_type,
                                 server_name);
}

void Mul::SetLanPort(unsigned short lan_port) {
  MulSender::GetInstance().SetLanPort(lan_port);
}

std::vector<MulUser> Mul::GetUsers() {
  std::vector<MulUser> users;
  for (const auto& client : MulReceiver::GetInstance().GetUsers()) {
    users.push_back(MulUser{client.client_id, client.display_name, client.lan_ipv4,
                            client.lan_port});
  }
  return users;
}
