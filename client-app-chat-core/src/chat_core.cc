#include "src/chat_core.h"

#include "client-core-export.h"
#include "db/account.h"
#include "db/base.h"
#include "logger.h"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <vector>

namespace {

std::int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

bool IsClientId(const char* id) {
  if (id == nullptr) {
    return false;
  }
  const std::size_t length = std::strlen(id);
  if (length < 6 || length > 12) {
    return false;
  }
  for (std::size_t i = 0; i < length; ++i) {
    if (id[i] < '0' || id[i] > '9') {
      return false;
    }
  }
  return true;
}

void CopyField(char* dest, std::size_t capacity, const std::string& src) {
  const std::size_t copy = src.size() < capacity - 1 ? src.size() : capacity - 1;
  if (copy > 0) {
    std::memcpy(dest, src.data(), copy);
  }
  dest[copy] = '\0';
}

}  // namespace

ChatCore& ChatCore::GetInstance() {
  static ChatCore instance;
  return instance;
}

int ChatCore::Fail(const std::string& error) {
  error_ = error;
  return 1;
}

void ChatCore::ClearError() { error_.clear(); }

void ChatCore::BusinessCallback(const std::uint8_t* data, std::uint32_t size, void*) {
  GetInstance().OnBusiness(data, size);
}

void ChatCore::OnBusiness(const std::uint8_t* data, std::uint32_t size) {
  if (size > 0 && data == nullptr) {
    return;
  }
  const std::string payload(size == 0 ? std::string()
                                      : std::string(reinterpret_cast<const char*>(data), size));
  const auto split = payload.find('\n');
  if (split == std::string::npos || split < 6 || split > 12) {
    return;
  }
  const std::string sender = payload.substr(0, split);
  if (!IsClientId(sender.c_str())) {
    return;
  }
  const std::string body = payload.substr(split + 1);
  if (body.empty()) {
    return;
  }
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_ || !AccountDb::GetInstance().IsOpen() || sender == client_id_) {
    return;
  }
  std::string error;
  if (!AccountDb::GetInstance().AddMessage(sender, sender, body, NowMs(), error)) {
    LOG_ERROR("save message failed: {}", error);
  }
}

int ChatCore::Init() {
  std::lock_guard<std::mutex> lock(mu_);
  std::string error;
  if (!BaseDb::GetInstance().Open(error)) {
    return Fail(error.empty() ? "打开数据库失败" : error);
  }
  const auto log_path = BaseDb::GetInstance().LogPath();
  if (!logger_is_init.load()) {
    LoggerInit(log_path.empty() ? "chat-core.log" : log_path);
  }
  ClearError();
  return 0;
}

void ChatCore::Shutdown() {
  std::lock_guard<std::mutex> lock(mu_);
  AccountDb::GetInstance().Close();
  BaseDb::GetInstance().Close();
  logged_in_ = false;
  client_id_.clear();
  display_name_.clear();
}

int ChatCore::GetServers(ChatServer* items, int capacity, int* total) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!BaseDb::GetInstance().IsOpen()) {
    return Fail("数据库未打开");
  }
  if (total == nullptr || capacity < 0 || (capacity > 0 && items == nullptr)) {
    return Fail("参数无效");
  }
  std::string error;
  if (!BaseDb::GetInstance().ListServers(items, capacity, total, error)) {
    return Fail(error.empty() ? "读取服务器列表失败" : error);
  }
  ClearError();
  return 0;
}

int ChatCore::GetUsernames(ChatUsername* items, int capacity, int* total) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!BaseDb::GetInstance().IsOpen()) {
    return Fail("数据库未打开");
  }
  if (total == nullptr || capacity < 0 || (capacity > 0 && items == nullptr)) {
    return Fail("参数无效");
  }
  std::string error;
  if (!BaseDb::GetInstance().ListUsernames(items, capacity, total, error)) {
    return Fail(error.empty() ? "读取用户名列表失败" : error);
  }
  ClearError();
  return 0;
}

int ChatCore::Login(const char* connect_host, const char* server_name, const char* client_id,
                    const char* display_name) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!BaseDb::GetInstance().IsOpen()) {
    return Fail("数据库未打开");
  }
  if (logged_in_) {
    return Fail("已经登录");
  }
  if (connect_host == nullptr || connect_host[0] == '\0' || server_name == nullptr ||
      server_name[0] == '\0') {
    return Fail("服务器地址为空");
  }
  if (!IsClientId(client_id)) {
    return Fail("客户端id必须是6到12位数字");
  }
  std::string stored_name;
  std::string error;
  if (!BaseDb::GetInstance().GetDisplayName(client_id, stored_name, error)) {
    return Fail(error.empty() ? "读取名称失败" : error);
  }
  const char* name = !stored_name.empty()
                         ? stored_name.c_str()
                         : (display_name != nullptr && display_name[0] != '\0' ? display_name
                                                                                : client_id);
  if (std::strlen(name) > 127) {
    return Fail("显示名过长");
  }
  error.clear();
  if (!AccountDb::GetInstance().Open(client_id, error)) {
    return Fail(error.empty() ? "打开账号数据库失败" : error);
  }
  if (ClientCoreCreate(connect_host, server_name, client_id, name, BusinessCallback, nullptr) !=
      0) {
    AccountDb::GetInstance().Close();
    return Fail("登录失败");
  }
  if (!BaseDb::GetInstance().SaveAccount(client_id, name, connect_host, server_name, 443, NowMs(),
                                          error)) {
    AccountDb::GetInstance().Close();
    return Fail(error.empty() ? "保存账号失败" : error);
  }
  client_id_ = client_id;
  display_name_ = name;
  logged_in_ = true;
  ClearError();
  LOG_INFO("{} login", client_id_);
  return 0;
}

int ChatCore::GetDisplayName(char* buffer, int capacity) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_) {
    return Fail("请先登录");
  }
  if (buffer == nullptr || capacity <= 0) {
    return Fail("参数无效");
  }
  const std::string name = display_name_.empty() ? client_id_ : display_name_;
  const std::size_t copy = name.size() < static_cast<std::size_t>(capacity - 1)
                               ? name.size()
                               : static_cast<std::size_t>(capacity - 1);
  if (copy > 0) {
    std::memcpy(buffer, name.data(), copy);
  }
  buffer[copy] = '\0';
  ClearError();
  return 0;
}

int ChatCore::GetLogPath(char* buffer, int capacity) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!BaseDb::GetInstance().IsOpen()) {
    return Fail("数据库未打开");
  }
  if (buffer == nullptr || capacity <= 0) {
    return Fail("参数无效");
  }
  const auto log_path = BaseDb::GetInstance().LogPath();
  if (log_path.empty()) {
    return Fail("无法获取日志路径");
  }
  const auto utf8_path = std::filesystem::path(log_path).u8string();
  const std::string path(utf8_path.begin(), utf8_path.end());
  if (path.size() >= static_cast<std::size_t>(capacity)) {
    return Fail("日志路径过长");
  }
  if (!path.empty()) {
    std::memcpy(buffer, path.data(), path.size());
  }
  buffer[path.size()] = '\0';
  ClearError();
  return 0;
}

int ChatCore::SetDisplayName(const char* display_name) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_) {
    return Fail("请先登录");
  }
  if (display_name == nullptr || display_name[0] == '\0') {
    return Fail("名称不能为空");
  }
  if (std::strlen(display_name) > 127) {
    return Fail("名称过长");
  }
  std::string error;
  if (!BaseDb::GetInstance().UpdateDisplayName(client_id_, display_name, NowMs(), error)) {
    return Fail(error.empty() ? "保存名称失败" : error);
  }
  display_name_ = display_name;
  ClearError();
  return 0;
}

int ChatCore::AddFriend(const char* friend_id, const char* display_name) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_) {
    return Fail("请先登录");
  }
  if (!IsClientId(friend_id)) {
    return Fail("好友id必须是6到12位数字");
  }
  if (client_id_ == friend_id) {
    return Fail("不能添加自己");
  }
  if (display_name == nullptr || display_name[0] == '\0') {
    return Fail("备注名称不能为空");
  }
  if (std::strlen(display_name) > 127) {
    return Fail("备注名称过长");
  }
  std::string error;
  if (!AccountDb::GetInstance().AddFriend(friend_id, display_name, NowMs(), error)) {
    return Fail(error.empty() ? "添加好友失败" : error);
  }
  ClearError();
  LOG_INFO("{} add friend {}", client_id_, friend_id);
  return 0;
}

int ChatCore::GetFriends(ChatFriend* items, int capacity, int* total) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_) {
    return Fail("请先登录");
  }
  if (total == nullptr || capacity < 0 || (capacity > 0 && items == nullptr)) {
    return Fail("参数无效");
  }
  std::string error;
  if (!AccountDb::GetInstance().ListFriends(items, capacity, total, error)) {
    return Fail(error.empty() ? "读取好友失败" : error);
  }
  ClearError();
  return 0;
}

int ChatCore::GetLanUsers(ChatLanUser* items, int capacity, int* total) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_) {
    return Fail("请先登录");
  }
  if (total == nullptr || capacity < 0 || (capacity > 0 && items == nullptr)) {
    return Fail("参数无效");
  }
  int lan_total = 0;
  if (ClientCoreGetLanUsers(nullptr, 0, &lan_total) != 0) {
    return Fail("读取局域网用户失败");
  }
  std::vector<ClientLanUser> users(lan_total > 0 ? static_cast<std::size_t>(lan_total) : 0);
  if (lan_total > 0 &&
      ClientCoreGetLanUsers(users.data(), lan_total, &lan_total) != 0) {
    return Fail("读取局域网用户失败");
  }
  int count = 0;
  for (const auto& user : users) {
    if (count >= lan_total) {
      break;
    }
    if (items != nullptr && count < capacity) {
      CopyField(items[count].client_id, sizeof(items[count].client_id),
                std::string(user.client_id));
      CopyField(items[count].display_name, sizeof(items[count].display_name),
                std::string(user.display_name));
    }
    ++count;
  }
  *total = count;
  ClearError();
  return 0;
}

int ChatCore::GetConversations(ChatConversation* items, int capacity, int* total) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_) {
    return Fail("请先登录");
  }
  if (total == nullptr || capacity < 0 || (capacity > 0 && items == nullptr)) {
    return Fail("参数无效");
  }
  std::string error;
  if (!AccountDb::GetInstance().ListConversations(items, capacity, total, error)) {
    return Fail(error.empty() ? "读取通讯列表失败" : error);
  }
  ClearError();
  return 0;
}

int ChatCore::SendChatMessage(const char* peer_id, const char* body) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_ || !AccountDb::GetInstance().IsOpen()) {
    return Fail("请先登录");
  }
  if (!IsClientId(peer_id)) {
    return Fail("好友id必须是6到12位数字");
  }
  if (body == nullptr || body[0] == '\0') {
    return Fail("消息为空");
  }
  if (std::strlen(body) > 1023) {
    return Fail("消息过长");
  }
  const std::string payload = client_id_ + "\n" + body;
  if (ClientCoreSend(reinterpret_cast<const std::uint8_t*>(payload.data()),
                     static_cast<std::uint32_t>(payload.size())) != 0) {
    return Fail("发送失败");
  }
  std::string error;
  if (!AccountDb::GetInstance().AddMessage(peer_id, client_id_, body, NowMs(), error)) {
    return Fail(error.empty() ? "保存消息失败" : error);
  }
  ClearError();
  return 0;
}

int ChatCore::GetMessages(const char* peer_id, ChatMessage* items, int capacity, int* total) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_ || !AccountDb::GetInstance().IsOpen()) {
    return Fail("请先登录");
  }
  if (!IsClientId(peer_id)) {
    return Fail("好友id必须是6到12位数字");
  }
  if (total == nullptr || capacity < 0 || (capacity > 0 && items == nullptr)) {
    return Fail("参数无效");
  }
  std::string error;
  if (!AccountDb::GetInstance().ListMessages(peer_id, items, capacity, total, error)) {
    return Fail(error.empty() ? "读取历史消息失败" : error);
  }
  ClearError();
  return 0;
}

int ChatCore::LastError(char* buffer, int capacity) {
  std::lock_guard<std::mutex> lock(mu_);
  if (buffer == nullptr || capacity <= 0) {
    return 1;
  }
  const std::size_t length = error_.size();
  const std::size_t copy = length < static_cast<std::size_t>(capacity - 1)
                               ? length
                               : static_cast<std::size_t>(capacity - 1);
  if (copy > 0) {
    std::memcpy(buffer, error_.data(), copy);
  }
  buffer[copy] = '\0';
  return 0;
}
