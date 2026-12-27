#include "chat_bridge.h"

#include "client-app-chat-core-export.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QMetaObject>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>
#include <QVariantMap>

#include <cstring>
#include <thread>
#include <vector>

namespace {

QString Clip(const char *text, int capacity) {
  if (text == nullptr || capacity <= 0) {
    return {};
  }
  int n = 0;
  while (n < capacity && text[n] != '\0') {
    ++n;
  }
  return QString::fromUtf8(text, n);
}

QString FormatTime(qint64 ms) {
  if (ms <= 0) {
    return {};
  }
  const auto dt = QDateTime::fromMSecsSinceEpoch(ms);
  const auto now = QDateTime::currentDateTime();
  if (dt.date() == now.date()) {
    return dt.toString(QStringLiteral("HH:mm"));
  }
  return dt.toString(QStringLiteral("MM-dd"));
}

bool IsImageName(const QString &name) {
  const auto lower = name.toLower();
  return lower.endsWith(".jpg") || lower.endsWith(".jpeg") ||
         lower.endsWith(".png") || lower.endsWith(".gif") ||
         lower.endsWith(".bmp") || lower.endsWith(".webp");
}

QString LocalPath(const QString &path) {
  if (path.startsWith(QLatin1String("file:"))) {
    return QUrl(path).toLocalFile();
  }
  return path;
}

} // namespace

ChatBridge::ChatBridge(QObject *parent) : QObject(parent) {
  refresh_timer_.setInterval(800);
  connect(&refresh_timer_, &QTimer::timeout, this, [this] {
    if (!logged_in_) {
      return;
    }
    refreshItems();
    if (!session_id_.isEmpty()) {
      refreshMessages();
    }
  });
}

bool ChatBridge::mobile() const {
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
  return true;
#else
  return false;
#endif
}

QString ChatBridge::coreError() const {
  char buffer[512] = {};
  if (ChatCoreLastError(buffer, sizeof(buffer)) != 0) {
    return QStringLiteral("未知错误");
  }
  return Clip(buffer, sizeof(buffer));
}

void ChatBridge::setStatus(const QString &text) {
  if (status_ == text) {
    return;
  }
  status_ = text;
  emit statusChanged();
}

void ChatBridge::setError(const QString &text) {
  last_error_ = text;
  emit lastErrorChanged();
  setStatus(text);
}

void ChatBridge::setNav(const QString &nav) {
  if (nav_ == nav) {
    return;
  }
  nav_ = nav;
  emit navChanged();
  closeChat();
  refreshItems();
}

void ChatBridge::setSearch(const QString &search) {
  if (search_ == search) {
    return;
  }
  search_ = search;
  emit searchChanged();
  refreshItems();
}

bool ChatBridge::init() {
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
  const auto dir =
      QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
  QDir().mkpath(dir);
  ChatCoreSetDataDir(dir.toUtf8().constData());
#endif
  if (ChatCoreInit() != 0) {
    setError(coreError());
    return false;
  }
  loadHistory();
  setStatus({});
  return true;
}

void ChatBridge::loadHistory() {
  servers_.clear();
  accounts_.clear();

  int total = 0;
  if (ChatCoreGetServers(nullptr, 0, &total) == 0 && total > 0) {
    std::vector<ChatServer> rows(static_cast<size_t>(total));
    ChatCoreGetServers(rows.data(), total, &total);
    for (int i = 0; i < total; ++i) {
      const auto host = Clip(rows[static_cast<size_t>(i)].connect_host, 256);
      const auto name = Clip(rows[static_cast<size_t>(i)].server_name, 256);
      servers_.push_back(host == name ? name : host + "@" + name);
    }
  }

  total = 0;
  if (ChatCoreGetUsernames(nullptr, 0, &total) == 0 && total > 0) {
    std::vector<ChatUsername> rows(static_cast<size_t>(total));
    ChatCoreGetUsernames(rows.data(), total, &total);
    for (int i = 0; i < total; ++i) {
      accounts_.push_back(Clip(rows[static_cast<size_t>(i)].client_id, 16));
    }
  }
  emit historyChanged();
}

void ChatBridge::login(const QString &server, const QString &account) {
  if (logging_in_) {
    return;
  }
  QString host = server.trimmed();
  QString name = host;
  const auto at = host.indexOf('@');
  if (at >= 0) {
    name = host.mid(at + 1).trimmed();
    host = host.left(at).trimmed();
  }
  const auto id = account.trimmed();
  if (host.isEmpty() || name.isEmpty() || name.contains('@')) {
    setError(QStringLiteral("服务器地址无效"));
    return;
  }
  static const QRegularExpression kAccount(QStringLiteral("^[0-9]{6,12}$"));
  if (!kAccount.match(id).hasMatch()) {
    setError(QStringLiteral("账户必须是6到12位数字"));
    return;
  }

  logging_in_ = true;
  emit loggingInChanged();
  setStatus(QStringLiteral("正在登录"));

  const auto host_utf8 = host.toUtf8();
  const auto name_utf8 = name.toUtf8();
  const auto id_utf8 = id.toUtf8();
  std::thread([this, host_utf8, name_utf8, id_utf8, id] {
    const int rc = ChatCoreLogin(host_utf8.constData(), name_utf8.constData(),
                                 id_utf8.constData(), id_utf8.constData());
    QMetaObject::invokeMethod(
        this, [this, rc, id] { finishLogin(rc, id); }, Qt::QueuedConnection);
  }).detach();
}

void ChatBridge::finishLogin(int rc, const QString &account) {
  logging_in_ = false;
  emit loggingInChanged();
  if (rc != 0) {
    setError(coreError());
    return;
  }
  logged_in_ = true;
  account_ = account;
  emit loggedInChanged();
  emit accountChanged();
  char name_buf[128] = {};
  if (ChatCoreGetAccountName(name_buf, sizeof(name_buf)) == 0) {
    display_name_ = Clip(name_buf, sizeof(name_buf));
  } else {
    display_name_ = account;
  }
  if (display_name_.isEmpty()) {
    display_name_ = account;
  }
  emit displayNameChanged();
  loadSettings();
  refreshFriends();
  refreshItems();
  refresh_timer_.start();
  setStatus({});
}

void ChatBridge::logout() {
  refresh_timer_.stop();
  ChatCoreDeinit();
  logged_in_ = false;
  nav_ = QStringLiteral("chats");
  session_id_.clear();
  messages_.clear();
  items_.clear();
  friends_.clear();
  emit loggedInChanged();
  emit navChanged();
  emit chatChanged();
  emit messagesChanged();
  emit itemsChanged();
  emit friendsChanged();
  init();
}

void ChatBridge::quit() {
  refresh_timer_.stop();
  ChatCoreShutdown();
  QCoreApplication::quit();
}

void ChatBridge::refresh() {
  refreshItems();
  refreshMessages();
}

void ChatBridge::refreshFriends() {
  friends_.clear();
  int total = 0;
  if (ChatCoreGetFriends(nullptr, 0, &total) != 0 || total <= 0) {
    emit friendsChanged();
    return;
  }
  std::vector<ChatFriend> rows(static_cast<size_t>(total));
  ChatCoreGetFriends(rows.data(), total, &total);
  for (int i = 0; i < total; ++i) {
    const auto &row = rows[static_cast<size_t>(i)];
    QVariantMap item;
    const auto id = Clip(row.friend_id, 16);
    const auto remark = Clip(row.display_name, 128);
    const auto name = Clip(row.name, 128);
    item.insert(QStringLiteral("id"), id);
    item.insert(QStringLiteral("title"),
                remark.isEmpty() ? (name.isEmpty() ? id : name) : remark);
    friends_.push_back(item);
  }
  emit friendsChanged();
}

void ChatBridge::refreshItems() {
  if (!logged_in_) {
    return;
  }
  QVariantList next;
  const auto query = search_.trimmed();

  auto accept = [&](const QString &title, const QString &preview) {
    if (query.isEmpty()) {
      return true;
    }
    return title.contains(query, Qt::CaseInsensitive) ||
           preview.contains(query, Qt::CaseInsensitive);
  };

  if (nav_ == QLatin1String("settings")) {
    items_.clear();
    emit itemsChanged();
    return;
  }

  if (nav_ == QLatin1String("contacts")) {
    refreshFriends();
    for (const auto &value : friends_) {
      const auto map = value.toMap();
      const auto title = map.value(QStringLiteral("title")).toString();
      const auto id = map.value(QStringLiteral("id")).toString();
      if (!accept(title, id)) {
        continue;
      }
      QVariantMap item;
      item.insert(QStringLiteral("id"), id);
      item.insert(QStringLiteral("obj"), id);
      item.insert(QStringLiteral("title"), title);
      item.insert(QStringLiteral("preview"), id);
      item.insert(QStringLiteral("timeText"), QString());
      item.insert(QStringLiteral("kind"), QStringLiteral("contact"));
      next.push_back(item);
    }
  } else if (nav_ == QLatin1String("groups")) {
    int total = 0;
    ChatCoreGetGroups(nullptr, 0, &total);
    if (total > 0) {
      std::vector<ChatGroup> rows(static_cast<size_t>(total));
      ChatCoreGetGroups(rows.data(), total, &total);
      for (int i = 0; i < total; ++i) {
        const auto &row = rows[static_cast<size_t>(i)];
        const auto id = Clip(row.group_id, 32);
        const auto title =
            Clip(row.title, 128).isEmpty() ? id : Clip(row.title, 128);
        const auto members = Clip(row.members, 512);
        if (!accept(title, members)) {
          continue;
        }
        QVariantMap item;
        item.insert(QStringLiteral("id"), id);
        item.insert(QStringLiteral("obj"), id);
        item.insert(QStringLiteral("title"), title);
        item.insert(QStringLiteral("preview"), members);
        item.insert(QStringLiteral("timeText"), QString());
        item.insert(QStringLiteral("kind"), QStringLiteral("group"));
        next.push_back(item);
      }
    }
  } else if (nav_ == QLatin1String("lan")) {
    int total = 0;
    if (ChatCoreGetLanUsers(nullptr, 0, &total) == 0 && total > 0) {
      std::vector<ChatLanUser> rows(static_cast<size_t>(total));
      ChatCoreGetLanUsers(rows.data(), total, &total);
      for (int i = 0; i < total; ++i) {
        const auto &row = rows[static_cast<size_t>(i)];
        const auto id = Clip(row.client_id, 16);
        const auto title = Clip(row.display_name, 128).isEmpty()
                               ? id
                               : Clip(row.display_name, 128);
        const auto endpoint = Clip(row.lan_ipv4, 64) + ":" +
                              QString::number(row.lan_port);
        if (!accept(title, endpoint)) {
          continue;
        }
        QVariantMap item;
        item.insert(QStringLiteral("id"), id);
        item.insert(QStringLiteral("obj"), id);
        item.insert(QStringLiteral("title"), title);
        item.insert(QStringLiteral("preview"), endpoint);
        item.insert(QStringLiteral("timeText"), QString());
        item.insert(QStringLiteral("kind"), QStringLiteral("lan"));
        next.push_back(item);
      }
    }
  } else {
    int total = 0;
    ChatCoreGetSessions(nullptr, 0, &total);
    if (total > 0) {
      std::vector<ChatConversation> rows(static_cast<size_t>(total));
      ChatCoreGetSessions(rows.data(), total, &total);
      for (int i = 0; i < total; ++i) {
        const auto &row = rows[static_cast<size_t>(i)];
        const auto id = QString::number(row.session_id);
        const auto title = Clip(row.title, 128);
        auto preview = Clip(row.last_message, 256);
        if (preview.isEmpty()) {
          preview = QStringLiteral("暂无消息");
        }
        if (!accept(title, preview)) {
          continue;
        }
        QVariantMap item;
        item.insert(QStringLiteral("id"), id);
        item.insert(QStringLiteral("obj"), Clip(row.obj, 32));
        item.insert(QStringLiteral("title"), title);
        item.insert(QStringLiteral("preview"), preview);
        item.insert(QStringLiteral("timeText"), FormatTime(row.updated_at_ms));
        item.insert(QStringLiteral("kind"), QStringLiteral("chat"));
        next.push_back(item);
      }
    }
  }

  items_ = next;
  emit itemsChanged();
}

void ChatBridge::openItem(const QString &id, const QString &title) {
  QString session = id;
  QString obj = id;
  if (nav_ != QLatin1String("chats")) {
    char buffer[32] = {};
    if (ChatCoreEnsureSession(id.toUtf8().constData(), buffer, sizeof(buffer)) !=
        0) {
      setError(coreError());
      return;
    }
    session = Clip(buffer, sizeof(buffer));
  } else {
    char buffer[32] = {};
    if (ChatCoreGetSessionObj(id.toUtf8().constData(), buffer, sizeof(buffer)) ==
        0) {
      obj = Clip(buffer, sizeof(buffer));
    }
  }
  session_id_ = session;
  chat_title_ = title;
  chat_obj_ = obj;
  emit chatChanged();
  refreshMessages();
}

void ChatBridge::openChatByObj(const QString &obj, const QString &title) {
  if (nav_ != QLatin1String("chats")) {
    nav_ = QStringLiteral("chats");
    emit navChanged();
  }
  char buffer[32] = {};
  if (ChatCoreEnsureSession(obj.toUtf8().constData(), buffer, sizeof(buffer)) !=
      0) {
    setError(coreError());
    return;
  }
  session_id_ = Clip(buffer, sizeof(buffer));
  chat_title_ = title;
  chat_obj_ = obj;
  emit chatChanged();
  refreshItems();
  refreshMessages();
}

void ChatBridge::closeChat() {
  if (session_id_.isEmpty() && messages_.isEmpty()) {
    return;
  }
  session_id_.clear();
  chat_title_.clear();
  chat_obj_.clear();
  messages_.clear();
  emit chatChanged();
  emit messagesChanged();
}

void ChatBridge::refreshMessages() {
  if (session_id_.isEmpty()) {
    return;
  }
  int total = 0;
  if (ChatCoreGetMessages(session_id_.toUtf8().constData(), nullptr, 0,
                          &total) != 0) {
    return;
  }
  QVariantList next;
  if (total > 0) {
    std::vector<ChatMessage> rows(static_cast<size_t>(total));
    ChatCoreGetMessages(session_id_.toUtf8().constData(), rows.data(), total,
                        &total);
    qint64 last_shown = 0;
    for (int i = 0; i < total; ++i) {
      const auto &row = rows[static_cast<size_t>(i)];
      const auto sender = Clip(row.sender_id, 16);
      const auto body = Clip(row.body, 2048);
      QVariantMap item;
      item.insert(QStringLiteral("senderId"), sender);
      item.insert(QStringLiteral("mine"), sender == account_);
      item.insert(QStringLiteral("body"), body);
      item.insert(QStringLiteral("status"), row.status);
      item.insert(QStringLiteral("via"), Clip(row.via, 8));
      item.insert(QStringLiteral("timeText"), FormatTime(row.sent_at_ms));
      const bool show_time =
          last_shown == 0 || row.sent_at_ms - last_shown > 5 * 60 * 1000;
      item.insert(QStringLiteral("showTime"), show_time);
      if (show_time) {
        last_shown = row.sent_at_ms;
      }
      const bool image = IsImageName(body);
      item.insert(QStringLiteral("isImage"), image);
      item.insert(QStringLiteral("isFile"),
                  body.startsWith("[文件]") || body.startsWith("[视频]") ||
                      body.contains('/') || body.contains('\\'));
      next.push_back(item);
    }
  }
  messages_ = next;
  emit messagesChanged();
}

bool ChatBridge::sendText(const QString &body) {
  const auto text = body.trimmed();
  if (session_id_.isEmpty() || text.isEmpty()) {
    return false;
  }
  if (ChatCoreSendMessage(session_id_.toUtf8().constData(),
                          text.toUtf8().constData()) != 0) {
    setError(coreError());
    return false;
  }
  refreshMessages();
  refreshItems();
  return true;
}

bool ChatBridge::sendFile(const QString &path) {
  if (session_id_.isEmpty() || path.isEmpty()) {
    return false;
  }
  const auto local = QFileInfo(LocalPath(path)).absoluteFilePath();
  if (ChatCoreSendFile(session_id_.toUtf8().constData(),
                       local.toUtf8().constData()) != 0) {
    setError(coreError());
    return false;
  }
  refreshMessages();
  refreshItems();
  return true;
}

bool ChatBridge::addFriend(const QString &friend_id, const QString &remark) {
  if (ChatCoreAddFriend(friend_id.trimmed().toUtf8().constData(),
                        remark.trimmed().toUtf8().constData()) != 0) {
    setError(coreError());
    return false;
  }
  refreshFriends();
  refreshItems();
  setStatus({});
  return true;
}

bool ChatBridge::setRemark(const QString &friend_id, const QString &remark) {
  return addFriend(friend_id, remark);
}

bool ChatBridge::deleteFriend(const QString &friend_id) {
  if (ChatCoreDeleteFriend(friend_id.toUtf8().constData()) != 0) {
    setError(coreError());
    return false;
  }
  closeChat();
  refreshFriends();
  refreshItems();
  return true;
}

bool ChatBridge::isFriend(const QString &friend_id) {
  for (const auto &value : friends_) {
    if (value.toMap().value(QStringLiteral("id")).toString() == friend_id) {
      return true;
    }
  }
  refreshFriends();
  for (const auto &value : friends_) {
    if (value.toMap().value(QStringLiteral("id")).toString() == friend_id) {
      return true;
    }
  }
  return false;
}

bool ChatBridge::createGroup(const QStringList &member_ids) {
  const auto joined = member_ids.join(',');
  if (ChatCoreCreateGroup(joined.toUtf8().constData()) != 0) {
    setError(coreError());
    return false;
  }
  refreshItems();
  return true;
}

bool ChatBridge::setGroupTitle(const QString &group_id, const QString &title) {
  if (ChatCoreSetGroupTitle(group_id.toUtf8().constData(),
                            title.trimmed().toUtf8().constData()) != 0) {
    setError(coreError());
    return false;
  }
  chat_title_ = title.trimmed();
  emit chatChanged();
  refreshItems();
  return true;
}

bool ChatBridge::deleteGroup(const QString &group_id) {
  if (ChatCoreDeleteGroup(group_id.toUtf8().constData()) != 0) {
    setError(coreError());
    return false;
  }
  closeChat();
  refreshItems();
  return true;
}

void ChatBridge::loadSettings() {
  char name_buf[128] = {};
  if (ChatCoreGetAccountName(name_buf, sizeof(name_buf)) == 0) {
    display_name_ = Clip(name_buf, sizeof(name_buf));
    emit displayNameChanged();
  }
  char setting[64] = {};
  send_on_enter_ = true;
  if (ChatCoreGetAccountSetting("send_on_enter", setting, sizeof(setting)) ==
      0) {
    send_on_enter_ = Clip(setting, sizeof(setting)) != QLatin1String("0");
  }
  std::memset(setting, 0, sizeof(setting));
  block_stranger_ = false;
  if (ChatCoreGetAccountSetting("block_stranger_message", setting,
                                sizeof(setting)) == 0) {
    block_stranger_ = Clip(setting, sizeof(setting)) == QLatin1String("1");
  }
  std::memset(setting, 0, sizeof(setting));
  lan_adapter_.clear();
  if (ChatCoreGetAccountSetting("lan_adapter", setting, sizeof(setting)) == 0) {
    lan_adapter_ = Clip(setting, sizeof(setting));
  }

  adapters_.clear();
  QVariantMap all;
  all.insert(QStringLiteral("name"), QString());
  all.insert(QStringLiteral("ipv4"), QString());
  all.insert(QStringLiteral("title"), QStringLiteral("全部网卡"));
  adapters_.push_back(all);
  int total = 0;
  if (ChatCoreGetLanAdapters(nullptr, 0, &total) == 0 && total > 0) {
    std::vector<ChatLanAdapter> rows(static_cast<size_t>(total));
    ChatCoreGetLanAdapters(rows.data(), total, &total);
    for (int i = 0; i < total; ++i) {
      QVariantMap item;
      const auto name = Clip(rows[static_cast<size_t>(i)].name, 128);
      const auto ipv4 = Clip(rows[static_cast<size_t>(i)].ipv4, 64);
      item.insert(QStringLiteral("name"), name);
      item.insert(QStringLiteral("ipv4"), ipv4);
      item.insert(QStringLiteral("title"),
                  name.isEmpty() ? ipv4 : name + "  " + ipv4);
      adapters_.push_back(item);
    }
  }
  emit settingsChanged();
}

bool ChatBridge::saveSettings(const QString &name, bool block_stranger,
                              bool send_on_enter, const QString &adapter_ipv4) {
  if (ChatCoreSetAccountName(name.trimmed().toUtf8().constData()) != 0) {
    setError(coreError());
    return false;
  }
  ChatCoreSetAccountSetting("block_stranger_message",
                            block_stranger ? "1" : "0");
  ChatCoreSetAccountSetting("send_on_enter", send_on_enter ? "1" : "0");
  ChatCoreSetLanAdapter(adapter_ipv4.toUtf8().constData());
  ChatCoreSetAccountSetting("lan_adapter", adapter_ipv4.toUtf8().constData());
  display_name_ = name.trimmed().isEmpty() ? account_ : name.trimmed();
  emit displayNameChanged();
  loadSettings();
  setStatus(QStringLiteral("已保存"));
  return true;
}

QString ChatBridge::avatarText(const QString &title) const {
  const auto text = title.trimmed();
  if (text.isEmpty()) {
    return QStringLiteral("?");
  }
  return text.left(1);
}
