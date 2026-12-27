#ifndef HP2P_CHAT_BRIDGE_H_
#define HP2P_CHAT_BRIDGE_H_

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>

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
  Q_PROPERTY(QVariantList friends READ friends NOTIFY friendsChanged)

public:
  explicit ChatBridge(QObject *parent = nullptr);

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
  QVariantList friends() const { return friends_; }

  void setNav(const QString &nav);
  void setSearch(const QString &search);

  Q_INVOKABLE bool init();
  Q_INVOKABLE void login(const QString &server, const QString &account);
  Q_INVOKABLE void logout();
  Q_INVOKABLE void quit();
  Q_INVOKABLE void refresh();
  Q_INVOKABLE void openItem(const QString &id, const QString &title);
  Q_INVOKABLE void openChatByObj(const QString &obj, const QString &title);
  Q_INVOKABLE void closeChat();
  Q_INVOKABLE bool sendText(const QString &body);
  Q_INVOKABLE bool sendFile(const QString &path);
  Q_INVOKABLE bool addFriend(const QString &friend_id, const QString &remark);
  Q_INVOKABLE bool setRemark(const QString &friend_id, const QString &remark);
  Q_INVOKABLE bool deleteFriend(const QString &friend_id);
  Q_INVOKABLE bool isFriend(const QString &friend_id);
  Q_INVOKABLE bool createGroup(const QStringList &member_ids);
  Q_INVOKABLE bool setGroupTitle(const QString &group_id, const QString &title);
  Q_INVOKABLE bool deleteGroup(const QString &group_id);
  Q_INVOKABLE bool saveSettings(const QString &name, bool block_stranger,
                                bool send_on_enter, const QString &adapter_ipv4);
  Q_INVOKABLE QString avatarText(const QString &title) const;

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

  bool logged_in_ = false;
  bool logging_in_ = false;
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
  QVariantList friends_;
  QTimer refresh_timer_;
};

#endif
