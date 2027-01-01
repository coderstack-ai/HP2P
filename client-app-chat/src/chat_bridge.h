#ifndef HP2P_CHAT_BRIDGE_H_
#define HP2P_CHAT_BRIDGE_H_

#include "call_engine.h"

#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>

class QMenu;
class QSystemTrayIcon;

#include <memory>
#include <thread>

class ChatBridge : public QObject {
  Q_OBJECT

  Q_PROPERTY(bool mobile READ mobile CONSTANT)
  Q_PROPERTY(bool loggedIn READ loggedIn NOTIFY loggedInChanged)
  Q_PROPERTY(bool loggingIn READ loggingIn NOTIFY loggingInChanged)
  Q_PROPERTY(QString account READ account NOTIFY accountChanged)
  Q_PROPERTY(QString displayName READ displayName NOTIFY displayNameChanged)
  Q_PROPERTY(QString status READ status NOTIFY statusChanged)
  Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)
  Q_PROPERTY(QStringList servers READ servers NOTIFY historyChanged)
  Q_PROPERTY(QStringList accounts READ accounts NOTIFY historyChanged)
  Q_PROPERTY(QString nav READ nav WRITE setNav NOTIFY navChanged)
  Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY searchChanged)
  Q_PROPERTY(QVariantList items READ items NOTIFY itemsChanged)
  Q_PROPERTY(QString sessionId READ sessionId NOTIFY chatChanged)
  Q_PROPERTY(QString chatTitle READ chatTitle NOTIFY chatChanged)
  Q_PROPERTY(QString chatObj READ chatObj NOTIFY chatChanged)
  Q_PROPERTY(QVariantList messages READ messages NOTIFY messagesChanged)
  Q_PROPERTY(bool sendOnEnter READ sendOnEnter NOTIFY settingsChanged)
  Q_PROPERTY(bool blockStranger READ blockStranger NOTIFY settingsChanged)
  Q_PROPERTY(QVariantList adapters READ adapters NOTIFY settingsChanged)
  Q_PROPERTY(QString lanAdapter READ lanAdapter NOTIFY settingsChanged)
  Q_PROPERTY(QVariantList audioInputs READ audioInputs NOTIFY settingsChanged)
  Q_PROPERTY(QVariantList audioOutputs READ audioOutputs NOTIFY settingsChanged)
  Q_PROPERTY(QVariantList videoInputs READ videoInputs NOTIFY settingsChanged)
  Q_PROPERTY(QString audioIn READ audioIn NOTIFY settingsChanged)
  Q_PROPERTY(QString audioOut READ audioOut NOTIFY settingsChanged)
  Q_PROPERTY(QString videoIn READ videoIn NOTIFY settingsChanged)
  Q_PROPERTY(QVariantList friends READ friends NOTIFY friendsChanged)
  Q_PROPERTY(bool canCall READ canCall NOTIFY chatChanged)
  Q_PROPERTY(bool callVisible READ callVisible NOTIFY callChanged)
  Q_PROPERTY(bool callLive READ callLive NOTIFY callChanged)
  Q_PROPERTY(bool callIncoming READ callIncoming NOTIFY callChanged)
  Q_PROPERTY(bool callVideo READ callVideo NOTIFY callChanged)
  Q_PROPERTY(QString callStatus READ callStatus NOTIFY callChanged)
  Q_PROPERTY(QString callPeerTitle READ callPeerTitle NOTIFY callChanged)
  Q_PROPERTY(QString remoteVideoUrl READ remoteVideoUrl NOTIFY callChanged)
  Q_PROPERTY(QString localVideoUrl READ localVideoUrl NOTIFY callChanged)

public:
  explicit ChatBridge(QObject *parent = nullptr);
  ~ChatBridge() override;

  bool mobile() const;
  bool loggedIn() const { return logged_in_; }
  bool loggingIn() const { return logging_in_; }
  QString account() const { return account_; }
  QString displayName() const { return display_name_; }
  QString status() const { return status_; }
  QString lastError() const { return last_error_; }
  QStringList servers() const { return servers_; }
  QStringList accounts() const { return accounts_; }
  QString nav() const { return nav_; }
  QString search() const { return search_; }
  QVariantList items() const { return items_; }
  QString sessionId() const { return session_id_; }
  QString chatTitle() const { return chat_title_; }
  QString chatObj() const { return chat_obj_; }
  QVariantList messages() const { return messages_; }
  bool sendOnEnter() const { return send_on_enter_; }
  bool blockStranger() const { return block_stranger_; }
  QVariantList adapters() const { return adapters_; }
  QString lanAdapter() const { return lan_adapter_; }
  QVariantList audioInputs() const { return audio_inputs_; }
  QVariantList audioOutputs() const { return audio_outputs_; }
  QVariantList videoInputs() const { return video_inputs_; }
  QString audioIn() const { return audio_in_; }
  QString audioOut() const { return audio_out_; }
  QString videoIn() const { return video_in_; }
  QVariantList friends() const { return friends_; }
  bool canCall() const;
  bool callVisible() const { return call_visible_; }
  bool callLive() const { return call_phase_ != CallPhase::Idle; }
  bool callIncoming() const { return call_phase_ == CallPhase::Incoming; }
  bool callVideo() const { return call_media_ == QLatin1String("video"); }
  QString callStatus() const { return call_status_; }
  QString callPeerTitle() const { return call_peer_title_; }
  QString remoteVideoUrl() const { return remote_video_url_; }
  QString localVideoUrl() const { return local_video_url_; }

  void setNav(const QString &nav);
  void setSearch(const QString &search);

  Q_INVOKABLE bool init();
  Q_INVOKABLE void login(const QString &server, const QString &account);
  Q_INVOKABLE void logout();
  Q_INVOKABLE void hideToTray();
  Q_INVOKABLE void restoreFromTray();
  Q_INVOKABLE void quit();
  Q_INVOKABLE void refresh();
  Q_INVOKABLE void refreshSettings();
  Q_INVOKABLE void openItem(const QString &id, const QString &title);
  Q_INVOKABLE void openChatByObj(const QString &obj, const QString &title);
  Q_INVOKABLE void closeChat();
  Q_INVOKABLE bool sendText(const QString &body);
  Q_INVOKABLE bool sendFile(const QString &path);
  Q_INVOKABLE bool clipboardHasMedia() const;
  Q_INVOKABLE bool pasteClipboard();
  Q_INVOKABLE bool openMedia(const QString &url);
  Q_INVOKABLE bool openMediaFolder(const QString &url);
  Q_INVOKABLE QString mediaFileName(const QString &url) const;
  Q_INVOKABLE QString mediaSaveUrl(const QString &url) const;
  Q_INVOKABLE bool saveMedia(const QString &url, const QString &dest);
  Q_INVOKABLE bool addFriend(const QString &friend_id, const QString &remark);
  Q_INVOKABLE bool setRemark(const QString &friend_id, const QString &remark);
  Q_INVOKABLE bool deleteFriend(const QString &friend_id);
  Q_INVOKABLE bool isFriend(const QString &friend_id);
  Q_INVOKABLE bool createGroup(const QStringList &member_ids);
  Q_INVOKABLE bool setGroupTitle(const QString &group_id, const QString &title);
  Q_INVOKABLE bool deleteGroup(const QString &group_id);
  Q_INVOKABLE bool saveSettings(const QString &name, bool block_stranger,
                                bool send_on_enter, const QString &adapter_ipv4,
                                const QString &audio_in, const QString &audio_out,
                                const QString &video_in);
  Q_INVOKABLE QString readLogs();
  Q_INVOKABLE QString avatarText(const QString &title) const;
  Q_INVOKABLE void startVoiceCall();
  Q_INVOKABLE void startVideoCall();
  Q_INVOKABLE void acceptCall();
  Q_INVOKABLE void rejectCall();
  Q_INVOKABLE void hangupCall();
  void handleCallSignal(const QString &account_id, const QString &action,
                        const QString &call_id, const QString &media);
  void handleRemoteStream(const QString &account_id, int kind,
                          const QByteArray &data);

signals:
  void loggedInChanged();
  void loggingInChanged();
  void accountChanged();
  void displayNameChanged();
  void statusChanged();
  void lastErrorChanged();
  void historyChanged();
  void navChanged();
  void searchChanged();
  void itemsChanged();
  void chatChanged();
  void messagesChanged();
  void settingsChanged();
  void friendsChanged();
  void callChanged();

private:
  void setStatus(const QString &text);
  void setError(const QString &text);
  void loadHistory();
  void loadSettings();
  void refreshItems();
  void refreshMessages();
  void refreshFriends();
  void finishLogin(int rc, const QString &account);
  QString coreError() const;
  void bindCallHandlers();
  void unbindCallHandlers();
  void startOutgoingCall(bool video);
  void beginActiveCall();
  void endCall(bool notify_peer, const QString &status,
               const QString &action = QStringLiteral("hangup"));
  void hideCallLater();
  void ensureTray();
  void showTrayMenu();
  void setMainWindowVisible(bool visible);
  void sendCallSignal(const QString &action);
  void replyBusy(const QString &account_id, const QString &call_id,
                 const QString &media);
  QString peerTitle(const QString &account_id);
  static QString jpegUrl(const QByteArray &jpeg);

  enum class CallPhase { Idle, Outgoing, Incoming, Active };

  bool logged_in_ = false;
  bool logging_in_ = false;
  bool quitting_ = false;
  QSystemTrayIcon *tray_ = nullptr;
  QMenu *tray_menu_ = nullptr;
  bool send_on_enter_ = true;
  bool block_stranger_ = false;
  QString account_;
  QString display_name_;
  QString status_;
  QString last_error_;
  QStringList servers_;
  QStringList accounts_;
  QString nav_ = QStringLiteral("chats");
  QString search_;
  QVariantList items_;
  QString session_id_;
  QString chat_title_;
  QString chat_obj_;
  QVariantList messages_;
  QVariantList adapters_;
  QString lan_adapter_;
  QVariantList audio_inputs_;
  QVariantList audio_outputs_;
  QVariantList video_inputs_;
  QString audio_in_;
  QString audio_out_;
  QString video_in_;
  QVariantList friends_;
  QTimer refresh_timer_;
  QTimer call_timer_;
  QTimer call_hide_timer_;
  std::unique_ptr<CallEngine> call_engine_;
  std::thread login_thread_;
  QSet<QString> seen_call_signals_;
  CallPhase call_phase_ = CallPhase::Idle;
  bool call_visible_ = false;
  QString call_session_id_;
  QString call_peer_id_;
  QString call_peer_title_;
  QString call_id_;
  QString call_media_ = QStringLiteral("audio");
  QString call_status_;
  QString remote_video_url_;
  QString local_video_url_;
};

#endif
