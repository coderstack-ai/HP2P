import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window

Item {
    id: root

    Rectangle {
        anchors.fill: parent
        color: "#F5F5F7"
    }

    MouseArea {
        anchors.fill: parent
        onPressed: Window.window.startSystemMove()
    }

    ColumnLayout {
        width: 480
        anchors.centerIn: parent
        spacing: 0

        Label {
            text: "登录"
            font.pixelSize: 34
            font.weight: Font.DemiBold
            color: "#1D1D1F"
            Layout.alignment: Qt.AlignHCenter
            Layout.bottomMargin: 36
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.bottomMargin: 28
            spacing: 12

            Item {
                Layout.preferredWidth: 66
                Layout.preferredHeight: 44
                Label { text: "服"; font.pixelSize: 22; color: "#1D1D1F"; anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter }
                Label { text: "务"; font.pixelSize: 22; color: "#1D1D1F"; anchors.horizontalCenter: parent.horizontalCenter; anchors.verticalCenter: parent.verticalCenter }
                Label { text: "器"; font.pixelSize: 22; color: "#1D1D1F"; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter }
            }

            ComboBox {
                id: serverBox
                editable: true
                Layout.fillWidth: true
                Layout.preferredHeight: 44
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
                    rightPadding: serverBox.indicator.width + 8
                    text: serverBox.editText
                    placeholderText: "域名或 IP@域名"
                    font: serverBox.font
                    color: "#1D1D1F"
                    verticalAlignment: Text.AlignVCenter
                    background: Item {}
                    onTextEdited: serverBox.editText = text
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.bottomMargin: 40
            spacing: 12

            Item {
                Layout.preferredWidth: 66
                Layout.preferredHeight: 44
                Label { text: "账"; font.pixelSize: 22; color: "#1D1D1F"; anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter }
                Label { text: "户"; font.pixelSize: 22; color: "#1D1D1F"; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter }
            }

            ComboBox {
                id: accountBox
                editable: true
                Layout.fillWidth: true
                Layout.preferredHeight: 44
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
                    rightPadding: accountBox.indicator.width + 8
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
        }

        Button {
            id: loginButton
            text: Chat.loggingIn ? "正在登录" : "登陆"
            enabled: !Chat.loggingIn
            hoverEnabled: true
            Layout.fillWidth: true
            Layout.preferredHeight: 48
            font.pixelSize: 22
            onClicked: Chat.login(serverBox.editText, accountBox.editText)
            background: Rectangle {
                radius: 10
                color: !loginButton.enabled ? "#F5F5F7" : (loginButton.down ? "#E5E5EA" : (loginButton.hovered ? "#EBEBF0" : "white"))
                border.color: loginButton.hovered && loginButton.enabled ? "#B8B8BE" : "#D2D2D7"
                border.width: 1
            }
            contentItem: Label {
                text: loginButton.text
                font: loginButton.font
                color: "#1D1D1F"
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
        }

        Button {
            id: quitButton
            text: "退出"
            hoverEnabled: true
            Layout.fillWidth: true
            Layout.preferredHeight: 48
            Layout.topMargin: 12
            font.pixelSize: 22
            onClicked: Chat.quit()
            background: Rectangle {
                radius: 10
                color: quitButton.down ? "#E5E5EA" : (quitButton.hovered ? "#EBEBF0" : "white")
                border.color: quitButton.hovered ? "#B8B8BE" : "#D2D2D7"
                border.width: 1
            }
            contentItem: Label {
                text: quitButton.text
                font: quitButton.font
                color: "#1D1D1F"
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
        }

        Label {
            text: Chat.status
            Layout.fillWidth: true
            Layout.topMargin: 16
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            font.pixelSize: 14
            color: "#6E6E73"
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
