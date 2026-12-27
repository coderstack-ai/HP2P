#include "chat_bridge.h"
#include "client-app-chat-core-export.h"

#include <QAbstractNativeEventFilter>
#include <QApplication>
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
#include <QUrl>
#include <QtMath>

#include <cstdlib>

#if defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <dwmapi.h>
#include <windows.h>
#endif

#if defined(Q_OS_WIN)
class DesktopRoundCorners : public QObject, public QAbstractNativeEventFilter {
public:
  explicit DesktopRoundCorners(QQuickWindow *window) : window_(window) {
    qApp->installNativeEventFilter(this);
    apply();
  }

  ~DesktopRoundCorners() override { qApp->removeNativeEventFilter(this); }

  bool nativeEventFilter(const QByteArray &event_type, void *message,
                         qintptr *result) override {
    Q_UNUSED(result);
    if (busy_ || window_ == nullptr || message == nullptr) {
      return false;
    }
    if (event_type != "windows_generic_MSG" &&
        event_type != "windows_dispatcher_MSG") {
      return false;
    }
    MSG *msg = static_cast<MSG *>(message);
    const HWND hwnd = nativeHandle();
    if (hwnd == nullptr || msg->hwnd != hwnd) {
      return false;
    }
    if (msg->message == WM_WINDOWPOSCHANGING) {
      const auto *pos = reinterpret_cast<WINDOWPOS *>(msg->lParam);
      if (pos != nullptr &&
          ((pos->flags & SWP_NOSIZE) == 0 || (pos->flags & SWP_NOMOVE) == 0)) {
        busy_ = true;
        SetWindowRgn(hwnd, nullptr, FALSE);
        busy_ = false;
      }
    } else if (msg->message == WM_WINDOWPOSCHANGED ||
               msg->message == WM_DPICHANGED) {
      apply();
    }
    return false;
  }

private:
  HWND nativeHandle() const {
    return window_ == nullptr ? nullptr
                              : reinterpret_cast<HWND>(window_->winId());
  }

  void apply() {
    const HWND hwnd = nativeHandle();
    if (hwnd == nullptr) {
      return;
    }
    RECT client{};
    GetClientRect(hwnd, &client);
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;
    if (width <= 0 || height <= 0) {
      return;
    }
    busy_ = true;
    const UINT dpi = GetDpiForWindow(hwnd);
    const qreal scale = dpi == 0 ? window_->devicePixelRatio() : dpi / 96.0;
    const int radius = qRound(25 * scale);
    const COLORREF border = RGB(0xF5, 0xF5, 0xF7);
    DwmSetWindowAttribute(hwnd, 34, &border, sizeof(border));
    HRGN region =
        CreateRoundRectRgn(0, 0, width + 1, height + 1, radius * 2, radius * 2);
    if (region != nullptr) {
      SetWindowRgn(hwnd, region, TRUE);
    }
    window_->update();
    busy_ = false;
  }

  QQuickWindow *window_ = nullptr;
  bool busy_ = false;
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
#if defined(Q_OS_WIN)
  DesktopRoundCorners *round_corners = nullptr;
  if (!chat.mobile()) {
    auto *window =
        qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    if (window != nullptr) {
      round_corners = new DesktopRoundCorners(window);
    }
  }
#endif
  QObject::connect(&app, &QGuiApplication::lastWindowClosed, &chat,
                   &ChatBridge::quit);
  const int rc = app.exec();
#if defined(Q_OS_WIN)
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
