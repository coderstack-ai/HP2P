#include "chat_bridge.h"
#include "client-app-chat-core-export.h"

#include <QApplication>
#include <QBitmap>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlError>
#include <QQuickStyle>
#include <QColor>
#include <QFont>
#include <QIcon>
#include <QPainter>
#include <QPixmap>
#include <QQuickWindow>
#include <QRegion>
#include <QScreen>
#include <QUrl>
#include <QWindow>
#include <QtMath>

#include <cstdlib>

#if defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <dwmapi.h>
#include <windows.h>
#endif

#if defined(Q_OS_WIN) || (defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID))
class DesktopRoundCorners : public QObject {
public:
  explicit DesktopRoundCorners(QQuickWindow *window)
      : window_(window) {
    apply();
    connect(window_, &QWindow::widthChanged, this, [this] { apply(); });
    connect(window_, &QWindow::heightChanged, this, [this] { apply(); });
    connect(window_, &QWindow::screenChanged, this, [this](QScreen *) { apply(); });
    connect(window_, &QWindow::visibleChanged, this, [this](bool) { apply(); });
  }

private:
  void apply() {
    if (window_ == nullptr) {
      return;
    }
    const int width = window_->width();
    const int height = window_->height();
    if (width <= 0 || height <= 0) {
      return;
    }
#if defined(Q_OS_WIN)
    const HWND hwnd = reinterpret_cast<HWND>(window_->winId());
    if (hwnd != nullptr) {
      const COLORREF border = RGB(0xF5, 0xF5, 0xF7);
      DwmSetWindowAttribute(hwnd, 34, &border, sizeof(border));
    }
#endif
    constexpr int radius = 25;
    QBitmap bitmap(width, height);
    bitmap.fill(Qt::color0);
    QPainter painter(&bitmap);
    painter.setPen(Qt::NoPen);
    painter.setBrush(Qt::color1);
    painter.drawRoundedRect(0, 0, width, height, radius, radius);
    painter.end();
    window_->setMask(QRegion(bitmap));
  }

  QQuickWindow *window_ = nullptr;
};
#endif

int main(int argc, char *argv[]) {
  QApplication app(argc, argv);
  QApplication::setApplicationName(QStringLiteral("HP2PChat"));
  QApplication::setOrganizationName(QStringLiteral("HP2P"));
  QApplication::setQuitOnLastWindowClosed(false);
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
  QPixmap pixmap(64, 64);
  pixmap.fill(Qt::transparent);
  {
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(QStringLiteral("#07C160")));
    painter.drawRoundedRect(0, 0, 64, 64, 12, 12);
    painter.setPen(Qt::white);
    QFont font = painter.font();
    font.setPixelSize(36);
    font.setBold(true);
    painter.setFont(font);
    painter.drawText(pixmap.rect(), Qt::AlignCenter, QStringLiteral("H"));
  }
  const QIcon app_icon(pixmap);
  app.setWindowIcon(app_icon);
  if (auto *icon_window =
          qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst())) {
    icon_window->setIcon(app_icon);
  }
#if defined(Q_OS_WIN) || (defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID))
  DesktopRoundCorners *round_corners = nullptr;
  if (!chat.mobile()) {
    auto *window =
        qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    if (window != nullptr) {
      round_corners = new DesktopRoundCorners(window);
    }
  }
#endif
  QObject::connect(&app, &QGuiApplication::lastWindowClosed, &chat, [&chat] {
    if (chat.loggedIn() && !chat.mobile()) {
      return;
    }
    chat.quit();
  });
  const int rc = app.exec();
#if defined(Q_OS_WIN) || (defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID))
  delete round_corners;
#endif
  chat.quit();
  ChatCoreShutdown();
#if defined(Q_OS_WIN)
  ::TerminateProcess(::GetCurrentProcess(), static_cast<UINT>(rc));
  return rc;
#else
  std::_Exit(rc);
#endif
}
