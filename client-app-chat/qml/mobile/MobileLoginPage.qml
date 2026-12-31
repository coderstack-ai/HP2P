import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    Rectangle {
        anchors.fill: parent
        color: "#F5F5F7"
    }

    Flickable {
        anchors.fill: parent
        contentHeight: column.implicitHeight + 48
        clip: true

        ColumnLayout {
            id: column
            width: parent.width - 40
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.top
            anchors.topMargin: 72
            spacing: 16

            Label {
                text: "登录"
                font.pixelSize: 32
                font.weight: Font.DemiBold
                color: "#1D1D1F"
                Layout.alignment: Qt.AlignHCenter
                Layout.bottomMargin: 20
            }

            Label { text: "服务器"; font.pixelSize: 14; color: "#6E6E73" }
            ComboBox {
                id: serverBox
                editable: true
                Layout.fillWidth: true
                Layout.preferredHeight: 48
                font.pixelSize: 18
                model: Chat.servers
                Component.onCompleted: {
                    if (Chat.servers.length > 0) {
                        editText = Chat.servers[0]
                    }
                }
                background: Rectangle {
                    radius: 10
                    color: "white"
                    border.color: "#D2D2D7"
                    border.width: 1
                }
                contentItem: TextField {
                    leftPadding: 12
                    text: serverBox.editText
                    placeholderText: "域名或 IP@域名"
                    font: serverBox.font
                    color: "#1D1D1F"
                    verticalAlignment: Text.AlignVCenter
                    background: Item {}
                    onTextEdited: serverBox.editText = text
                }
            }

            Label { text: "账户"; font.pixelSize: 14; color: "#6E6E73" }
            ComboBox {
                id: accountBox
                editable: true
                Layout.fillWidth: true
                Layout.preferredHeight: 48
                font.pixelSize: 18
                model: Chat.accounts
                Component.onCompleted: {
                    if (Chat.accounts.length > 0) {
                        editText = Chat.accounts[0]
                    }
                }
                background: Rectangle {
                    radius: 10
                    color: "white"
                    border.color: "#D2D2D7"
                    border.width: 1
                }
                contentItem: TextField {
                    leftPadding: 12
                    text: accountBox.editText
                    placeholderText: "6到12位数字"
                    font: accountBox.font
                    color: "#1D1D1F"
                    inputMethodHints: Qt.ImhDigitsOnly
                    verticalAlignment: Text.AlignVCenter
                    background: Item {}
                    onTextEdited: accountBox.editText = text
                    Keys.onReturnPressed: Chat.login(serverBox.editText, accountBox.editText)
                }
            }

            Button {
                id: loginButton
                text: Chat.loggingIn ? "正在登录" : "登陆"
                enabled: !Chat.loggingIn
                hoverEnabled: true
                Layout.fillWidth: true
                Layout.preferredHeight: 48
                Layout.topMargin: 12
                font.pixelSize: 20
                onClicked: Chat.login(serverBox.editText, accountBox.editText)
                background: Rectangle {
                    radius: 10
                    color: !loginButton.enabled ? "#8FDBB0" : (loginButton.down ? "#05964C" : (loginButton.hovered ? "#06AD56" : "#07C160"))
                }
                contentItem: Label {
                    text: loginButton.text
                    font: loginButton.font
                    color: "white"
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }

            Label {
                text: Chat.status
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                font.pixelSize: 14
                color: "#6E6E73"
            }
        }
    }

    Connections {
        target: Chat
        function onHistoryChanged() {
            if (serverBox.editText.length === 0 && Chat.servers.length > 0) {
                serverBox.editText = Chat.servers[0]
            }
            if (accountBox.editText.length === 0 && Chat.accounts.length > 0) {
                accountBox.editText = Chat.accounts[0]
            }
        }
    }
}
