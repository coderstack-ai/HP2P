#include "chat_bridge.h"

#include "call_engine.h"
#include "client-app-chat-core-export.h"

#include <QAudioDevice>
#include <QCameraDevice>
#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QMimeData>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFont>
#include <QAction>
#include <QApplication>
#include <QColor>
#include <QGuiApplication>
#include <QIcon>
#include <QMediaDevices>
#include <QMenu>
#include <QMetaObject>
#include <QPainter>
#include <QCursor>
#include <QPixmap>
#include <QProcess>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QScreen>
#include <QStandardPaths>
#include <QSystemTrayIcon>
#include <QUrl>
#include <QUuid>
#include <QVariantMap>
#include <QWindow>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

#if defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#endif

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

QVariantMap DeviceItem(const QString &id, const QString &title) {
  QVariantMap item;
  item.insert(QStringLiteral("id"), id);
  item.insert(QStringLiteral("title"), title);
  return item;
}

QString ReadSetting(const char *key) {
  char buffer[512] = {};
  if (ChatCoreGetAccountSetting(key, buffer, sizeof(buffer)) != 0) {
    return {};
  }
  return Clip(buffer, sizeof(buffer));
}

void ForceProcessExit() {
#if defined(Q_OS_WIN)
  ::TerminateProcess(::GetCurrentProcess(), 0);
#else
  std::_Exit(0);
#endif
}

void StartExitWatchdog() {
  std::thread([] {
    std::this_thread::sleep_for(std::chrono::seconds(1));
    ForceProcessExit();
  }).detach();
}

} // namespace

namespace {

ChatBridge *g_call_bridge = nullptr;

void NativeCall(const char *account_id, const char *action, const char *call_id,
                const char *media, void *user) {
  auto *bridge = static_cast<ChatBridge *>(user);
  if (bridge == nullptr) {
    return;
  }
  const QString account = QString::fromUtf8(account_id ? account_id : "");
  const QString act = QString::fromUtf8(action ? action : "");
  const QString id = QString::fromUtf8(call_id ? call_id : "");
  const QString kind = QString::fromUtf8(media ? media : "");
  QMetaObject::invokeMethod(
      bridge,
      [bridge, account, act, id, kind] {
        bridge->handleCallSignal(account, act, id, kind);
      },
      Qt::QueuedConnection);
}

void NativeStream(const char *account_id, int kind, const uint8_t *data,
                  uint32_t size, void *user) {
  auto *bridge = static_cast<ChatBridge *>(user);
  if (bridge == nullptr || data == nullptr || size == 0 || size > 1024 * 1024) {
    return;
  }
  const QString account = QString::fromUtf8(account_id ? account_id : "");
  const QByteArray bytes(reinterpret_cast<const char *>(data),
                         static_cast<int>(size));
  QMetaObject::invokeMethod(
      bridge,
      [bridge, account, kind, bytes] {
        bridge->handleRemoteStream(account, kind, bytes);
      },
      Qt::QueuedConnection);
}

} // namespace

ChatBridge::ChatBridge(QObject *parent) : QObject(parent) {
  refresh_timer_.setInterval(300);
  connect(&refresh_timer_, &QTimer::timeout, this, [this] {
    if (!logged_in_) {
      return;
    }
    refreshItems();
    if (!session_id_.isEmpty()) {
      refreshMessages();
    }
  });
  call_timer_.setSingleShot(true);
  connect(&call_timer_, &QTimer::timeout, this, [this] {
    if (call_phase_ == CallPhase::Outgoing ||
        call_phase_ == CallPhase::Incoming) {
      endCall(true, QStringLiteral("无人接听"));
    }
  });
  call_hide_timer_.setSingleShot(true);
  connect(&call_hide_timer_, &QTimer::timeout, this, [this] {
    call_visible_ = false;
    emit callChanged();
  });
}

ChatBridge::~ChatBridge() {
  if (tray_ != nullptr) {
    tray_->hide();
  }
  delete tray_menu_;
  tray_menu_ = nullptr;
  if (login_thread_.joinable()) {
    login_thread_.join();
  }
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
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS) || \
    (defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID))
  const auto data_dir =
      QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
  if (data_dir.isEmpty() || !QDir().mkpath(data_dir)) {
    setError(QStringLiteral("无法创建数据库目录"));
    return false;
  }
  ChatCoreSetDataDir(data_dir.toUtf8().constData());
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
  if (login_thread_.joinable()) {
    login_thread_.join();
  }
  login_thread_ = std::thread([this, host_utf8, name_utf8, id_utf8, id] {
    const int rc = ChatCoreLogin(host_utf8.constData(), name_utf8.constData(),
                                 id_utf8.constData(), id_utf8.constData());
    QMetaObject::invokeMethod(
        this, [this, rc, id] { finishLogin(rc, id); }, Qt::QueuedConnection);
  });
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
  bindCallHandlers();
  setStatus({});
}

void ChatBridge::logout() {
  endCall(true, {});
  unbindCallHandlers();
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

void ChatBridge::ensureTray() {
  if (tray_ != nullptr || mobile()) {
    return;
  }
  QPixmap pixmap(32, 32);
  pixmap.fill(Qt::transparent);
  QPainter painter(&pixmap);
  painter.setRenderHint(QPainter::Antialiasing);
  painter.setPen(Qt::NoPen);
  painter.setBrush(QColor(QStringLiteral("#07C160")));
  painter.drawRoundedRect(0, 0, 32, 32, 6, 6);
  painter.setPen(Qt::white);
  QFont font = painter.font();
  font.setPixelSize(18);
  font.setBold(true);
  painter.setFont(font);
  painter.drawText(pixmap.rect(), Qt::AlignCenter, QStringLiteral("H"));
  painter.end();

  tray_ = new QSystemTrayIcon(QIcon(pixmap), this);
  tray_->setToolTip(QStringLiteral("HP2PChat"));
  tray_menu_ = new QMenu();
  tray_menu_->setWindowFlag(Qt::WindowStaysOnTopHint, true);
  auto *open_action = tray_menu_->addAction(QStringLiteral("打开"));
  auto *exit_action = tray_menu_->addAction(QStringLiteral("退出"));
  connect(open_action, &QAction::triggered, this, &ChatBridge::restoreFromTray);
  connect(exit_action, &QAction::triggered, this, &ChatBridge::quit);
  // Linux 桌面通过 StatusNotifier 显示托盘，右键菜单必须交给 setContextMenu。
  tray_->setContextMenu(tray_menu_);
  connect(tray_, &QSystemTrayIcon::activated, this,
          [this](QSystemTrayIcon::ActivationReason reason) {
            if (reason == QSystemTrayIcon::Context) {
              showTrayMenu();
              return;
            }
            if (reason == QSystemTrayIcon::Trigger ||
                reason == QSystemTrayIcon::DoubleClick) {
              restoreFromTray();
            }
          });
}

void ChatBridge::showTrayMenu() {
  if (tray_menu_ == nullptr) {
    return;
  }
  const QPoint pos = QCursor::pos();
#if defined(Q_OS_WIN)
  const HWND hwnd = reinterpret_cast<HWND>(tray_menu_->winId());
  if (hwnd != nullptr) {
    SetForegroundWindow(hwnd);
  }
#endif
  tray_menu_->popup(pos);
#if defined(Q_OS_WIN)
  if (hwnd != nullptr) {
    PostMessageW(hwnd, WM_NULL, 0, 0);
  }
#endif
}

void ChatBridge::setMainWindowVisible(bool visible) {
  const auto windows = QGuiApplication::topLevelWindows();
  for (QWindow *window : windows) {
    if (qobject_cast<QQuickWindow *>(window) == nullptr) {
      continue;
    }
    if (visible) {
      window->showNormal();
      window->raise();
      window->requestActivate();
    } else {
      window->hide();
    }
  }
}

void ChatBridge::hideToTray() {
  if (mobile() || !logged_in_) {
    quit();
    return;
  }
  ensureTray();
  setMainWindowVisible(false);
  if (tray_ != nullptr) {
    tray_->setVisible(true);
    tray_->show();
  }
}

void ChatBridge::restoreFromTray() {
  if (tray_ != nullptr) {
    tray_->hide();
  }
  setMainWindowVisible(true);
}

void ChatBridge::quit() {
  if (quitting_) {
    return;
  }
  quitting_ = true;
  if (tray_ != nullptr) {
    tray_->hide();
  }
  StartExitWatchdog();
  endCall(false, {});
  unbindCallHandlers();
  refresh_timer_.stop();
  call_timer_.stop();
  call_hide_timer_.stop();
  if (login_thread_.joinable()) {
    login_thread_.join();
  }
  ChatCoreShutdown();
  ForceProcessExit();
}

void ChatBridge::refresh() {
  refreshItems();
  refreshMessages();
}

void ChatBridge::refreshSettings() { loadSettings(); }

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
      const auto raw_body = Clip(row.body, 2048);
      QString body = raw_body;
      QString media_url;
      QString media_name;
      QString media_kind;
      int progress = -1;
      bool receiving = false;
      bool sending = false;
      bool image = false;
      bool file = false;
      if (raw_body.startsWith(QLatin1Char('{'))) {
        const auto doc = QJsonDocument::fromJson(raw_body.toUtf8());
        if (doc.isObject()) {
          const auto media = doc.object();
          media_kind = media.value(QStringLiteral("kind")).toString();
          media_name = media.value(QStringLiteral("name")).toString();
          if (!media_kind.isEmpty() && !media_name.isEmpty()) {
            const auto path = media.value(QStringLiteral("path")).toString();
            if (!path.isEmpty()) {
              media_url = QUrl::fromLocalFile(path).toString();
            }
            receiving = media.value(QStringLiteral("receiving")).toBool();
            sending = media.value(QStringLiteral("sending")).toBool();
            if (media.contains(QStringLiteral("progress"))) {
              progress = media.value(QStringLiteral("progress")).toInt();
            }
            image = media_kind == QLatin1String("image");
            file = media_kind == QLatin1String("file") ||
                   media_kind == QLatin1String("video") ||
                   media_kind == QLatin1String("audio") || image;
            if (image) {
              body = QStringLiteral("[图片] ") + media_name;
            } else if (media_kind == QLatin1String("video")) {
              body = QStringLiteral("[视频] ") + media_name;
            } else if (media_kind == QLatin1String("audio")) {
              body = QStringLiteral("[音频] ") + media_name;
            } else {
              body = QStringLiteral("[文件] ") + media_name;
            }
            if ((receiving || sending) && progress >= 0) {
              body += QStringLiteral(" ") + QString::number(progress) +
                      QLatin1Char('%');
            }
          }
        }
      }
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
      item.insert(QStringLiteral("isImage"),
                  image && !receiving && !sending && !media_url.isEmpty());
      item.insert(QStringLiteral("isFile"),
                  file && !(image && !receiving && !sending && !media_url.isEmpty()));
      item.insert(QStringLiteral("mediaUrl"), media_url);
      item.insert(QStringLiteral("mediaName"), media_name);
      item.insert(QStringLiteral("mediaKind"), media_kind);
      item.insert(QStringLiteral("progress"), progress);
      item.insert(QStringLiteral("receiving"), receiving);
      item.insert(QStringLiteral("sending"), sending);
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
  const int rc = ChatCoreSendMessage(session_id_.toUtf8().constData(),
                                     text.toUtf8().constData());
  refreshMessages();
  refreshItems();
  if (rc != 0) {
    setError(coreError());
    return false;
  }
  return true;
}

bool ChatBridge::openMedia(const QString &url) {
  const QUrl parsed(url);
  if (!parsed.isLocalFile() || !QFileInfo::exists(parsed.toLocalFile())) {
    return false;
  }
  return QDesktopServices::openUrl(parsed);
}

bool ChatBridge::openMediaFolder(const QString &url) {
  const QString local = LocalPath(url);
  const QFileInfo info(local);
  if (local.isEmpty() || !info.exists()) {
    return false;
  }
#if defined(Q_OS_WIN)
  const QString native = QDir::toNativeSeparators(info.absoluteFilePath());
  PIDLIST_ABSOLUTE pidl = ILCreateFromPathW(
      reinterpret_cast<LPCWSTR>(native.utf16()));
  if (pidl != nullptr) {
    const HRESULT hr = SHOpenFolderAndSelectItems(pidl, 0, nullptr, 0);
    ILFree(pidl);
    if (SUCCEEDED(hr)) {
      return true;
    }
  }
  QProcess process;
  process.setProgram(QStringLiteral("explorer.exe"));
  process.setNativeArguments(QStringLiteral("/select,\"") + native +
                             QLatin1Char('"'));
  return process.startDetached();
#else
  return QDesktopServices::openUrl(
      QUrl::fromLocalFile(info.absolutePath()));
#endif
}

QString ChatBridge::mediaFileName(const QString &url) const {
  const QUrl parsed(url);
  if (!parsed.isLocalFile()) {
    return {};
  }
  return QFileInfo(parsed.toLocalFile()).fileName();
}

QString ChatBridge::mediaSaveUrl(const QString &url) const {
  const QString name = mediaFileName(url);
  if (name.isEmpty()) {
    return {};
  }
  QString dir =
      QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
  if (dir.isEmpty()) {
    dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
  }
  return QUrl::fromLocalFile(QDir(dir).filePath(name)).toString();
}

bool ChatBridge::saveMedia(const QString &url, const QString &dest) {
  const QUrl parsed(url);
  if (!parsed.isLocalFile()) {
    return false;
  }
  const QString source = parsed.toLocalFile();
  const QString target = QFileInfo(LocalPath(dest)).absoluteFilePath();
  if (source.isEmpty() || target.isEmpty() || !QFileInfo::exists(source)) {
    return false;
  }
  if (QFileInfo(source).absoluteFilePath() == target) {
    return true;
  }
  if (QFileInfo::exists(target) && !QFile::remove(target)) {
    return false;
  }
  return QFile::copy(source, target);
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

bool ChatBridge::clipboardHasMedia() const {
  const QMimeData *mime = QGuiApplication::clipboard()->mimeData();
  if (mime == nullptr) {
    return false;
  }
  if (mime->hasImage() || !QGuiApplication::clipboard()->image().isNull()) {
    return true;
  }
  if (!mime->hasUrls()) {
    return false;
  }
  const auto urls = mime->urls();
  for (const QUrl &url : urls) {
    if (url.isLocalFile() && QFileInfo::exists(url.toLocalFile())) {
      return true;
    }
  }
  return false;
}

bool ChatBridge::pasteClipboard() {
  if (session_id_.isEmpty()) {
    return false;
  }
  const QMimeData *mime = QGuiApplication::clipboard()->mimeData();
  if (mime == nullptr) {
    return false;
  }
  QImage image = qvariant_cast<QImage>(mime->imageData());
  if (image.isNull()) {
    image = QGuiApplication::clipboard()->image();
  }
  if (!image.isNull()) {
    const QString dir =
        QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    QDir().mkpath(dir);
    const QString path =
        QDir(dir).filePath(QStringLiteral("hp2p-paste-%1.png")
                               .arg(QDateTime::currentMSecsSinceEpoch()));
    if (!image.save(path, "PNG")) {
      setError(QStringLiteral("无法保存截图"));
      return false;
    }
    return sendFile(path);
  }
  if (!mime->hasUrls()) {
    return false;
  }
  bool sent = false;
  const auto urls = mime->urls();
  for (const QUrl &url : urls) {
    if (!url.isLocalFile()) {
      continue;
    }
    const QString local = url.toLocalFile();
    if (!QFileInfo::exists(local)) {
      continue;
    }
    if (sendFile(local)) {
      sent = true;
    }
  }
  return sent;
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

  audio_in_ = ReadSetting("call_audio_in");
  audio_out_ = ReadSetting("call_audio_out");
  video_in_ = ReadSetting("call_video_in");

  audio_inputs_.clear();
  audio_inputs_.push_back(DeviceItem({}, QStringLiteral("系统默认麦克风")));
  for (const auto &device : QMediaDevices::audioInputs()) {
    audio_inputs_.push_back(
        DeviceItem(QString::fromUtf8(device.id()), device.description()));
  }
  for (const auto &device : QMediaDevices::audioOutputs()) {
    audio_inputs_.push_back(DeviceItem(
        QStringLiteral("loopback:") + QString::fromUtf8(device.id()),
        QStringLiteral("内录：") + device.description()));
  }

  audio_outputs_.clear();
  audio_outputs_.push_back(DeviceItem({}, QStringLiteral("系统默认扬声器")));
  for (const auto &device : QMediaDevices::audioOutputs()) {
    audio_outputs_.push_back(
        DeviceItem(QString::fromUtf8(device.id()), device.description()));
  }

  video_inputs_.clear();
  video_inputs_.push_back(DeviceItem({}, QStringLiteral("系统默认摄像头")));
  for (const auto &device : QMediaDevices::videoInputs()) {
    video_inputs_.push_back(
        DeviceItem(QString::fromUtf8(device.id()), device.description()));
  }
  const auto screens = QGuiApplication::screens();
  if (screens.isEmpty()) {
    video_inputs_.push_back(
        DeviceItem(QStringLiteral("desktop:0"), QStringLiteral("桌面")));
  } else {
    for (int i = 0; i < screens.size(); ++i) {
      QString title = QStringLiteral("桌面");
      if (screens.size() > 1) {
        title = screens[i] == QGuiApplication::primaryScreen()
                    ? QStringLiteral("桌面（主屏）")
                    : QStringLiteral("桌面 ") + QString::number(i + 1);
      }
      video_inputs_.push_back(
          DeviceItem(QStringLiteral("desktop:") + QString::number(i), title));
    }
  }
  emit settingsChanged();
}

bool ChatBridge::saveSettings(const QString &name, bool block_stranger,
                              bool send_on_enter, const QString &adapter_ipv4,
                              const QString &audio_in, const QString &audio_out,
                              const QString &video_in) {
  if (ChatCoreSetAccountName(name.trimmed().toUtf8().constData()) != 0) {
    setError(coreError());
    return false;
  }
  ChatCoreSetAccountSetting("block_stranger_message",
                            block_stranger ? "1" : "0");
  ChatCoreSetAccountSetting("send_on_enter", send_on_enter ? "1" : "0");
  ChatCoreSetLanAdapter(adapter_ipv4.toUtf8().constData());
  ChatCoreSetAccountSetting("lan_adapter", adapter_ipv4.toUtf8().constData());
  ChatCoreSetAccountSetting("call_audio_in", audio_in.toUtf8().constData());
  ChatCoreSetAccountSetting("call_audio_out", audio_out.toUtf8().constData());
  ChatCoreSetAccountSetting("call_video_in", video_in.toUtf8().constData());
  display_name_ = name.trimmed().isEmpty() ? account_ : name.trimmed();
  emit displayNameChanged();
  loadSettings();
  setStatus({});
  return true;
}

QString ChatBridge::readLogs() {
  ChatCoreFlushLogs();
  char dir_buffer[1024] = {};
  if (ChatCoreGetDataDir(dir_buffer, static_cast<int>(sizeof(dir_buffer))) != 0) {
    return QStringLiteral("无法读取日志目录");
  }
  const QDir dir(Clip(dir_buffer, sizeof(dir_buffer)));
  if (!dir.exists()) {
    return QStringLiteral("无法读取日志目录");
  }

  auto files = dir.entryInfoList(QStringList{QStringLiteral("chat-core-*.log")},
                                 QDir::Files, QDir::NoSort);
  std::sort(files.begin(), files.end(),
            [](const QFileInfo &left, const QFileInfo &right) {
              return left.lastModified() > right.lastModified();
            });
  if (files.isEmpty()) {
    return QStringLiteral("暂无日志");
  }

  constexpr int kMaxBytes = 256 * 1024;
  int remaining = kMaxBytes;
  bool truncated = false;
  QStringList chunks;
  for (const auto &info : files) {
    if (remaining <= 0) {
      truncated = true;
      break;
    }
    QFile file(info.absoluteFilePath());
    if (!file.open(QIODevice::ReadOnly)) {
      continue;
    }
    QByteArray data = file.readAll();
    if (data.size() > remaining) {
      data = data.right(remaining);
      const int newline = data.indexOf('\n');
      if (newline >= 0 && newline + 1 < data.size()) {
        data = data.mid(newline + 1);
      }
      truncated = true;
      remaining = 0;
    } else {
      remaining -= data.size();
    }
    QString chunk = QStringLiteral("===== ") + info.fileName() +
                    QStringLiteral(" =====\n");
    chunk += QString::fromUtf8(data);
    if (!chunk.endsWith(QLatin1Char('\n'))) {
      chunk += QLatin1Char('\n');
    }
    chunks.prepend(chunk);
  }
  if (chunks.isEmpty()) {
    return QStringLiteral("暂无日志");
  }
  QString text;
  if (truncated) {
    text += QStringLiteral("日志较长，仅显示最近内容\n\n");
  }
  text += chunks.join(QString());
  return text;
}

QString ChatBridge::avatarText(const QString &title) const {
  const auto text = title.trimmed();
  if (text.isEmpty()) {
    return QStringLiteral("?");
  }
  return text.left(1);
}

bool ChatBridge::canCall() const {
  static const QRegularExpression kId(QStringLiteral("^[0-9]{6,12}$"));
  return logged_in_ && !session_id_.isEmpty() && kId.match(chat_obj_).hasMatch();
}

QString ChatBridge::jpegUrl(const QByteArray &jpeg) {
  if (jpeg.isEmpty()) {
    return {};
  }
  return QStringLiteral("data:image/jpeg;base64,") +
         QString::fromLatin1(jpeg.toBase64());
}

void ChatBridge::bindCallHandlers() {
  g_call_bridge = this;
  ChatCoreSetCallHandler(&NativeCall, this);
  ChatCoreSetStreamHandler(&NativeStream, this);
}

void ChatBridge::unbindCallHandlers() {
  ChatCoreSetCallHandler(nullptr, nullptr);
  ChatCoreSetStreamHandler(nullptr, nullptr);
  if (g_call_bridge == this) {
    g_call_bridge = nullptr;
  }
}

QString ChatBridge::peerTitle(const QString &account_id) {
  for (const auto &value : friends_) {
    const auto map = value.toMap();
    if (map.value(QStringLiteral("id")).toString() == account_id) {
      return map.value(QStringLiteral("title")).toString();
    }
  }
  return account_id;
}

void ChatBridge::startVoiceCall() { startOutgoingCall(false); }

void ChatBridge::startVideoCall() { startOutgoingCall(true); }

void ChatBridge::startOutgoingCall(bool video) {
  if (call_phase_ != CallPhase::Idle || !canCall()) {
    return;
  }
  call_session_id_ = session_id_;
  call_peer_id_ = chat_obj_;
  call_peer_title_ = chat_title_.isEmpty() ? chat_obj_ : chat_title_;
  call_id_ = QUuid::createUuid().toString(QUuid::Id128);
  call_media_ = video ? QStringLiteral("video") : QStringLiteral("audio");
  call_phase_ = CallPhase::Outgoing;
  call_visible_ = true;
  call_status_ = QStringLiteral("正在呼叫…");
  remote_video_url_.clear();
  local_video_url_.clear();
  emit callChanged();
  sendCallSignal(QStringLiteral("invite"));
  call_timer_.start(45000);
}

void ChatBridge::handleCallSignal(const QString &account_id,
                                  const QString &action, const QString &call_id,
                                  const QString &media) {
  const auto key = account_id + "|" + action + "|" + call_id;
  if (seen_call_signals_.contains(key)) {
    return;
  }
  seen_call_signals_.insert(key);
  if (call_phase_ == CallPhase::Idle) {
    if (action != QLatin1String("invite")) {
      return;
    }
    char buffer[32] = {};
    if (ChatCoreEnsureSession(account_id.toUtf8().constData(), buffer,
                              sizeof(buffer)) != 0) {
      return;
    }
    call_session_id_ = Clip(buffer, sizeof(buffer));
    call_peer_id_ = account_id;
    call_peer_title_ = peerTitle(account_id);
    call_id_ = call_id;
    call_media_ = media == QLatin1String("video") ? QStringLiteral("video")
                                                 : QStringLiteral("audio");
    call_phase_ = CallPhase::Incoming;
    call_visible_ = true;
    call_status_ = call_media_ == QLatin1String("video")
                       ? QStringLiteral("邀请你视频通话")
                       : QStringLiteral("邀请你语音通话");
    emit callChanged();
    call_timer_.start(45000);
    return;
  }
  if (call_peer_id_ != account_id || call_id_ != call_id) {
    if (action == QLatin1String("invite")) {
      replyBusy(account_id, call_id, media);
    }
    return;
  }
  if (action == QLatin1String("accept") &&
      call_phase_ == CallPhase::Outgoing) {
    beginActiveCall();
    return;
  }
  if (action == QLatin1String("reject")) {
    endCall(false, QStringLiteral("对方已拒绝"));
    return;
  }
  if (action == QLatin1String("busy")) {
    endCall(false, QStringLiteral("对方忙线中"));
    return;
  }
  if (action == QLatin1String("hangup")) {
    endCall(false, QStringLiteral("通话已结束"));
  }
}

void ChatBridge::handleRemoteStream(const QString &account_id, int kind,
                                    const QByteArray &data) {
  if (call_phase_ != CallPhase::Active || call_peer_id_ != account_id) {
    return;
  }
  if (kind == CallEngine::kAudioKind) {
    if (call_engine_) {
      call_engine_->pushRemoteAudio(data);
    }
    return;
  }
  if (kind != CallEngine::kVideoKind || data.size() < 3) {
    return;
  }
  remote_video_url_ = jpegUrl(data);
  emit callChanged();
}

void ChatBridge::acceptCall() {
  if (call_phase_ != CallPhase::Incoming) {
    return;
  }
  sendCallSignal(QStringLiteral("accept"));
  beginActiveCall();
}

void ChatBridge::rejectCall() {
  if (call_phase_ != CallPhase::Incoming) {
    return;
  }
  endCall(true, QStringLiteral("已拒绝"), QStringLiteral("reject"));
}

void ChatBridge::hangupCall() { endCall(true, QStringLiteral("通话已结束")); }

void ChatBridge::beginActiveCall() {
  if (call_peer_id_.isEmpty() || call_phase_ == CallPhase::Active) {
    return;
  }
  call_phase_ = CallPhase::Active;
  call_timer_.stop();
  call_status_ = call_media_ == QLatin1String("video")
                     ? QStringLiteral("视频通话中")
                     : QStringLiteral("语音通话中");
  emit callChanged();
  call_engine_ = std::make_unique<CallEngine>(this);
  connect(call_engine_.get(), &CallEngine::localJpeg, this,
          [this](const QByteArray &jpeg) {
            local_video_url_ = jpegUrl(jpeg);
            emit callChanged();
          });
  connect(call_engine_.get(), &CallEngine::failed, this,
          [this](const QString &error) { endCall(true, error); });
  if (!call_engine_->start(call_peer_id_, callVideo(), audio_in_, audio_out_,
                           video_in_)) {
    endCall(true, QStringLiteral("无法开始通话"));
  }
}

void ChatBridge::endCall(bool notify_peer, const QString &status,
                         const QString &action) {
  call_timer_.stop();
  if (notify_peer && call_phase_ != CallPhase::Idle) {
    sendCallSignal(action);
  }
  if (call_engine_) {
    call_engine_->stop();
    call_engine_.reset();
  }
  call_phase_ = CallPhase::Idle;
  call_session_id_.clear();
  call_peer_id_.clear();
  call_id_.clear();
  remote_video_url_.clear();
  local_video_url_.clear();
  if (status.isEmpty()) {
    call_visible_ = false;
    call_status_.clear();
    emit callChanged();
    return;
  }
  call_status_ = status;
  call_visible_ = true;
  emit callChanged();
  hideCallLater();
}

void ChatBridge::hideCallLater() { call_hide_timer_.start(2000); }

void ChatBridge::sendCallSignal(const QString &action) {
  if (call_session_id_.isEmpty() || call_id_.isEmpty()) {
    return;
  }
  ChatCoreSendCallSignal(call_session_id_.toUtf8().constData(),
                         action.toUtf8().constData(),
                         call_id_.toUtf8().constData(),
                         call_media_.toUtf8().constData());
}

void ChatBridge::replyBusy(const QString &account_id, const QString &call_id,
                           const QString &media) {
  char buffer[32] = {};
  if (ChatCoreEnsureSession(account_id.toUtf8().constData(), buffer,
                            sizeof(buffer)) != 0) {
    return;
  }
  ChatCoreSendCallSignal(buffer, "busy", call_id.toUtf8().constData(),
                         media == QLatin1String("video") ? "video" : "audio");
}
