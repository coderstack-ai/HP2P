#include "chat_bridge.h"
#include "client-app-chat-core-export.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlError>
#include <QQuickStyle>
#include <QUrl>

#include <cstdlib>

#if defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

int main(int argc, char *argv[]) {
  QGuiApplication app(argc, argv);
  QGuiApplication::setApplicationName(QStringLiteral("HP2PChat"));
  QGuiApplication::setOrganizationName(QStringLiteral("HP2P"));
  QGuiApplication::setQuitOnLastWindowClosed(true);
  QQuickStyle::setStyle(QStringLiteral("Basic"));

  ChatBridge chat;
  chat.init();

  QQmlApplicationEngine engine;
  engine.rootContext()->setContextProperty(QStringLiteral("Chat"), &chat);
  QObject::connect(
      &engine, &QQmlApplicationEngine::warnings, &app,
      [](const QList<QQmlError> &warnings) {
        for (const auto &warning : warnings) {
          qWarning("%s", qPrintable(warning.toString()));
        }
      });
  QObject::connect(
      &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
      [] { QCoreApplication::exit(-1); }, Qt::QueuedConnection);
  engine.loadFromModule("Hp2pChat", "Main");
  if (engine.rootObjects().isEmpty()) {
    engine.load(QUrl(QStringLiteral("qrc:/Hp2pChat/qml/Main.qml")));
  }
  if (engine.rootObjects().isEmpty()) {
    ChatCoreShutdown();
    return -1;
  }
  QObject::connect(&app, &QGuiApplication::lastWindowClosed, &chat,
                   &ChatBridge::quit);
  const int rc = app.exec();
  chat.quit();
  ChatCoreShutdown();
#if defined(Q_OS_WIN)
  ::TerminateProcess(::GetCurrentProcess(), static_cast<UINT>(rc));
#else
  std::_Exit(rc);
#endif
}
