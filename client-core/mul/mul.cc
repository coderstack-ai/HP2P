#include "mul.h"

#include "mul_receiver.h"
#include "mul_sender.h"

Mul &Mul::GetInstance() {
  static Mul instance;
  return instance;
}

Mul::Mul() {
  MulReceiver::GetInstance();
  MulSender::GetInstance();
  MulReceiver::GetInstance().SetGroup(group_, port_);
  MulSender::GetInstance().SetGroup(group_, port_);
}

void Mul::SetClient(const std::string &client_id, const std::string &client_name) {
  client_id_ = client_id;
  client_name_ = client_name;
  MulReceiver::GetInstance().SetClient(client_id);
  MulSender::GetInstance().SetClient(client_id, client_name);
}
void Mul::SetBroadcastType(const std::string &broadcast_type) {
  broadcast_type_ = broadcast_type;
  MulReceiver::GetInstance().SetBroadcastType(broadcast_type);
  MulSender::GetInstance().SetBroadcastType(broadcast_type);
}
void Mul::SetServerName(const std::string &server_name) {
  server_name_ = server_name;
  MulReceiver::GetInstance().SetServerName(server_name);
  MulSender::GetInstance().SetServerName(server_name);
}
void Mul::SetLanPort(unsigned short lan_port) { MulSender::GetInstance().SetLanPort(lan_port); }

std::vector<MulUser> Mul::GetUsers() {
  std::vector<MulUser> users;
  for (const auto &client : MulReceiver::GetInstance().GetUsers()) {
    users.push_back(MulUser{client.client_id, client.display_name, client.lan_ipv4, client.lan_port});
  }
  return users;
}
