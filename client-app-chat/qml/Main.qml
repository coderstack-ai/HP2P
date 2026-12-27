import QtQuick
import QtQuick.Controls
import QtQuick.Window

ApplicationWindow {
    id: window
    visible: true
    width: Chat.mobile ? 390 : (Chat.loggedIn ? 1100 : 640)
    height: Chat.mobile ? 844 : (Chat.loggedIn ? 720 : 480)
    minimumWidth: Chat.mobile ? 320 : 640
    minimumHeight: Chat.mobile ? 480 : 480
    title: Chat.loggedIn ? "HP2PChat" : "登录"
    color: "#F5F5F7"
    flags: Chat.mobile ? Qt.Window : (Qt.Window | Qt.FramelessWindowHint)

    onClosing: function(close) {
        if (Chat.loggedIn && !Chat.mobile) {
            close.accepted = false
            Chat.hideToTray()
            return
        }
        close.accepted = true
        Chat.quit()
    }

    Loader {
        id: pageLoader
        anchors.fill: parent
        source: {
            if (!Chat.loggedIn) {
                return Chat.mobile ? Qt.resolvedUrl("mobile/MobileLoginPage.qml")
                                   : Qt.resolvedUrl("desktop/DesktopLoginPage.qml")
            }
            return Chat.mobile ? Qt.resolvedUrl("mobile/MobileHomePage.qml")
                               : Qt.resolvedUrl("desktop/DesktopHomePage.qml")
        }
    }

    CallOverlay {
        anchors.fill: parent
        z: 10
    }

    Connections {
        target: Chat
        function onLoggedInChanged() {
            if (Chat.mobile) {
                return
            }
            window.width = Chat.loggedIn ? 1100 : 640
            window.height = Chat.loggedIn ? 720 : 480
            window.x = Screen.virtualX + (Screen.width - window.width) / 2
            window.y = Screen.virtualY + (Screen.height - window.height) / 2
        }
    }
}
