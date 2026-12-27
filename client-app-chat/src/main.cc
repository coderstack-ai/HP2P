#include "chat_bridge.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlError>
#include <QQuickStyle>
#include <QUrl>

int main(int argc, char *argv[]) {
  QGuiApplication app(argc, argv);
  QGuiApplication::setApplicationName(QStringLiteral("HP2PChat"));
  QGuiApplication::setOrganizationName(QStringLiteral("HP2P"));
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
    return -1;
  }
  return app.exec();
}
