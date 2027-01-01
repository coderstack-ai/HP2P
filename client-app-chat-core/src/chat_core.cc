#include "src/chat_core.h"

#include "client-core-export.h"
#include "db/account.h"
#include "db/base.h"
#include "logger.h"

#include "json.hpp"

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

#ifdef _WIN32
void ModuleAnchor() {}
#endif

std::int64_t NowMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }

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

std::string BytesFileName(const std::string &bytes) {
  const auto *data = reinterpret_cast<const unsigned char *>(bytes.data());
  const std::size_t size = bytes.size();
  if (size >= 8 && data[0] == 0x89 && data[1] == 0x50 && data[2] == 0x4E && data[3] == 0x47) {
    return "file.png";
  }
  if (size >= 3 && data[0] == 0xFF && data[1] == 0xD8 && data[2] == 0xFF) {
    return "file.jpg";
  }
  if (size >= 6 && data[0] == 'G' && data[1] == 'I' && data[2] == 'F' && data[3] == '8') {
    return "file.gif";
  }
  if (size >= 2 && data[0] == 'B' && data[1] == 'M') {
    return "file.bmp";
  }
  if (size >= 12 && data[0] == 'R' && data[1] == 'I' && data[2] == 'F' && data[3] == 'F' && data[8] == 'W' && data[9] == 'E' && data[10] == 'B' && data[11] == 'P') {
    return "file.webp";
  }
  if (size >= 8 && data[4] == 'f' && data[5] == 't' && data[6] == 'y' && data[7] == 'p') {
    return "file.mp4";
  }
  if (size >= 4 && data[0] == 0x1A && data[1] == 0x45 && data[2] == 0xDF && data[3] == 0xA3) {
    return "file.webm";
  }
  if (size >= 12 && data[0] == 'R' && data[1] == 'I' && data[2] == 'F' && data[3] == 'F' && data[8] == 'A' && data[9] == 'V' && data[10] == 'I' && data[11] == ' ') {
    return "file.avi";
  }
  return "file.bin";
}

void CopyField(char *dest, std::size_t capacity, const std::string &src) {
  const std::size_t copy = src.size() < capacity - 1 ? src.size() : capacity - 1;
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

void ChatCore::BusinessCallback(const std::uint8_t *data, std::uint32_t size, void *) { GetInstance().OnBusiness(data, size); }

void ChatCore::MediaCallback(const char *account_id, const char *kind, const char *name, const std::uint8_t *data, std::uint32_t size, void *) {
  GetInstance().OnMedia(account_id, kind, name, data, size);
}

void ChatCore::MediaProgressCallback(const char *account_id, const char *kind, const char *name, std::uint32_t received, std::uint32_t total, void *) {
  GetInstance().OnMediaProgress(account_id, kind, name, received, total);
}

void ChatCore::MediaSendProgressCallback(const char *account_id, const char *kind, const char *name, std::uint32_t sent, std::uint32_t total, void *) {
  GetInstance().OnMediaSendProgress(account_id, kind, name, sent, total);
}

std::string ChatCore::MediaKey(const std::string &sender, const std::string &kind, const std::string &name) const { return sender + "\n" + kind + "\n" + name; }

std::string ChatCore::MediaBody(const std::string &kind, const std::string &name, const std::string &path, int progress, bool receiving, bool sending) const {
  nlohmann::json media;
  media["kind"] = kind;
  media["name"] = name;
  media["progress"] = progress;
  if (receiving) {
    media["receiving"] = true;
  } else if (!path.empty()) {
    media["path"] = path;
  }
  if (sending) {
    media["sending"] = true;
  }
  return media.dump();
}

void ChatCore::OnBusiness(const std::uint8_t *data, std::uint32_t size) {
  if (size > 0 && data == nullptr) {
    return;
  }
  const std::string payload(size == 0 ? std::string() : std::string(reinterpret_cast<const char *>(data), size));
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
  if (HandleCallSignal(sender, body)) {
    return;
  }
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_ || !AccountDb::GetInstance().IsOpen() || sender == client_id_) {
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
    if (!AccountDb::GetInstance().GetGroup(group_id, &group, &found, error) || !found || !HasMember(group.members, client_id_) || !HasMember(group.members, sender)) {
      return;
    }
    obj = group_id;
  } else {
    std::string block_stranger;
    if (AccountDb::GetInstance().GetSetting("block_stranger_message", block_stranger, error) && block_stranger == "1") {
      bool is_friend = false;
      if (!AccountDb::GetInstance().HasFriend(sender, &is_friend, error) || !is_friend) {
        return;
      }
    }
  }
  std::string stored = content;
  if (content.rfind("HP2PCALL", 0) == 0) {
    HandleCallSignal(sender, content);
    return;
  }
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
    const std::string kind = content.substr(sizeof(kFilePrefix) - 1, kind_end - (sizeof(kFilePrefix) - 1));
    const std::string filename = SafeFileName(content.substr(kind_end + 1, name_end - kind_end - 1));
    const std::string bytes = content.substr(name_end + 1);
    if ((kind != "image" && kind != "video" && kind != "audio" && kind != "file") || filename.empty() || bytes.empty()) {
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
  if (!AccountDb::GetInstance().AddReceivedMessage(obj, sender, stored, error)) {
    LOG_ERROR("save message failed: {}", error);
  }
}

bool ChatCore::HandleCallSignal(const std::string &sender, const std::string &body) {
  constexpr char kCallPrefix[] = "HP2PCALL\n";
  if (body.rfind(kCallPrefix, 0) != 0) {
    return false;
  }
  ChatCoreCallFn fn = nullptr;
  void *user = nullptr;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (!logged_in_ || sender == client_id_ || !IsClientId(sender.c_str())) {
      return true;
    }
    std::string error;
    std::string block_stranger;
    if (AccountDb::GetInstance().GetSetting("block_stranger_message", block_stranger, error) && block_stranger == "1") {
      bool is_friend = false;
      if (!AccountDb::GetInstance().HasFriend(sender, &is_friend, error) || !is_friend) {
        return true;
      }
    }
    fn = call_fn_;
    user = call_user_;
  }
  const std::string rest = body.substr(sizeof(kCallPrefix) - 1);
  const auto action_end = rest.find('\n');
  if (action_end == std::string::npos) {
    return true;
  }
  const std::string action = rest.substr(0, action_end);
  const auto id_end = rest.find('\n', action_end + 1);
  const std::string call_id = id_end == std::string::npos ? rest.substr(action_end + 1) : rest.substr(action_end + 1, id_end - action_end - 1);
  const std::string media = id_end == std::string::npos ? std::string() : rest.substr(id_end + 1);
  if (action != "invite" && action != "accept" && action != "reject" && action != "hangup" && action != "busy") {
    return true;
  }
  if (call_id.empty() || (media != "audio" && media != "video")) {
    return true;
  }
  LOG_INFO("call {} {} {} {}", sender, action, call_id, media);
  if (fn != nullptr) {
    fn(sender.c_str(), action.c_str(), call_id.c_str(), media.c_str(), user);
  }
  return true;
}

void ChatCore::OnStream(const char *account_id, int kind, const std::uint8_t *data, std::uint32_t size) {
  ChatCoreStreamFn fn = nullptr;
  void *user = nullptr;
  {
    std::lock_guard<std::mutex> lock(mu_);
    fn = stream_fn_;
    user = stream_user_;
  }
  if (fn != nullptr) {
    fn(account_id, kind, data, size, user);
  }
}

void ChatCore::StreamCallback(const char *account_id, int kind, const std::uint8_t *data, std::uint32_t size, void *) { GetInstance().OnStream(account_id, kind, data, size); }

void ChatCore::OnMediaProgress(const char *account_id, const char *kind, const char *name, std::uint32_t received, std::uint32_t total) {
  if (account_id == nullptr || kind == nullptr || name == nullptr || total == 0) {
    return;
  }
  const std::string sender = account_id;
  const std::string media_kind = kind;
  const std::string filename = SafeFileName(name);
  if (!IsClientId(sender.c_str()) || filename.empty()) {
    return;
  }
  if (media_kind != "image" && media_kind != "video" && media_kind != "audio" && media_kind != "file") {
    return;
  }
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_ || !AccountDb::GetInstance().IsOpen() || sender == client_id_) {
    return;
  }
  int percent = static_cast<int>((static_cast<std::uint64_t>(received) * 100) / total);
  if (percent > 100) {
    percent = 100;
  }
  const std::string key = MediaKey(sender, media_kind, filename);
  const std::int64_t now = NowMs();
  auto found = incoming_media_.find(key);
  if (found != incoming_media_.end()) {
    if (percent == found->second.last_percent) {
      return;
    }
    if (percent < 100 && now - found->second.last_update_ms < 1000) {
      return;
    }
  }
  std::string block_stranger;
  std::string error;
  if (AccountDb::GetInstance().GetSetting("block_stranger_message", block_stranger, error) && block_stranger == "1") {
    bool is_friend = false;
    if (!AccountDb::GetInstance().HasFriend(sender, &is_friend, error) || !is_friend) {
      return;
    }
  }
  if (found == incoming_media_.end()) {
    std::int64_t message_id = 0;
    const std::string body = MediaBody(media_kind, filename, "", percent, true);
    if (!AccountDb::GetInstance().AddReceivedMessage(sender, sender, body, error, &message_id)) {
      LOG_ERROR("save receiving message failed: {}", error);
      return;
    }
    incoming_media_[key] = IncomingMedia{message_id, now, percent};
    return;
  }
  const std::string body = MediaBody(media_kind, filename, "", percent, true);
  if (!AccountDb::GetInstance().UpdateMessageBody(found->second.message_id, body, error)) {
    LOG_ERROR("update receiving message failed: {}", error);
    return;
  }
  found->second.last_update_ms = now;
  found->second.last_percent = percent;
}

void ChatCore::OnMediaSendProgress(const char *account_id, const char *kind, const char *name, std::uint32_t sent, std::uint32_t total) {
  if (account_id == nullptr || kind == nullptr || name == nullptr || total == 0) {
    return;
  }
  const std::string peer = account_id;
  const std::string media_kind = kind;
  const std::string filename = SafeFileName(name);
  if (!IsClientId(peer.c_str()) || filename.empty()) {
    return;
  }
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_ || !AccountDb::GetInstance().IsOpen()) {
    return;
  }
  int percent = static_cast<int>((static_cast<std::uint64_t>(sent) * 100) / total);
  if (percent > 100) {
    percent = 100;
  }
  IncomingMedia *found = nullptr;
  const std::string key = MediaKey(peer, media_kind, filename);
  auto exact = outgoing_media_.find(key);
  if (exact != outgoing_media_.end()) {
    found = &exact->second;
  } else {
    const std::string suffix = std::string("\n") + media_kind + "\n" + filename;
    for (auto &item : outgoing_media_) {
      if (item.first.size() >= suffix.size() &&
          item.first.compare(item.first.size() - suffix.size(), suffix.size(),
                             suffix) == 0) {
        found = &item.second;
        break;
      }
    }
    if (found == nullptr && outgoing_media_.size() == 1) {
      found = &outgoing_media_.begin()->second;
    }
  }
  if (found == nullptr) {
    LOG_ERROR("send media progress ignored peer={} kind={} name={} sent={} total={}",
              peer, media_kind, filename, sent, total);
    return;
  }
  if (percent != found->last_percent) {
    LOG_INFO("send media progress {} {} {}% sent={} total={}", peer, filename,
             percent, sent, total);
  }
  if (percent == found->last_percent) {
    return;
  }
  const std::int64_t now = NowMs();
  if (percent < 100 && now - found->last_update_ms < 150) {
    return;
  }
  found->last_update_ms = now;
  found->last_percent = percent;
  if (!UpdateMediaMessage(found->message_id, media_kind, filename, found->path, percent, true)) {
    return;
  }
}

void ChatCore::OnMedia(const char *account_id, const char *kind, const char *name, const std::uint8_t *data, std::uint32_t size) {
  if (account_id == nullptr || kind == nullptr || name == nullptr || (size > 0 && data == nullptr)) {
    return;
  }
  const std::string sender = account_id;
  const std::string media_kind = kind;
  const std::string filename = SafeFileName(name);
  if (!IsClientId(sender.c_str()) || filename.empty() || size == 0) {
    return;
  }
  if (media_kind != "image" && media_kind != "video" && media_kind != "audio" && media_kind != "file") {
    return;
  }
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_ || !AccountDb::GetInstance().IsOpen() || sender == client_id_) {
    return;
  }
  std::string block_stranger;
  std::string error;
  if (AccountDb::GetInstance().GetSetting("block_stranger_message", block_stranger, error) && block_stranger == "1") {
    bool is_friend = false;
    if (!AccountDb::GetInstance().HasFriend(sender, &is_friend, error) || !is_friend) {
      return;
    }
  }
  const std::string bytes(reinterpret_cast<const char *>(data), size);
  std::string path;
  if (!SaveMediaFile(filename, bytes, path, error)) {
    LOG_ERROR("save media failed: {}", error);
    return;
  }
  const std::string body = MediaBody(media_kind, filename, path, 100, false);
  const std::string key = MediaKey(sender, media_kind, filename);
  auto found = incoming_media_.find(key);
  if (found != incoming_media_.end()) {
    if (!AccountDb::GetInstance().UpdateMessageBody(found->second.message_id, body, error)) {
      LOG_ERROR("save message failed: {}", error);
    }
    incoming_media_.erase(found);
    return;
  }
  if (!AccountDb::GetInstance().AddReceivedMessage(sender, sender, body, error)) {
    LOG_ERROR("save message failed: {}", error);
  }
}

std::string ChatCore::ResolveDataDir() const {
  if (!data_dir_override_.empty()) {
    return data_dir_override_;
  }
#ifdef _WIN32
  HMODULE module = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&ModuleAnchor), &module) ||
      module == nullptr) {
    return {};
  }
  std::wstring module_path(MAX_PATH, L'\0');
  for (;;) {
    const DWORD length = GetModuleFileNameW(module, module_path.data(), static_cast<DWORD>(module_path.size()));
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
#elif defined(__linux__) && !defined(__ANDROID__)
  const char *xdg_data_home = std::getenv("XDG_DATA_HOME");
  std::filesystem::path base;
  if (xdg_data_home != nullptr && xdg_data_home[0] != '\0') {
    base = xdg_data_home;
  } else {
    const char *home = std::getenv("HOME");
    if (home == nullptr || home[0] == '\0') {
      return {};
    }
    base = std::filesystem::path(home) / ".local" / "share";
  }
  return (base / "HP2P" / "HP2PChat").string();
#else
  std::error_code ec;
  const auto exe = std::filesystem::read_symlink("/proc/self/exe", ec);
  if (ec) {
    return {};
  }
  return (exe.parent_path() / "data").string();
#endif
}

int ChatCore::SetDataDir(const char *path) {
  std::lock_guard<std::mutex> lock(mu_);
  data_dir_override_ = path == nullptr ? std::string() : std::string(path);
  ClearError();
  return 0;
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
  const std::time_t now_time = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
  std::tm local_tm{};
#ifdef _WIN32
  localtime_s(&local_tm, &now_time);
#else
  localtime_r(&now_time, &local_tm);
#endif
  char stamp[32] = {};
  std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &local_tm);
  const auto log_path = (std::filesystem::path(db_dir_) / (std::string("chat-core-") + stamp + ".log")).string();
  if (!logger_is_init.load()) {
    LoggerInit(log_path);
  }
  if (ClientCoreInit() != 0) {
    char buffer[512];
    if (ClientCoreLastError(buffer, static_cast<int>(sizeof(buffer))) == 0 && buffer[0] != '\0') {
      return Fail(buffer);
    }
    return Fail("初始化客户端失败");
  }
  ClearError();
  return 0;
}

int ChatCore::Deinit() {
  JoinSendThreads();
  ClientCoreSetStreamHandler(nullptr, nullptr);
  ClientCoreSetMediaHandler(nullptr, nullptr);
  ClientCoreSetMediaProgressHandler(nullptr, nullptr);
  ClientCoreSetMediaSendProgressHandler(nullptr, nullptr);
  {
    std::lock_guard<std::mutex> lock(mu_);
    logged_in_ = false;
    incoming_media_.clear();
    outgoing_media_.clear();
    call_fn_ = nullptr;
    call_user_ = nullptr;
    stream_fn_ = nullptr;
    stream_user_ = nullptr;
  }
  int result = 0;
  std::string stop_error;
  if (ClientCoreDeinit() != 0) {
    char buffer[512];
    if (ClientCoreLastError(buffer, static_cast<int>(sizeof(buffer))) == 0 && buffer[0] != '\0') {
      stop_error = buffer;
    } else {
      stop_error = "停止客户端失败";
    }
    result = 1;
  }
  std::lock_guard<std::mutex> lock(mu_);
  AccountDb::GetInstance().Close();
  BaseDb::GetInstance().Close();
  client_id_.clear();
  display_name_.clear();
  account_dir_.clear();
  db_dir_.clear();
  incoming_media_.clear();
  if (result == 0) {
    ClearError();
  } else {
    Fail(stop_error);
  }
  return result;
}

void ChatCore::Shutdown() { Deinit(); }

int ChatCore::GetDataDir(char *buffer, int capacity) {
  std::lock_guard<std::mutex> lock(mu_);
  if (buffer == nullptr || capacity <= 0) {
    return Fail("日志目录缓冲区无效");
  }
  if (db_dir_.empty()) {
    buffer[0] = '\0';
    return Fail("日志目录不可用");
  }
  const std::size_t length = db_dir_.size();
  const std::size_t copy = length < static_cast<std::size_t>(capacity - 1) ? length : static_cast<std::size_t>(capacity - 1);
  if (copy > 0) {
    std::memcpy(buffer, db_dir_.data(), copy);
  }
  buffer[copy] = '\0';
  ClearError();
  return 0;
}

int ChatCore::FlushLogs() {
  if (logger_is_init.load() && global_log) {
    global_log->flush();
  }
  return 0;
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

int ChatCore::Login(const char *connect_host, const char *server_name, const char *client_id, const char *display_name) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!BaseDb::GetInstance().IsOpen()) {
    return Fail("数据库未打开");
  }
  if (logged_in_) {
    return Fail("已经登录");
  }
  if (connect_host == nullptr || connect_host[0] == '\0' || server_name == nullptr || server_name[0] == '\0') {
    return Fail("服务器地址为空");
  }
  if (!IsClientId(client_id)) {
    return Fail("客户端id必须是6到12位数字");
  }
  std::string error;
  const char *name = display_name != nullptr && display_name[0] != '\0' ? display_name : client_id;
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
  if (!AccountDb::GetInstance().Open(account_dir_, client_id, error)) {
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
  if (ClientCoreCreate(connect_host, server_name, client_id, name, "app-chat", BusinessCallback) != 0) {
    AccountDb::GetInstance().Close();
    account_dir_.clear();
    char buffer[512];
    if (ClientCoreLastError(buffer, static_cast<int>(sizeof(buffer))) == 0 && buffer[0] != '\0') {
      return Fail(buffer);
    }
    return Fail("登录失败");
  }
  ClientCoreSetMediaHandler(MediaCallback, nullptr);
  ClientCoreSetMediaProgressHandler(MediaProgressCallback, nullptr);
  ClientCoreSetMediaSendProgressHandler(MediaSendProgressCallback, nullptr);
  ClientCoreSetStreamHandler(StreamCallback, nullptr);
  if (!BaseDb::GetInstance().SaveAccount(client_id, connect_host, server_name, NowMs(), error)) {
    AccountDb::GetInstance().Close();
    account_dir_.clear();
    return Fail(error.empty() ? "保存账号失败" : error);
  }
  if (!AccountDb::GetInstance().FailSendingMessages(error)) {
    AccountDb::GetInstance().Close();
    account_dir_.clear();
    return Fail(error.empty() ? "更新消息状态失败" : error);
  }
  client_id_ = client_id;
  display_name_ = name;
  logged_in_ = true;
  std::string lan_adapter;
  if (AccountDb::GetInstance().GetSetting("lan_adapter", lan_adapter, error) && !lan_adapter.empty()) {
    ClientCoreSetLanAdapter(lan_adapter.c_str());
  }
  ClearError();
  LOG_INFO("{} login", client_id_);
  return 0;
}

int ChatCore::GetAccountName(char *buffer, int capacity) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_) {
    return Fail("请先登录");
  }
  if (buffer == nullptr || capacity <= 0) {
    return Fail("参数无效");
  }
  const std::string name = display_name_.empty() ? client_id_ : display_name_;
  const std::size_t copy = name.size() < static_cast<std::size_t>(capacity - 1) ? name.size() : static_cast<std::size_t>(capacity - 1);
  if (copy > 0) {
    std::memcpy(buffer, name.data(), copy);
  }
  buffer[copy] = '\0';
  ClearError();
  return 0;
}

int ChatCore::SetAccountName(const char *account_name) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_) {
    LOG_ERROR("get messages failed: not logged in");
    return Fail("请先登录");
  }
  if (account_name == nullptr || account_name[0] == '\0') {
    LOG_ERROR("get messages failed: account name is empty");
    return Fail("名称不能为空");
  }
  if (std::strlen(account_name) > 127) {
    LOG_ERROR("get messages failed: account name is too long");
    return Fail("名称过长");
  }
  std::string error;
  if (!AccountDb::GetInstance().SetSetting("name", account_name, error)) {
    LOG_ERROR("get messages failed: set setting failed: {}", error);
    return Fail(error.empty() ? "保存名称失败" : error);
  }
  display_name_ = account_name;
  ClearError();
  return 0;
}

int ChatCore::GetAccountSetting(const char *key, char *buffer, int capacity) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_) {
    LOG_ERROR("get messages failed: not logged in");
    return Fail("请先登录");
  }
  if (key == nullptr || key[0] == '\0' || buffer == nullptr || capacity <= 0) {
    LOG_ERROR("get messages failed: invalid parameters");
    return Fail("参数无效");
  }
  std::string value;
  std::string error;
  if (!AccountDb::GetInstance().GetSetting(key, value, error)) {
    LOG_ERROR("get messages failed: get setting failed: {}", error);
    return Fail(error.empty() ? "读取设置失败" : error);
  }
  if (value.size() >= static_cast<std::size_t>(capacity)) {
    LOG_ERROR("get messages failed: setting value is too long");
    return Fail("设置值过长");
  }
  if (!value.empty()) {
    std::memcpy(buffer, value.data(), value.size());
  }
  buffer[value.size()] = '\0';
  ClearError();
  return 0;
}

int ChatCore::SetAccountSetting(const char *key, const char *value) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_) {
    LOG_ERROR("get messages failed: not logged in");
    return Fail("请先登录");
  }
  if (key == nullptr || key[0] == '\0' || value == nullptr) {
    LOG_ERROR("get messages failed: invalid parameters");
    return Fail("参数无效");
  }
  std::string error;
  if (!AccountDb::GetInstance().SetSetting(key, value, error)) {
    LOG_ERROR("get messages failed: set setting failed: {}", error);
    return Fail(error.empty() ? "保存设置失败" : error);
  }
  ClearError();
  return 0;
}

int ChatCore::AddFriend(const char *friend_id, const char *display_name) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_) {
    LOG_ERROR("get messages failed: not logged in");
    return Fail("请先登录");
  }
  if (!IsClientId(friend_id)) {
    LOG_ERROR("get messages failed: invalid friend id");
    return Fail("好友id必须是6到12位数字");
  }
  if (client_id_ == friend_id) {
    LOG_ERROR("get messages failed: cannot add yourself");
    return Fail("不能添加自己");
  }
  if (display_name == nullptr || display_name[0] == '\0') {
    LOG_ERROR("get messages failed: display name is empty");
    return Fail("备注名称不能为空");
  }
  if (std::strlen(display_name) > 127) {
    LOG_ERROR("get messages failed: display name is too long");
    return Fail("备注名称过长");
  }
  std::string error;
  if (!AccountDb::GetInstance().AddFriend(friend_id, display_name, error)) {
    LOG_ERROR("get messages failed: add friend failed: {}", error);
    return Fail(error.empty() ? "添加好友失败" : error);
  }
  ClearError();
  LOG_INFO("{} add friend {}", client_id_, friend_id);
  return 0;
}

int ChatCore::DeleteFriend(const char *friend_id) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_) {
    LOG_ERROR("get messages failed: not logged in");
    return Fail("请先登录");
  }
  if (!IsClientId(friend_id)) {
    LOG_ERROR("get messages failed: invalid friend id");
    return Fail("好友id必须是6到12位数字");
  }
  std::string error;
  if (!AccountDb::GetInstance().DeleteFriend(friend_id, error)) {
    LOG_ERROR("get messages failed: delete friend failed: {}", error);
    return Fail(error.empty() ? "删除好友失败" : error);
  }
  ClearError();
  LOG_INFO("{} delete friend {}", client_id_, friend_id);
  return 0;
}

int ChatCore::GetFriends(ChatFriend *items, int capacity, int *total) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_) {
    LOG_ERROR("get messages failed: not logged in");
    return Fail("请先登录");
  }
  if (total == nullptr || capacity < 0 || (capacity > 0 && items == nullptr)) {
    LOG_ERROR("get messages failed: invalid parameters");
    return Fail("参数无效");
  }
  std::string error;
  if (!AccountDb::GetInstance().ListFriends(items, capacity, total, error)) {
    LOG_ERROR("get messages failed: list friends failed: {}", error);
    return Fail(error.empty() ? "读取好友失败" : error);
  }
  ClearError();
  return 0;
}

int ChatCore::GetLanUsers(ChatLanUser *items, int capacity, int *total) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_) {
    LOG_ERROR("get messages failed: not logged in");
    return Fail("请先登录");
  }
  if (total == nullptr || capacity < 0 || (capacity > 0 && items == nullptr)) {
    LOG_ERROR("get messages failed: invalid parameters");
    return Fail("参数无效");
  }
  int lan_total = 0;
  if (ClientCoreGetLanUsers(nullptr, 0, &lan_total) != 0) {
    LOG_ERROR("get messages failed: get lan users failed");
    return Fail("读取局域网用户失败");
  }
  std::vector<ClientLanUser> users(lan_total > 0 ? static_cast<std::size_t>(lan_total) : 0);
  if (lan_total > 0 && ClientCoreGetLanUsers(users.data(), lan_total, &lan_total) != 0) {
    return Fail("读取局域网用户失败");
  }
  int count = 0;
  for (const auto &user : users) {
    if (count >= lan_total) {
      break;
    }
    if (items != nullptr && count < capacity) {
      std::memset(&items[count], 0, sizeof(items[count]));
      CopyField(items[count].client_id, sizeof(items[count].client_id), std::string(user.client_id));
      CopyField(items[count].display_name, sizeof(items[count].display_name), std::string(user.display_name));
      CopyField(items[count].lan_ipv4, sizeof(items[count].lan_ipv4), std::string(user.lan_ipv4));
      items[count].lan_port = user.lan_port;
    }
    ++count;
  }
  *total = count;
  ClearError();
  return 0;
}

int ChatCore::GetLanAdapters(ChatLanAdapter *items, int capacity, int *total) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_) {
    return Fail("请先登录");
  }
  if (total == nullptr || capacity < 0 || (capacity > 0 && items == nullptr)) {
    return Fail("参数无效");
  }
  int adapter_total = 0;
  if (ClientCoreGetLanAdapters(nullptr, 0, &adapter_total) != 0) {
    return Fail("读取网卡失败");
  }
  std::vector<ClientLanAdapter> adapters(adapter_total > 0 ? static_cast<std::size_t>(adapter_total) : 0);
  if (adapter_total > 0 && ClientCoreGetLanAdapters(adapters.data(), adapter_total, &adapter_total) != 0) {
    return Fail("读取网卡失败");
  }
  int count = 0;
  for (const auto &adapter : adapters) {
    if (count >= adapter_total) {
      break;
    }
    if (items != nullptr && count < capacity) {
      std::memset(&items[count], 0, sizeof(items[count]));
      CopyField(items[count].name, sizeof(items[count].name), std::string(adapter.name));
      CopyField(items[count].ipv4, sizeof(items[count].ipv4), std::string(adapter.ipv4));
    }
    ++count;
  }
  *total = count;
  ClearError();
  return 0;
}

int ChatCore::SetLanAdapter(const char *ipv4) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_) {
    return Fail("请先登录");
  }
  if (ipv4 == nullptr) {
    return Fail("参数无效");
  }
  std::string error;
  if (!AccountDb::GetInstance().SetSetting("lan_adapter", ipv4, error)) {
    return Fail(error.empty() ? "保存网卡失败" : error);
  }
  if (ClientCoreSetLanAdapter(ipv4) != 0) {
    char buffer[512];
    if (ClientCoreLastError(buffer, static_cast<int>(sizeof(buffer))) == 0 && buffer[0] != '\0') {
      return Fail(buffer);
    }
    return Fail("设置网卡失败");
  }
  ClearError();
  return 0;
}

int ChatCore::EnsureSession(const char *obj, char *session_id, int capacity) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_ || !AccountDb::GetInstance().IsOpen()) {
    LOG_ERROR("ensure session failed: not logged in");
    return Fail("请先登录");
  }
  if (!IsClientId(obj) && !IsGroupId(obj)) {
    LOG_ERROR("ensure session failed: invalid session object");
    return Fail("会话对象无效");
  }
  if (session_id == nullptr || capacity <= 0) {
    LOG_ERROR("ensure session failed: invalid parameters");
    return Fail("参数无效");
  }
  std::string error;
  std::string id;
  if (!AccountDb::GetInstance().EnsureSession(obj, id, error)) {
    LOG_ERROR("ensure session failed: ensure session failed: {}", error);
    return Fail(error.empty() ? "创建会话失败" : error);
  }
  CopyField(session_id, static_cast<std::size_t>(capacity), id);
  ClearError();
  return 0;
}

bool ChatCore::ResolveSession(const char *session_id, std::string &obj, std::string &error) {
  if (session_id == nullptr || session_id[0] == '\0') {
    error = "会话不存在";
    return false;
  }
  return AccountDb::GetInstance().GetSessionObj(session_id, obj, error);
}

int ChatCore::GetSessions(ChatConversation *items, int capacity, int *total) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_) {
    LOG_ERROR("get sessions failed: not logged in");
    return Fail("请先登录");
  }
  if (total == nullptr || capacity < 0 || (capacity > 0 && items == nullptr)) {
    LOG_ERROR("get sessions failed: invalid parameters");
    return Fail("参数无效");
  }
  std::string error;
  if (!AccountDb::GetInstance().ListConversations(items, capacity, total, error)) {
    LOG_ERROR("get sessions failed: list conversations failed: {}", error);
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
        std::string preview = MediaPreview(media["kind"].get<std::string>(), media["name"].get<std::string>());
        if (media.contains("progress") &&
            ((media.contains("receiving") && media["receiving"].get<bool>()) ||
             (media.contains("sending") && media["sending"].get<bool>()))) {
          preview += " " + std::to_string(media["progress"].get<int>()) + "%";
        }
        CopyField(items[i].last_message, sizeof(items[i].last_message), preview);
      } catch (const std::exception &) {
      }
    }
  }
  ClearError();
  return 0;
}

int ChatCore::SendChatMessage(const char *session_id, const char *body) {
  std::unique_lock<std::mutex> lock(mu_);
  if (!logged_in_ || !AccountDb::GetInstance().IsOpen()) {
    LOG_ERROR("send chat message failed: not logged in");
    return Fail("请先登录");
  }
  if (body == nullptr || body[0] == '\0') {
    LOG_ERROR("send chat message failed: body is empty");
    return Fail("消息为空");
  }
  if (std::strlen(body) > 1023) {
    LOG_ERROR("send chat message failed: body is too long");
    return Fail("消息过长");
  }
  std::string error;
  std::string obj;
  if (!ResolveSession(session_id, obj, error)) {
    LOG_ERROR("send chat message failed: resolve session failed: {}", error);
    return Fail(error.empty() ? "会话不存在" : error);
  }
  if (IsGroupId(obj.c_str())) {
    ChatGroup group{};
    if (!LoadGroup(obj, &group, error)) {
      LOG_ERROR("send chat message failed: load group failed: {}", error);
      return Fail(error.empty() ? "群组不存在" : error);
    }
    return SendToGroup(session_id, group, body, body, lock);
  }
  if (!IsClientId(obj.c_str())) {
    LOG_ERROR("send chat message failed: invalid session object");
    return Fail("会话对象无效");
  }
  std::int64_t message_id = 0;
  if (!AccountDb::GetInstance().AddMessage(session_id, body, &message_id, error)) {
    LOG_ERROR("send chat message failed: add message failed: {}", error);
    return Fail(error.empty() ? "保存消息失败" : error);
  }
  const std::string payload = client_id_ + "\n" + body;
  QueueSend(message_id, {obj}, payload);
  ClearError();
  return 0;
}

int ChatCore::SendChatFile(const char *session_id, const char *file_path) {
  std::unique_lock<std::mutex> lock(mu_);
  if (!logged_in_ || !AccountDb::GetInstance().IsOpen()) {
    LOG_ERROR("send chat message failed: not logged in");
    return Fail("请先登录");
  }
  if (session_id == nullptr || session_id[0] == '\0') {
    LOG_ERROR("send chat message failed: invalid session id");
    return Fail("会话不存在");
  }
  if (file_path == nullptr || file_path[0] == '\0') {
    LOG_ERROR("send chat message failed: file path is empty");
    return Fail("文件路径为空");
  }
  std::error_code ec;
  const auto file_size = std::filesystem::file_size(file_path, ec);
  if (ec) {
    LOG_ERROR("send chat message failed: read file failed: {}", file_path);
    return Fail("无法读取文件");
  }
  if (file_size == 0) {
    return Fail("文件为空");
  }
  const std::string filename = SafeFileName(std::filesystem::path(file_path).filename().string());
  const std::string kind = FileKind(filename);
  const std::uint64_t max_bytes = (kind == "video" || kind == "file") ? 1ull * 1024 * 1024 * 1024 : 60ull * 1024 * 1024;
  if (file_size > max_bytes) {
    LOG_ERROR("send chat message failed: file too large kind={} bytes={}", kind, file_size);
    return Fail("文件过大");
  }
  std::string error;
  std::string obj;
  if (!ResolveSession(session_id, obj, error)) {
    LOG_ERROR("send chat message failed: resolve session failed: {}", error);
    return Fail(error.empty() ? "会话不存在" : error);
  }
  ChatGroup group{};
  const bool is_group = IsGroupId(obj.c_str());
  if (is_group) {
    if (!LoadGroup(obj, &group, error)) {
      LOG_ERROR("send chat message failed: load group failed: {}", error);
      return Fail(error.empty() ? "群组不存在" : error);
    }
  } else if (!IsClientId(obj.c_str())) {
    LOG_ERROR("send chat message failed: invalid session object");
    return Fail("会话对象无效");
  }
  const std::string stored = MediaBody(kind, filename, file_path, 0, false, true);
  if (stored.size() >= sizeof(ChatMessage::body)) {
    LOG_ERROR("send chat message failed: stored size is too large");
    return Fail("文件信息过长");
  }
  std::int64_t message_id = 0;
  if (!AccountDb::GetInstance().AddMessage(session_id, stored, &message_id, error)) {
    LOG_ERROR("send chat message failed: add message failed: {}", error);
    return Fail(error.empty() ? "保存消息失败" : error);
  }
  QueueMediaSend(message_id, obj, filename, kind, file_path, "", "", is_group, group);
  ClearError();
  return 0;
}

int ChatCore::SendChatBytes(const char *session_id, const std::uint8_t *data, int size) {
  std::unique_lock<std::mutex> lock(mu_);
  if (!logged_in_ || !AccountDb::GetInstance().IsOpen()) {
    LOG_ERROR("send chat bytes failed: not logged in");
    return Fail("请先登录");
  }
  if (session_id == nullptr || session_id[0] == '\0') {
    LOG_ERROR("send chat bytes failed: invalid session id");
    return Fail("会话不存在");
  }
  if (data == nullptr || size <= 0) {
    LOG_ERROR("send chat bytes failed: data is empty");
    return Fail("文件内容为空");
  }
  const std::string bytes(reinterpret_cast<const char *>(data), static_cast<std::size_t>(size));
  int result = SendStoredMedia(session_id, BytesFileName(bytes), bytes, lock);
  if (result != 0) {
    LOG_ERROR("send chat bytes failed: send stored media failed");
    return Fail("发送文件失败");
  }
  return result;
}

int ChatCore::SendStoredMedia(const char *session_id, const std::string &filename, const std::string &bytes, std::unique_lock<std::mutex> &lock) {
  (void)lock;
  if (filename.empty()) {
    LOG_ERROR("send stored media failed: filename is empty");
    return Fail("文件名无效");
  }
  if (bytes.empty()) {
    LOG_ERROR("send stored media failed: bytes is empty");
    return Fail("文件内容为空");
  }
  const std::string kind = FileKind(filename);
  const std::uint64_t max_bytes = (kind == "video" || kind == "file") ? 1ull * 1024 * 1024 * 1024 : 60ull * 1024 * 1024;
  if (bytes.size() > max_bytes) {
    LOG_ERROR("send stored media failed: file too large kind={} bytes={}", kind, bytes.size());
    return Fail("文件过大");
  }
  std::string local_path;
  std::string error;
  if (!SaveMediaFile(filename, bytes, local_path, error)) {
    LOG_ERROR("send stored media failed: save file failed: {}", error);
    return Fail(error.empty() ? "保存文件失败" : error);
  }
  const std::string stored = MediaBody(kind, filename, local_path, 0, false, true);
  if (stored.size() >= sizeof(ChatMessage::body)) {
    LOG_ERROR("send stored media failed: stored size is too large");
    return Fail("文件信息过长");
  }
  std::string obj;
  if (!ResolveSession(session_id, obj, error)) {
    LOG_ERROR("send stored media failed: resolve session failed: {}", error);
    return Fail(error.empty() ? "会话不存在" : error);
  }
  ChatGroup group{};
  const bool is_group = IsGroupId(obj.c_str());
  if (is_group) {
    if (!LoadGroup(obj, &group, error)) {
      LOG_ERROR("send stored media failed: load group failed: {}", error);
      return Fail(error.empty() ? "群组不存在" : error);
    }
  } else if (!IsClientId(obj.c_str())) {
    LOG_ERROR("send stored media failed: invalid session object");
    return Fail("会话对象无效");
  }
  std::int64_t message_id = 0;
  if (!AccountDb::GetInstance().AddMessage(session_id, stored, &message_id, error)) {
    LOG_ERROR("send stored media failed: add message failed: {}", error);
    return Fail(error.empty() ? "保存消息失败" : error);
  }
  QueueMediaSend(message_id, obj, filename, kind, "", local_path, bytes, is_group, group);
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
  if (ext == "jpg" || ext == "jpeg" || ext == "png" || ext == "gif" || ext == "bmp" || ext == "webp") {
    return "image";
  }
  if (ext == "mp4" || ext == "wmv" || ext == "mov" || ext == "avi" || ext == "mkv" || ext == "webm") {
    return "video";
  }
  if (ext == "mp3" || ext == "wav" || ext == "aac" || ext == "flac" || ext == "ogg" || ext == "m4a" || ext == "wma") {
    return "audio";
  }
  return "file";
}

std::string ChatCore::SafeFileName(const std::string &filename) const {
  std::string name = std::filesystem::path(filename).filename().string();
  for (char &ch : name) {
    if (ch == '\\' || ch == '/' || ch == ':' || ch == '*' || ch == '?' || ch == '"' || ch == '<' || ch == '>' || ch == '|' || ch == '\n' || ch == '\r') {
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

std::string ChatCore::MediaPreview(const std::string &kind, const std::string &filename) const {
  if (kind == "image") {
    return "[图片] " + filename;
  }
  if (kind == "video") {
    return "[视频] " + filename;
  }
  if (kind == "audio") {
    return "[音频] " + filename;
  }
  return "[文件] " + filename;
}

bool ChatCore::SaveMediaFile(const std::string &filename, const std::string &bytes, std::string &path, std::string &error) const {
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

bool ChatCore::ReadFileBytes(const std::string &path, std::string &bytes, std::string &error) const {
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
  if (size > 1ull * 1024 * 1024 * 1024) {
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

int ChatCore::GetMessages(const char *session_id, ChatMessage *items, int capacity, int *total) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_ || !AccountDb::GetInstance().IsOpen()) {
    return Fail("请先登录");
  }
  if (session_id == nullptr || session_id[0] == '\0') {
    return Fail("会话不存在");
  }
  if (total == nullptr || capacity < 0 || (capacity > 0 && items == nullptr)) {
    return Fail("参数无效");
  }
  std::string error;
  std::string obj;
  if (!ResolveSession(session_id, obj, error)) {
    return Fail(error.empty() ? "会话不存在" : error);
  }
  if (IsGroupId(obj.c_str())) {
    ChatGroup group{};
    if (!LoadGroup(obj, &group, error)) {
      return Fail(error.empty() ? "群组不存在" : error);
    }
  }
  if (!AccountDb::GetInstance().ListMessages(session_id, items, capacity, total, error)) {
    return Fail(error.empty() ? "读取历史消息失败" : error);
  }
  if (items != nullptr) {
    const int count = *total < capacity ? *total : capacity;
    for (int i = 0; i < count; ++i) {
      if (items[i].body[0] != '{') {
        continue;
      }
      try {
        auto media = nlohmann::json::parse(items[i].body);
        if (!media.contains("sending") || !media["sending"].get<bool>() ||
            !media.contains("kind") || !media.contains("name")) {
          continue;
        }
        const std::string kind = media["kind"].get<std::string>();
        const std::string name = media["name"].get<std::string>();
        const std::string key = MediaKey(obj, kind, name);
        auto found = outgoing_media_.find(key);
        if (found == outgoing_media_.end() && outgoing_media_.size() == 1) {
          found = outgoing_media_.begin();
        }
        if (found == outgoing_media_.end() || found->second.last_percent < 0) {
          continue;
        }
        media["progress"] = found->second.last_percent;
        const std::string body = media.dump();
        if (body.size() < sizeof(items[i].body)) {
          CopyField(items[i].body, sizeof(items[i].body), body);
        }
      } catch (const std::exception &) {
      }
    }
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
  std::vector<ChatFriend> friends(friend_total > 0 ? static_cast<std::size_t>(friend_total) : 0);
  if (friend_total > 0 && !AccountDb::GetInstance().ListFriends(friends.data(), friend_total, &friend_total, error)) {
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

bool ChatCore::LoadGroup(const std::string &group_id, ChatGroup *group, std::string &error) {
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

bool ChatCore::IsOwnGroup(const std::string &group_id) const { return group_id.rfind(client_id_ + "_", 0) == 0; }

bool ChatCore::SendPayload(const std::string &account_id, const std::string &payload, std::string &error, std::string *via) {
  if (!IsClientId(account_id.c_str())) {
    error = "发送对象必须是账户id";
    return false;
  }
  char via_buffer[8] = {};
  LOG_INFO("send payload to {} with payload {}", account_id, payload);
  if (ClientCoreSend(account_id.c_str(), reinterpret_cast<const std::uint8_t *>(payload.data()), static_cast<std::uint32_t>(payload.size()), via_buffer,
                     static_cast<int>(sizeof(via_buffer))) != 0) {
    char buffer[512];
    if (ClientCoreLastError(buffer, static_cast<int>(sizeof(buffer))) == 0 && buffer[0] != '\0') {
      error = buffer;
    } else {
      error = "发送失败";
    }
    return false;
  }
  if (via != nullptr) {
    *via = via_buffer;
  }
  return true;
}

bool ChatCore::SendMediaPayload(const std::string &account_id, const std::string &kind, const std::string &name, const std::string &bytes, std::string &error, std::string *via) {
  if (!IsClientId(account_id.c_str())) {
    error = "发送对象必须是账户id";
    return false;
  }
  if (bytes.size() > 0xffffffffu) {
    error = "文件过大";
    return false;
  }
  char via_buffer[8] = {};
  if (ClientCoreSendMedia(account_id.c_str(), kind.c_str(), name.c_str(), reinterpret_cast<const std::uint8_t *>(bytes.data()), static_cast<std::uint32_t>(bytes.size()),
                          via_buffer, static_cast<int>(sizeof(via_buffer))) != 0) {
    char buffer[512];
    if (ClientCoreLastError(buffer, static_cast<int>(sizeof(buffer))) == 0 && buffer[0] != '\0') {
      error = buffer;
    } else {
      error = "发送失败";
    }
    return false;
  }
  if (via != nullptr) {
    *via = via_buffer;
  }
  return true;
}

int ChatCore::SendToGroup(const char *session_id, const ChatGroup &group, const std::string &stored_body, const std::string &wire_body, std::unique_lock<std::mutex> &lock) {
  std::int64_t message_id = 0;
  std::string error;
  if (!AccountDb::GetInstance().AddMessage(session_id, stored_body, &message_id, error)) {
    return Fail(error.empty() ? "保存消息失败" : error);
  }
  const std::string payload = client_id_ + "\nHP2PGROUP\n" + std::string(group.group_id) + "\n" + wire_body;
  std::vector<std::string> targets;
  for (const auto &member : SplitMembers(group.members)) {
    if (member == client_id_ || !IsClientId(member.c_str())) {
      continue;
    }
    targets.push_back(member);
  }
  QueueSend(message_id, std::move(targets), payload);
  ClearError();
  return 0;
}

bool ChatCore::UpdateMediaMessage(std::int64_t message_id, const std::string &kind,
                                  const std::string &name, const std::string &path,
                                  int progress, bool sending) {
  std::string error;
  const std::string body = MediaBody(kind, name, path, progress, false, sending);
  if (body.size() >= sizeof(ChatMessage::body)) {
    LOG_ERROR("update media message failed: body is too large");
    return false;
  }
  if (!AccountDb::GetInstance().UpdateMessageBody(message_id, body, error)) {
    LOG_ERROR("update media message failed: {}", error);
    return false;
  }
  return true;
}

void ChatCore::QueueMediaSend(std::int64_t message_id, std::string obj,
                              std::string filename, std::string kind,
                              std::string source_path, std::string saved_path,
                              std::string bytes, bool is_group, ChatGroup group) {
  std::lock_guard<std::mutex> guard(send_threads_mu_);
  send_threads_.emplace_back([this, message_id, obj = std::move(obj),
                              filename = std::move(filename), kind = std::move(kind),
                              source_path = std::move(source_path),
                              saved_path = std::move(saved_path),
                              bytes = std::move(bytes), is_group,
                              group]() mutable {
    std::string error;
    if (bytes.empty()) {
      if (!ReadFileBytes(source_path, bytes, error)) {
        std::lock_guard<std::mutex> lock(mu_);
        if (logged_in_ && AccountDb::GetInstance().IsOpen()) {
          UpdateMediaMessage(message_id, kind, filename, source_path, 0, false);
          FinishOutgoing(message_id, false, "", error.empty() ? "读取文件失败" : error);
        }
        return;
      }
    }
    if (saved_path.empty()) {
      if (!SaveMediaFile(filename, bytes, saved_path, error)) {
        std::lock_guard<std::mutex> lock(mu_);
        if (logged_in_ && AccountDb::GetInstance().IsOpen()) {
          UpdateMediaMessage(message_id, kind, filename, source_path, 0, false);
          FinishOutgoing(message_id, false, "", error.empty() ? "保存文件失败" : error);
        }
        return;
      }
    }
    {
      std::lock_guard<std::mutex> lock(mu_);
      if (!logged_in_ || !AccountDb::GetInstance().IsOpen()) {
        return;
      }
      UpdateMediaMessage(message_id, kind, filename, saved_path, 0, true);
      if (!is_group) {
        outgoing_media_[MediaKey(obj, kind, filename)] =
            IncomingMedia{message_id, NowMs(), 0, saved_path};
      }
    }

    bool sent = false;
    std::string via;
    if (is_group) {
      const std::string payload = [&]() {
        std::lock_guard<std::mutex> lock(mu_);
        return client_id_ + "\nHP2PGROUP\n" + std::string(group.group_id) + "\nHP2PFILE\n" +
               kind + "\n" + filename + "\n" + bytes;
      }();
      for (const auto &member : SplitMembers(group.members)) {
        if (!IsClientId(member.c_str())) {
          continue;
        }
        std::string self_id;
        {
          std::lock_guard<std::mutex> lock(mu_);
          self_id = client_id_;
        }
        if (member == self_id) {
          continue;
        }
        std::string send_error;
        std::string send_via;
        if (SendPayload(member, payload, send_error, &send_via)) {
          sent = true;
          if (via.empty()) {
            via = send_via;
          }
        } else {
          error = send_error;
          LOG_ERROR("send payload to {} failed: {}", member, send_error);
        }
      }
    } else {
      sent = SendMediaPayload(obj, kind, filename, bytes, error, &via);
    }

    std::lock_guard<std::mutex> lock(mu_);
    if (!is_group) {
      outgoing_media_.erase(MediaKey(obj, kind, filename));
    }
    if (!logged_in_ || !AccountDb::GetInstance().IsOpen()) {
      return;
    }
    UpdateMediaMessage(message_id, kind, filename, saved_path, sent ? 100 : 0, false);
    FinishOutgoing(message_id, sent, via, error);
  });
}

void ChatCore::QueueSend(std::int64_t message_id, std::vector<std::string> targets,
                         std::string payload) {
  std::lock_guard<std::mutex> guard(send_threads_mu_);
  send_threads_.emplace_back([this, message_id, targets = std::move(targets),
                              payload = std::move(payload)]() mutable {
    bool sent = false;
    std::string via;
    std::string last_error;
    for (const auto &target : targets) {
      std::string send_error;
      std::string send_via;
      if (SendPayload(target, payload, send_error, &send_via)) {
        sent = true;
        if (via.empty()) {
          via = send_via;
        }
      } else {
        last_error = send_error;
        LOG_ERROR("send payload to {} failed: {}", target, send_error);
      }
    }
    std::lock_guard<std::mutex> lock(mu_);
    if (!logged_in_ || !AccountDb::GetInstance().IsOpen()) {
      return;
    }
    FinishOutgoing(message_id, sent, via, last_error);
  });
}

void ChatCore::JoinSendThreads() {
  std::vector<std::thread> threads;
  {
    std::lock_guard<std::mutex> guard(send_threads_mu_);
    threads.swap(send_threads_);
  }
  for (auto &thread : threads) {
    if (thread.joinable()) {
      thread.join();
    }
  }
}

int ChatCore::FinishOutgoing(std::int64_t message_id, bool sent, const std::string &via, const std::string &send_error) {
  std::string error;
  if (!AccountDb::GetInstance().UpdateMessageStatus(message_id, sent ? 1 : 2, sent ? via : "", error)) {
    return Fail(error.empty() ? "更新消息状态失败" : error);
  }
  if (!sent) {
    return Fail(send_error.empty() ? "发送失败" : send_error);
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
  const std::size_t copy = length < static_cast<std::size_t>(capacity - 1) ? length : static_cast<std::size_t>(capacity - 1);
  if (copy > 0) {
    std::memcpy(buffer, error_.data(), copy);
  }
  buffer[copy] = '\0';
  return 0;
}

int ChatCore::SetCallHandler(ChatCoreCallFn fn, void *user) {
  std::lock_guard<std::mutex> lock(mu_);
  call_fn_ = fn;
  call_user_ = user;
  ClearError();
  return 0;
}

int ChatCore::SetStreamHandler(ChatCoreStreamFn fn, void *user) {
  std::lock_guard<std::mutex> lock(mu_);
  stream_fn_ = fn;
  stream_user_ = user;
  ClearError();
  return 0;
}

int ChatCore::GetSessionObj(const char *session_id, char *obj, int capacity) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!logged_in_ || session_id == nullptr || session_id[0] == '\0' || obj == nullptr || capacity <= 0) {
    return Fail("参数无效");
  }
  std::string value;
  std::string error;
  if (!ResolveSession(session_id, value, error) || value.empty()) {
    return Fail(error.empty() ? "会话不存在" : error);
  }
  const std::size_t copy = value.size() < static_cast<std::size_t>(capacity - 1) ? value.size() : static_cast<std::size_t>(capacity - 1);
  std::memcpy(obj, value.data(), copy);
  obj[copy] = '\0';
  ClearError();
  return 0;
}

int ChatCore::SendCallSignal(const char *session_id, const char *action, const char *call_id, const char *media) {
  std::string act;
  std::string id;
  std::string kind;
  std::string target;
  std::string payload;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (!logged_in_ || session_id == nullptr || action == nullptr || call_id == nullptr || media == nullptr) {
      return Fail("未登录");
    }
    act = action;
    id = call_id;
    kind = media;
    if ((act != "invite" && act != "accept" && act != "reject" && act != "hangup" && act != "busy") || id.empty() || id.find('\n') != std::string::npos ||
        (kind != "audio" && kind != "video")) {
      return Fail("通话信令无效");
    }
    std::string error;
    if (!ResolveSession(session_id, target, error) || target.empty()) {
      return Fail(error.empty() ? "会话不存在" : error);
    }
    if (!IsClientId(target.c_str())) {
      return Fail("只能和好友通话");
    }
    payload = client_id_ + "\nHP2PCALL\n" + act + "\n" + id + "\n" + kind;
  }
  std::string error;
  if (!SendPayload(target, payload, error, nullptr)) {
    std::lock_guard<std::mutex> lock(mu_);
    return Fail(error);
  }
  LOG_INFO("call send {} {} {} {}", target, act, id, kind);
  std::lock_guard<std::mutex> lock(mu_);
  ClearError();
  return 0;
}

int ChatCore::SendStream(const char *account_id, int kind, const std::uint8_t *data, std::uint32_t size) {
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (!logged_in_ || account_id == nullptr || !IsClientId(account_id) || data == nullptr || size == 0 || (kind != 1 && kind != 2)) {
      return Fail("参数无效");
    }
  }
  if (ClientCoreSendStream(account_id, kind, data, size) != 0) {
    char buffer[512];
    std::lock_guard<std::mutex> lock(mu_);
    if (ClientCoreLastError(buffer, static_cast<int>(sizeof(buffer))) == 0 && buffer[0] != '\0') {
      return Fail(buffer);
    }
    return Fail("发送实时流失败");
  }
  return 0;
}
