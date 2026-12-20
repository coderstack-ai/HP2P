#include "src/chat_core.h"

#include "client-core-export.h"
#include "db/account.h"
#include "db/base.h"
#include "logger.h"

#include "json.hpp"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

#ifdef _WIN32
void ModuleAnchor() {}
#endif

std::int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

bool IsClientId(const char *id) {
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

bool IsGroupId(const char *id) {
  if (id == nullptr) {
    return false;
  }
  const std::string value(id);
  const auto split = value.find('_');
  if (split == std::string::npos || split < 6 || split > 12) {
    return false;
  }
  if (!IsClientId(value.substr(0, split).c_str())) {
    return false;
  }
  const std::string stamp = value.substr(split + 1);
  if (stamp.empty() || stamp.size() > 19) {
    return false;
  }
  for (char ch : stamp) {
    if (ch < '0' || ch > '9') {
      return false;
    }
  }
  return value.size() < sizeof(ChatGroup::group_id);
}

bool HasMember(const std::string &members, const std::string &member_id) {
  std::string current;
  for (char ch : members) {
    if (ch == ',') {
      if (current == member_id) {
        return true;
      }
      current.clear();
    } else {
      current.push_back(ch);
    }
  }
  return current == member_id;
}

std::vector<std::string> SplitMembers(const std::string &members) {
  std::vector<std::string> result;
  std::string current;
  for (char ch : members) {
    if (ch == ',') {
      if (!current.empty()) {
        result.push_back(current);
        current.clear();
      }
    } else {
      current.push_back(ch);
    }
  }
  if (!current.empty()) {
    result.push_back(current);
  }
  return result;
}

void CopyField(char *dest, std::size_t capacity, const std::string &src) {
  const std::size_t copy =
      src.size() < capacity - 1 ? src.size() : capacity - 1;
  if (copy > 0) {
    std::memcpy(dest, src.data(), copy);
  }
  dest[copy] = '\0';
}

} // namespace

ChatCore &ChatCore::GetInstance() {
  static ChatCore instance;
  return instance;
}

int ChatCore::Fail(const std::string &error) {
  error_ = error;
  return 1;
}

void ChatCore::ClearError() { error_.clear(); }

void ChatCore::BusinessCallback(const std::uint8_t *data, std::uint32_t size,
                                void *) {
  GetInstance().OnBusiness(data, size);
}

void ChatCore::OnBusiness(const std::uint8_t *data, std::uint32_t size) {
  if (size > 0 && data == nullptr) {
    return;
  }
  const std::string payload(
      size == 0 ? std::string()
                : std::string(reinterpret_cast<const char *>(data), size));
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
  if (!logged_in_ || !AccountDb::GetInstance().IsOpen() ||
      sender == client_id_) {
    return;
  }
  std::string error;
  constexpr char kGroupPrefix[] = "HP2PGROUP\n";
  std::string obj = sender;
  std::string content = body;
  if (body.rfind(kGroupPrefix, 0) == 0) {
    const std::string rest = body.substr(sizeof(kGroupPrefix) - 1);
    const auto id_end = rest.find('\n');
    if (id_end == std::string::npos) {
      return;
    }
    const std::string group_id = rest.substr(0, id_end);
    content = rest.substr(id_end + 1);
    if (!IsGroupId(group_id.c_str()) || content.empty()) {
      return;
    }
    ChatGroup group{};
    bool found = false;
    if (!AccountDb::GetInstance().GetGroup(group_id, &group, &found, error) ||
        !found || !HasMember(group.members, client_id_) ||
        !HasMember(group.members, sender)) {
      return;
    }
    obj = group_id;
  } else {
    std::string block_stranger;
    if (AccountDb::GetInstance().GetSetting("block_stranger_message",
                                            block_stranger, error) &&
        block_stranger == "1") {
      bool is_friend = false;
      if (!AccountDb::GetInstance().HasFriend(sender, &is_friend, error) ||
          !is_friend) {
        return;
      }
    }
  }
  std::string stored = content;
  constexpr char kFilePrefix[] = "HP2PFILE\n";
  if (content.rfind(kFilePrefix, 0) == 0) {
    const auto kind_end = content.find('\n', sizeof(kFilePrefix) - 1);
    if (kind_end == std::string::npos) {
      return;
    }
    const auto name_end = content.find('\n', kind_end + 1);
    if (name_end == std::string::npos) {
      return;
    }
    const std::string kind = content.substr(
        sizeof(kFilePrefix) - 1, kind_end - (sizeof(kFilePrefix) - 1));
    const std::string filename =
        SafeFileName(content.substr(kind_end + 1, name_end - kind_end - 1));
    const std::string bytes = content.substr(name_end + 1);
    if ((kind != "image" && kind != "video" && kind != "file") ||
        filename.empty() || bytes.empty()) {
      return;
    }
    std::string path;
    if (!SaveMediaFile(filename, bytes, path, error)) {
      LOG_ERROR("save media failed: {}", error);
      return;
    }
    nlohmann::json media;
    media["kind"] = kind;
    media["name"] = filename;
    media["path"] = path;
    stored = media.dump();
  }
  if (!AccountDb::GetInstance().AddMessage(obj, sender, stored, NowMs(),
                                           error)) {
    LOG_ERROR("save message failed: {}", error);
  }
}

std::string ChatCore::ResolveDataDir() const {
#ifdef _WIN32
  HMODULE module = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                              GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(&ModuleAnchor),
                          &module) ||
      module == nullptr) {
    return {};
  }
  std::wstring module_path(MAX_PATH, L'\0');
  for (;;) {
    const DWORD length = GetModuleFileNameW(
        module, module_path.data(), static_cast<DWORD>(module_path.size()));
    if (length == 0) {
      return {};
    }
    if (length < module_path.size()) {
      module_path.resize(length);
      break;
    }
    module_path.resize(module_path.size() * 2);
  }
  return (std::filesystem::path(module_path).parent_path() / "data").string();
#else
  std::error_code ec;
  const auto exe = std::filesystem::read_symlink("/proc/self/exe", ec);
  if (ec) {
    return {};
  }
  return (exe.parent_path() / "data").string();
#endif
}

int ChatCore::Init() {
  std::lock_guard<std::mutex> lock(mu_);
  db_dir_ = ResolveDataDir();
  if (db_dir_.empty()) {
    return Fail("无法获取数据库路径");
  }
  std::string error;
  if (!BaseDb::GetInstance().Open(db_dir_, error)) {
    return Fail(error.empty() ? "打开数据库失败" : error);
  }
  const auto log_path =
      (std::filesystem::path(db_dir_) / "chat-core.log").string();
  if (!logger_is_init.load()) {
    LoggerInit(log_path);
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
  account_dir_.clear();
  db_dir_.clear();
}

int ChatCore::GetServers(ChatServer *items, int capacity, int *total) {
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

int ChatCore::GetUsernames(ChatUsername *items, int capacity, int *total) {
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

int ChatCore::Login(const char *connect_host, const char *server_name,
                    const char *client_id, const char *display_name) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!BaseDb::GetInstance().IsOpen()) {
    return Fail("数据库未打开");
  }
  if (logged_in_) {
    return Fail("已经登录");
  }
  if (connect_host == nullptr || connect_host[0] == '\0' ||
      server_name == nullptr || server_name[0] == '\0') {
    return Fail("服务器地址为空");
  }
  if (!IsClientId(client_id)) {
    return Fail("客户端id必须是6到12位数字");
  }
  std::string error;
  const char *name = display_name != nullptr && display_name[0] != '\0'
                         ? display_name
                         : client_id;
  if (std::strlen(name) > 127) {
    return Fail("显示名过长");
  }
  error.clear();
  account_dir_ = (std::filesystem::path(db_dir_) / client_id).string();
  std::error_code ec;
  std::filesystem::create_directories(account_dir_, ec);
  if (ec) {
    account_dir_.clear();
    return Fail("无法创建账号目录");
  }
  if (!AccountDb::GetInstance().Open(account_dir_, error)) {
    account_dir_.clear();
    return Fail(error.empty() ? "打开账号数据库失败" : error);
  }
  std::string saved_name;
  if (!AccountDb::GetInstance().GetSetting("name", saved_name, error)) {
    AccountDb::GetInstance().Close();
    account_dir_.clear();
    return Fail(error.empty() ? "读取名称失败" : error);
  }
  if (!saved_name.empty()) {
    name = saved_name.c_str();
  }
  if (ClientCoreCreate(connect_host, server_name, client_id, name, "app-chat",
                       BusinessCallback, nullptr) != 0) {
    AccountDb::GetInstance().Close();
    account_dir_.clear();
    char buffer[512];
    if (ClientCoreLastError(buffer, static_cast<int>(sizeof(buffer))) == 0 &&
        buffer[0] != '\0') {
      return Fail(buffer);
    }
    return Fail("登录失败");
  }
  if (!BaseDb::GetInstance().SaveAccount(client_id, connect_host, server_name,
                                         NowMs(), error)) {
    AccountDb::GetInstance().Close();
    account_dir_.clear();
    return Fail(error.empty() ? "保存账号失败" : error);
  }
  client_id_ = client_id;
  display_name_ = name;
  logged_in_ = true;
  ClearError();
  LOG_INFO("{} login", client_id_);
  return 0;
}

int ChatCore::GetDisplayName(char *buffer, int capacity) {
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

int ChatCore::GetLogPath(char *buffer, int capacity) {
  std::lock_guard<std::mutex> lock(mu_);
  if (db_dir_.empty()) {
    return Fail("无法获取日志路径");
  }
  if (buffer == nullptr || capacity <= 0) {
    return Fail("参数无效");
  }
  const auto log_path =
      (std::filesystem::path(db_dir_) / "chat-core.log").string();
  if (!std::filesystem::exists(log_path)) {
    std::ofstream out(log_path, std::ios::app);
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

int ChatCore::SetDisplayName(const char *display_name) {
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
  if (!AccountDb::GetInstance().SetSetting("name", display_name, error)) {
    return Fail(error.empty() ? "保存名称失败" : error);
  }
  display_name_ = display_name;
  ClearError();
  return 0;
}

int ChatCore::GetSetting(const char *key, char *buffer, int capacity) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_) {
    return Fail("请先登录");
  }
  if (key == nullptr || key[0] == '\0' || buffer == nullptr || capacity <= 0) {
    return Fail("参数无效");
  }
  std::string value;
  std::string error;
  if (!AccountDb::GetInstance().GetSetting(key, value, error)) {
    return Fail(error.empty() ? "读取设置失败" : error);
  }
  if (value.size() >= static_cast<std::size_t>(capacity)) {
    return Fail("设置值过长");
  }
  if (!value.empty()) {
    std::memcpy(buffer, value.data(), value.size());
  }
  buffer[value.size()] = '\0';
  ClearError();
  return 0;
}

int ChatCore::SetSetting(const char *key, const char *value) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_) {
    return Fail("请先登录");
  }
  if (key == nullptr || key[0] == '\0' || value == nullptr) {
    return Fail("参数无效");
  }
  std::string error;
  if (!AccountDb::GetInstance().SetSetting(key, value, error)) {
    return Fail(error.empty() ? "保存设置失败" : error);
  }
  ClearError();
  return 0;
}

int ChatCore::AddFriend(const char *friend_id, const char *display_name) {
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
  if (!AccountDb::GetInstance().AddFriend(friend_id, display_name, error)) {
    return Fail(error.empty() ? "添加好友失败" : error);
  }
  ClearError();
  LOG_INFO("{} add friend {}", client_id_, friend_id);
  return 0;
}

int ChatCore::DeleteFriend(const char *friend_id) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_) {
    return Fail("请先登录");
  }
  if (!IsClientId(friend_id)) {
    return Fail("好友id必须是6到12位数字");
  }
  std::string error;
  if (!AccountDb::GetInstance().DeleteFriend(friend_id, error)) {
    return Fail(error.empty() ? "删除好友失败" : error);
  }
  ClearError();
  LOG_INFO("{} delete friend {}", client_id_, friend_id);
  return 0;
}

int ChatCore::GetFriends(ChatFriend *items, int capacity, int *total) {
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

int ChatCore::GetLanUsers(ChatLanUser *items, int capacity, int *total) {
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
  std::vector<ClientLanUser> users(
      lan_total > 0 ? static_cast<std::size_t>(lan_total) : 0);
  if (lan_total > 0 &&
      ClientCoreGetLanUsers(users.data(), lan_total, &lan_total) != 0) {
    return Fail("读取局域网用户失败");
  }
  int count = 0;
  for (const auto &user : users) {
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

int ChatCore::EnsureSession(const char *obj) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_ || !AccountDb::GetInstance().IsOpen()) {
    return Fail("请先登录");
  }
  if (!IsClientId(obj) && !IsGroupId(obj)) {
    return Fail("会话对象无效");
  }
  std::string error;
  if (!AccountDb::GetInstance().EnsureSession(obj, error)) {
    return Fail(error.empty() ? "创建会话失败" : error);
  }
  ClearError();
  return 0;
}

int ChatCore::GetConversations(ChatConversation *items, int capacity,
                               int *total) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_) {
    return Fail("请先登录");
  }
  if (total == nullptr || capacity < 0 || (capacity > 0 && items == nullptr)) {
    return Fail("参数无效");
  }
  std::string error;
  if (!AccountDb::GetInstance().ListConversations(items, capacity, total,
                                                  error)) {
    return Fail(error.empty() ? "读取通讯列表失败" : error);
  }
  if (items != nullptr) {
    const int count = *total < capacity ? *total : capacity;
    for (int i = 0; i < count; ++i) {
      if (items[i].last_message[0] != '{') {
        continue;
      }
      try {
        const auto media = nlohmann::json::parse(items[i].last_message);
        if (!media.contains("kind") || !media.contains("name")) {
          continue;
        }
        CopyField(items[i].last_message, sizeof(items[i].last_message),
                  MediaPreview(media["kind"].get<std::string>(),
                               media["name"].get<std::string>()));
      } catch (const std::exception &) {
      }
    }
  }
  ClearError();
  return 0;
}

int ChatCore::SendChatMessage(const char *peer_id, const char *body) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_ || !AccountDb::GetInstance().IsOpen()) {
    return Fail("请先登录");
  }
  if (body == nullptr || body[0] == '\0') {
    return Fail("消息为空");
  }
  if (std::strlen(body) > 1023) {
    return Fail("消息过长");
  }
  if (IsGroupId(peer_id)) {
    ChatGroup group{};
    std::string error;
    if (!LoadGroup(peer_id, &group, error)) {
      return Fail(error.empty() ? "群组不存在" : error);
    }
    return SendToGroup(group, body, body);
  }
  if (!IsClientId(peer_id)) {
    return Fail("好友id必须是6到12位数字");
  }
  const std::string payload = client_id_ + "\n" + body;
  std::string error;
  if (!SendPayload(peer_id, payload, error)) {
    return Fail(error.empty() ? "发送失败" : error);
  }
  if (!AccountDb::GetInstance().AddMessage(peer_id, client_id_, body, NowMs(),
                                           error)) {
    return Fail(error.empty() ? "保存消息失败" : error);
  }
  ClearError();
  return 0;
}

int ChatCore::SendChatFile(const char *peer_id, const char *file_path) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_ || !AccountDb::GetInstance().IsOpen()) {
    return Fail("请先登录");
  }
  if (!IsClientId(peer_id) && !IsGroupId(peer_id)) {
    return Fail("好友id必须是6到12位数字");
  }
  if (file_path == nullptr || file_path[0] == '\0') {
    return Fail("文件路径为空");
  }
  std::string bytes;
  std::string error;
  if (!ReadFileBytes(file_path, bytes, error)) {
    return Fail(error.empty() ? "读取文件失败" : error);
  }
  const std::string filename =
      SafeFileName(std::filesystem::path(file_path).filename().string());
  return SendStoredMedia(peer_id, filename, bytes);
}

int ChatCore::SendChatBytes(const char *peer_id, const char *filename,
                            const std::uint8_t *data, int size) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_ || !AccountDb::GetInstance().IsOpen()) {
    return Fail("请先登录");
  }
  if (!IsClientId(peer_id) && !IsGroupId(peer_id)) {
    return Fail("好友id必须是6到12位数字");
  }
  if (filename == nullptr || filename[0] == '\0' || data == nullptr ||
      size <= 0) {
    return Fail("文件内容为空");
  }
  const std::string bytes(reinterpret_cast<const char *>(data),
                          static_cast<std::size_t>(size));
  return SendStoredMedia(peer_id, SafeFileName(filename), bytes);
}

int ChatCore::SendStoredMedia(const char *peer_id, const std::string &filename,
                              const std::string &bytes) {
  if (filename.empty()) {
    return Fail("文件名无效");
  }
  if (bytes.empty()) {
    return Fail("文件内容为空");
  }
  const std::string kind = FileKind(filename);
  std::string local_path;
  std::string error;
  if (!SaveMediaFile(filename, bytes, local_path, error)) {
    return Fail(error.empty() ? "保存文件失败" : error);
  }
  nlohmann::json media;
  media["kind"] = kind;
  media["name"] = filename;
  media["path"] = local_path;
  const std::string stored = media.dump();
  if (stored.size() >= sizeof(ChatMessage::body)) {
    return Fail("文件信息过长");
  }
  const std::string wire =
      std::string("HP2PFILE\n") + kind + "\n" + filename + "\n" + bytes;
  if (IsGroupId(peer_id)) {
    ChatGroup group{};
    if (!LoadGroup(peer_id, &group, error)) {
      return Fail(error.empty() ? "群组不存在" : error);
    }
    return SendToGroup(group, stored, wire);
  }
  const std::string payload = client_id_ + "\n" + wire;
  if (!SendPayload(peer_id, payload, error)) {
    return Fail(error.empty() ? "发送失败" : error);
  }
  if (!AccountDb::GetInstance().AddMessage(peer_id, client_id_, stored, NowMs(),
                                           error)) {
    return Fail(error.empty() ? "保存消息失败" : error);
  }
  ClearError();
  return 0;
}

std::string ChatCore::FileKind(const std::string &filename) const {
  const auto dot = filename.find_last_of('.');
  std::string ext = dot == std::string::npos ? std::string() : filename.substr(dot + 1);
  for (char &ch : ext) {
    if (ch >= 'A' && ch <= 'Z') {
      ch = static_cast<char>(ch - 'A' + 'a');
    }
  }
  if (ext == "jpg" || ext == "jpeg" || ext == "png" || ext == "gif" ||
      ext == "bmp" || ext == "webp") {
    return "image";
  }
  if (ext == "mp4" || ext == "wmv" || ext == "mov" || ext == "avi" ||
      ext == "mkv" || ext == "webm") {
    return "video";
  }
  return "file";
}

std::string ChatCore::SafeFileName(const std::string &filename) const {
  std::string name = std::filesystem::path(filename).filename().string();
  for (char &ch : name) {
    if (ch == '\\' || ch == '/' || ch == ':' || ch == '*' || ch == '?' ||
        ch == '"' || ch == '<' || ch == '>' || ch == '|' || ch == '\n' ||
        ch == '\r') {
      ch = '_';
    }
  }
  if (name.empty() || name == "." || name == "..") {
    return "file";
  }
  if (name.size() > 180) {
    name.resize(180);
  }
  return name;
}

std::string ChatCore::MediaPreview(const std::string &kind,
                                   const std::string &filename) const {
  if (kind == "image") {
    return "[图片] " + filename;
  }
  if (kind == "video") {
    return "[视频] " + filename;
  }
  return "[文件] " + filename;
}

bool ChatCore::SaveMediaFile(const std::string &filename, const std::string &bytes,
                             std::string &path, std::string &error) const {
  if (account_dir_.empty()) {
    error = "无法获取账户工作目录";
    return false;
  }
  const auto dir = std::filesystem::path(account_dir_) / "files";
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  if (ec) {
    error = "无法创建文件目录";
    return false;
  }
  const auto file = dir / (std::to_string(NowMs()) + "_" + filename);
  std::ofstream out(file, std::ios::binary);
  if (!out) {
    error = "无法写入文件";
    return false;
  }
  out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  if (!out) {
    error = "写入文件失败";
    return false;
  }
  path = file.string();
  return true;
}

bool ChatCore::ReadFileBytes(const std::string &path, std::string &bytes,
                             std::string &error) const {
  std::error_code ec;
  const auto size = std::filesystem::file_size(path, ec);
  if (ec) {
    error = "无法读取文件";
    return false;
  }
  if (size == 0) {
    error = "文件为空";
    return false;
  }
  if (size > 60ull * 1024 * 1024) {
    error = "文件过大";
    return false;
  }
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    error = "无法打开文件";
    return false;
  }
  bytes.resize(static_cast<std::size_t>(size));
  in.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  if (!in) {
    error = "读取文件失败";
    return false;
  }
  return true;
}

int ChatCore::GetMessages(const char *peer_id, ChatMessage *items, int capacity,
                          int *total) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_ || !AccountDb::GetInstance().IsOpen()) {
    return Fail("请先登录");
  }
  if (!IsClientId(peer_id) && !IsGroupId(peer_id)) {
    return Fail("好友id必须是6到12位数字");
  }
  if (total == nullptr || capacity < 0 || (capacity > 0 && items == nullptr)) {
    return Fail("参数无效");
  }
  std::string error;
  if (IsGroupId(peer_id)) {
    ChatGroup group{};
    if (!LoadGroup(peer_id, &group, error)) {
      return Fail(error.empty() ? "群组不存在" : error);
    }
  }
  if (!AccountDb::GetInstance().ListMessages(peer_id, items, capacity, total,
                                             error)) {
    return Fail(error.empty() ? "读取历史消息失败" : error);
  }
  ClearError();
  return 0;
}

int ChatCore::CreateGroup(const char *member_ids) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_ || !AccountDb::GetInstance().IsOpen()) {
    return Fail("请先登录");
  }
  if (member_ids == nullptr || member_ids[0] == '\0') {
    return Fail("至少勾选2个人");
  }
  std::vector<std::string> selected;
  std::string current;
  for (const char *p = member_ids;; ++p) {
    if (*p == ',' || *p == '\0') {
      if (!current.empty()) {
        if (!IsClientId(current.c_str())) {
          return Fail("好友id必须是6到12位数字");
        }
        if (current == client_id_) {
          return Fail("不能选择自己");
        }
        bool exists = false;
        for (const auto &id : selected) {
          if (id == current) {
            exists = true;
            break;
          }
        }
        if (!exists) {
          selected.push_back(current);
        }
        current.clear();
      }
      if (*p == '\0') {
        break;
      }
    } else {
      current.push_back(*p);
    }
  }
  if (selected.size() < 2) {
    return Fail("至少勾选2个人");
  }
  int friend_total = 0;
  std::string error;
  if (!AccountDb::GetInstance().ListFriends(nullptr, 0, &friend_total, error)) {
    return Fail(error.empty() ? "读取好友失败" : error);
  }
  std::vector<ChatFriend> friends(
      friend_total > 0 ? static_cast<std::size_t>(friend_total) : 0);
  if (friend_total > 0 &&
      !AccountDb::GetInstance().ListFriends(friends.data(), friend_total,
                                            &friend_total, error)) {
    return Fail(error.empty() ? "读取好友失败" : error);
  }
  std::string members = client_id_;
  std::string title;
  for (const auto &id : selected) {
    bool found = false;
    std::string name = id;
    for (int i = 0; i < friend_total; ++i) {
      if (id == friends[static_cast<std::size_t>(i)].friend_id) {
        found = true;
        if (friends[static_cast<std::size_t>(i)].display_name[0] != '\0') {
          name = friends[static_cast<std::size_t>(i)].display_name;
        }
        break;
      }
    }
    if (!found) {
      return Fail("只能选择好友");
    }
    members.append(",");
    members.append(id);
    if (!title.empty()) {
      title.append("、");
    }
    title.append(name);
  }
  if (members.size() >= sizeof(ChatGroup::members)) {
    return Fail("群成员过多");
  }
  if (title.size() > 127) {
    title.resize(127);
    while (!title.empty()) {
      const auto byte = static_cast<unsigned char>(title.back());
      if ((byte & 0xc0) == 0x80) {
        title.pop_back();
        continue;
      }
      if ((byte & 0x80) != 0) {
        title.pop_back();
      }
      break;
    }
  }
  const auto now_ms = NowMs();
  const std::string group_id = client_id_ + "_" + std::to_string(now_ms);
  if (group_id.size() >= sizeof(ChatGroup::group_id)) {
    return Fail("群组标识过长");
  }
  if (!AccountDb::GetInstance().AddGroup(group_id, title, members, error)) {
    return Fail(error.empty() ? "创建群组失败" : error);
  }
  ClearError();
  LOG_INFO("{} create group {}", client_id_, group_id);
  return 0;
}

int ChatCore::GetGroups(ChatGroup *items, int capacity, int *total) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_) {
    return Fail("请先登录");
  }
  if (total == nullptr || capacity < 0 || (capacity > 0 && items == nullptr)) {
    return Fail("参数无效");
  }
  std::string error;
  if (!AccountDb::GetInstance().ListGroups(items, capacity, total, error)) {
    return Fail(error.empty() ? "读取群组失败" : error);
  }
  ClearError();
  return 0;
}

int ChatCore::SetGroupTitle(const char *group_id, const char *title) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_ || !AccountDb::GetInstance().IsOpen()) {
    return Fail("请先登录");
  }
  if (!IsGroupId(group_id)) {
    return Fail("群组标识无效");
  }
  if (!IsOwnGroup(group_id)) {
    return Fail("只有创建者可以设置群名称");
  }
  if (title == nullptr || title[0] == '\0') {
    return Fail("群名称不能为空");
  }
  if (std::strlen(title) > 127) {
    return Fail("群名称过长");
  }
  if (std::strchr(title, '\n') != nullptr) {
    return Fail("群名称无效");
  }
  ChatGroup group{};
  std::string error;
  if (!LoadGroup(group_id, &group, error)) {
    return Fail(error.empty() ? "群组不存在" : error);
  }
  if (!AccountDb::GetInstance().SetGroupTitle(group_id, title, error)) {
    return Fail(error.empty() ? "保存群名称失败" : error);
  }
  ClearError();
  LOG_INFO("{} set group title {}", client_id_, group_id);
  return 0;
}

int ChatCore::DeleteGroup(const char *group_id) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_ || !AccountDb::GetInstance().IsOpen()) {
    return Fail("请先登录");
  }
  if (!IsGroupId(group_id)) {
    return Fail("群组标识无效");
  }
  if (!IsOwnGroup(group_id)) {
    return Fail("只有创建者可以删除群组");
  }
  ChatGroup group{};
  std::string error;
  if (!LoadGroup(group_id, &group, error)) {
    return Fail(error.empty() ? "群组不存在" : error);
  }
  if (!AccountDb::GetInstance().DeleteGroup(group_id, error)) {
    return Fail(error.empty() ? "删除群组失败" : error);
  }
  ClearError();
  LOG_INFO("{} delete group {}", client_id_, group_id);
  return 0;
}

bool ChatCore::LoadGroup(const std::string &group_id, ChatGroup *group,
                         std::string &error) {
  bool found = false;
  if (!AccountDb::GetInstance().GetGroup(group_id, group, &found, error)) {
    return false;
  }
  if (!found) {
    error = "群组不存在";
    return false;
  }
  if (!HasMember(group->members, client_id_)) {
    error = "群组不存在";
    return false;
  }
  return true;
}

bool ChatCore::IsOwnGroup(const std::string &group_id) const {
  return group_id.rfind(client_id_ + "_", 0) == 0;
}

bool ChatCore::SendPayload(const std::string &peer_id, const std::string &payload,
                           std::string &error) {
  if (ClientCoreSend(peer_id.c_str(),
                     reinterpret_cast<const std::uint8_t *>(payload.data()),
                     static_cast<std::uint32_t>(payload.size())) != 0) {
    char buffer[512];
    if (ClientCoreLastError(buffer, static_cast<int>(sizeof(buffer))) == 0 &&
        buffer[0] != '\0') {
      error = buffer;
    } else {
      error = "发送失败";
    }
    return false;
  }
  return true;
}

int ChatCore::SendToGroup(const ChatGroup &group, const std::string &stored_body,
                          const std::string &wire_body) {
  const std::string payload = client_id_ + "\nHP2PGROUP\n" +
                              std::string(group.group_id) + "\n" + wire_body;
  bool sent = false;
  std::string last_error;
  for (const auto &member : SplitMembers(group.members)) {
    if (member == client_id_ || !IsClientId(member.c_str())) {
      continue;
    }
    std::string error;
    if (SendPayload(member, payload, error)) {
      sent = true;
    } else {
      last_error = error;
      LOG_ERROR("send group message to {} failed: {}", member, error);
    }
  }
  if (!sent) {
    return Fail(last_error.empty() ? "发送失败" : last_error);
  }
  std::string error;
  if (!AccountDb::GetInstance().AddMessage(group.group_id, client_id_,
                                           stored_body, NowMs(), error)) {
    return Fail(error.empty() ? "保存消息失败" : error);
  }
  ClearError();
  return 0;
}

int ChatCore::LastError(char *buffer, int capacity) {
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
