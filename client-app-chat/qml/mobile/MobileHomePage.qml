import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

Item {
    id: root
    property var selected: null
    property string overlay: ""
    property var groupPicked: ({})

    function sendCurrent() {
        const body = inputBox.text
        if (body.trim().length === 0) {
            return
        }
        Chat.sendText(body)
        inputBox.clear()
        Qt.callLater(function() { inputBox.clear() })
    }

    FileDialog {
        id: fileDialog
        title: "选择文件"
        onAccepted: Chat.sendFile(selectedFile)
    }

    Rectangle { anchors.fill: parent; color: "#F5F5F5" }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        visible: Chat.sessionId.length === 0

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 52
            color: "#EDEDED"
            Label {
                anchors.centerIn: parent
                text: Chat.nav === "contacts" ? "通讯录" : Chat.nav === "groups" ? "群组" : Chat.nav === "lan" ? "局域网" : Chat.nav === "settings" ? "设置" : "聊天"
                font.pixelSize: 17
                font.weight: Font.DemiBold
                color: "#191919"
            }
            Button {
                visible: Chat.nav !== "settings"
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                text: "+"
                onClicked: root.overlay = Chat.nav === "groups" ? "group" : "friend"
                background: Item {}
            }
        }

        TextField {
            visible: Chat.nav !== "settings"
            Layout.fillWidth: true
            Layout.leftMargin: 12
            Layout.rightMargin: 12
            Layout.topMargin: 8
            Layout.preferredHeight: 36
            placeholderText: "搜索"
            background: Rectangle { radius: 6; color: "#E5E5E5" }
            onTextChanged: Chat.search = text
        }

        ListView {
            visible: Chat.nav !== "settings"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: Chat.items
            delegate: ItemDelegate {
                width: ListView.view.width
                height: 64
                onClicked: {
                    root.selected = modelData
                    if (Chat.nav === "chats") {
                        Chat.openItem(modelData.id, modelData.title)
                    } else if (Chat.nav === "lan") {
                        if (Chat.isFriend(modelData.id)) {
                            Chat.openChatByObj(modelData.id, modelData.title)
                        } else {
                            Chat.addFriend(modelData.id, modelData.title)
                        }
                    } else {
                        Chat.openChatByObj(modelData.obj, modelData.title)
                    }
                }
                contentItem: RowLayout {
                    spacing: 10
                    Rectangle {
                        width: 40
                        height: 40
                        radius: 4
                        color: "#D8D8D8"
                        Label {
                            anchors.centerIn: parent
                            text: Chat.avatarText(modelData.title)
                            color: "#4A4A4A"
                            font.weight: Font.DemiBold
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Label { Layout.fillWidth: true; text: modelData.title; elide: Text.ElideRight; font.pixelSize: 15; color: "#191919" }
                        Label { Layout.fillWidth: true; text: modelData.preview; elide: Text.ElideRight; font.pixelSize: 12; color: "#B0B0B0" }
                    }
                    Label { text: modelData.timeText; font.pixelSize: 11; color: "#B0B0B0" }
                }
            }
        }

        Flickable {
            visible: Chat.nav === "settings"
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentHeight: mobileSettings.implicitHeight + 24
            clip: true
            ColumnLayout {
                id: mobileSettings
                width: parent.width - 24
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: parent.top
                anchors.topMargin: 12
                spacing: 12
                Label { text: "名称"; color: "#191919" }
                TextField { id: mobileNameBox; Layout.fillWidth: true; text: Chat.displayName }
                RowLayout {
                    Layout.fillWidth: true
                    Label { text: "屏蔽陌生人消息"; Layout.fillWidth: true }
                    Switch { id: mobileBlockBox; checked: Chat.blockStranger }
                }
                ComboBox {
                    id: mobileSendKey
                    Layout.fillWidth: true
                    model: ["按 Enter 发送", "按 Shift+Enter 发送"]
                    currentIndex: Chat.sendOnEnter ? 0 : 1
                }
                ComboBox {
                    id: mobileNic
                    Layout.fillWidth: true
                    model: Chat.adapters
                    textRole: "title"
                }
                Label {
                    id: mobileSettingsStatus
                    color: "#E35D5D"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    font.pixelSize: 16
                }
                Button {
                    text: "保存"
                    Layout.fillWidth: true
                    onClicked: {
                        const adapter = Chat.adapters.length > mobileNic.currentIndex ? Chat.adapters[mobileNic.currentIndex].ipv4 : ""
                        if (Chat.saveSettings(mobileNameBox.text, mobileBlockBox.checked, mobileSendKey.currentIndex === 0, adapter, Chat.audioIn, Chat.audioOut, Chat.videoIn)) {
                            mobileSettingsStatus.text = "保存成功"
                        } else {
                            mobileSettingsStatus.text = Chat.lastError
                        }
                    }
                    background: Rectangle { radius: 8; color: "#07C160"; implicitHeight: 44 }
                    contentItem: Label { text: parent.text; color: "white"; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                }
                Button {
                    id: logoutButton
                    text: "退出登录"
                    hoverEnabled: true
                    Layout.fillWidth: true
                    onClicked: Chat.logout()
                    background: Rectangle {
                        radius: 8
                        color: logoutButton.down ? "#D0D0D0" : (logoutButton.hovered ? "#DCDCDC" : "#E9E9E9")
                        implicitHeight: 44
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 56
            color: "#F7F7F7"
            RowLayout {
                anchors.fill: parent
                Repeater {
                    model: [
                        { id: "chats", label: "聊天" },
                        { id: "contacts", label: "通讯录" },
                        { id: "groups", label: "群组" },
                        { id: "lan", label: "附近" },
                        { id: "settings", label: "我" }
                    ]
                    delegate: Button {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        text: modelData.label
                        onClicked: Chat.nav = modelData.id
                        background: Item {}
                        contentItem: Label {
                            text: parent.text
                            color: Chat.nav === modelData.id ? "#07C160" : "#7A7A7A"
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            font.pixelSize: 13
                        }
                    }
                }
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        visible: Chat.sessionId.length > 0

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 52
            color: "#EDEDED"
            Button {
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                text: "返回"
                onClicked: Chat.closeChat()
                background: Item {}
            }
            Label {
                anchors.centerIn: parent
                text: Chat.chatTitle
                font.pixelSize: 17
                color: "#191919"
            }
            Row {
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                Button {
                    text: "语音"
                    enabled: Chat.canCall
                    onClicked: Chat.startVoiceCall()
                    background: Rectangle { radius: 4; color: "#E9E9E9"; implicitWidth: 48; implicitHeight: 28 }
                }
                Button {
                    text: "视频"
                    enabled: Chat.canCall
                    onClicked: Chat.startVideoCall()
                    background: Rectangle { radius: 4; color: "#E9E9E9"; implicitWidth: 48; implicitHeight: 28 }
                }
            }
        }

        ListView {
            id: messageList
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: Chat.messages
            spacing: 10
            topMargin: 10
            bottomMargin: 10
            leftMargin: 12
            rightMargin: 12
            onCountChanged: positionViewAtEnd()
            delegate: Column {
                width: messageList.width - 24
                Label {
                    visible: modelData.showTime
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: modelData.timeText
                    font.pixelSize: 12
                    color: "#B0B0B0"
                }
                Row {
                    anchors.right: modelData.mine ? parent.right : undefined
                    anchors.left: modelData.mine ? undefined : parent.left
                    spacing: 8
                    layoutDirection: modelData.mine ? Qt.RightToLeft : Qt.LeftToRight
                    Rectangle {
                        width: 32
                        height: 32
                        radius: 4
                        color: modelData.mine ? "#07C160" : "#D8D8D8"
                        Label {
                            anchors.centerIn: parent
                            text: modelData.mine ? Chat.avatarText(Chat.displayName) : Chat.avatarText(Chat.chatTitle)
                            color: modelData.mine ? "white" : "#4A4A4A"
                        }
                    }
                    Rectangle {
                        width: Math.min(parent.parent.width * 0.7, bodyLabel.implicitWidth + 20)
                        height: bodyLabel.implicitHeight + 16
                        radius: 6
                        color: modelData.mine ? "#95EC69" : "white"
                        Label {
                            id: bodyLabel
                            anchors.centerIn: parent
                            width: Math.min(parent.parent.parent.width * 0.7 - 20, implicitWidth)
                            text: modelData.body
                            wrapMode: Text.Wrap
                            font.pixelSize: 15
                            color: "#191919"
                        }
                    }
                    Item {
                        id: sendBusy
                        visible: modelData.mine && Number(modelData.status) === 0
                        width: 16
                        height: 16
                        anchors.verticalCenter: parent.verticalCenter
                        Canvas {
                            anchors.fill: parent
                            antialiasing: true
                            onPaint: {
                                const ctx = getContext("2d")
                                ctx.reset()
                                ctx.lineWidth = 2
                                ctx.lineCap = "round"
                                ctx.strokeStyle = "#8E8E93"
                                ctx.beginPath()
                                ctx.arc(width / 2, height / 2, 6, -Math.PI / 2, Math.PI, false)
                                ctx.stroke()
                            }
                            Component.onCompleted: requestPaint()
                            onVisibleChanged: requestPaint()
                        }
                        RotationAnimation on rotation {
                            running: sendBusy.visible
                            loops: Animation.Infinite
                            duration: 700
                            from: 0
                            to: 360
                        }
                    }
                    Rectangle {
                        visible: modelData.mine && modelData.status === 2
                        width: 16
                        height: 16
                        radius: 8
                        color: "#FA5151"
                        anchors.verticalCenter: parent.verticalCenter
                        Label { anchors.centerIn: parent; text: "!"; color: "white"; font.pixelSize: 12; font.bold: true }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 8
            spacing: 8
            Button {
                text: "文件"
                onClicked: fileDialog.open()
                background: Rectangle { radius: 6; color: "#E9E9E9"; implicitWidth: 52; implicitHeight: 36 }
            }
            TextField {
                id: inputBox
                Layout.fillWidth: true
                Layout.preferredHeight: 36
                placeholderText: "输入消息"
                onAccepted: root.sendCurrent()
            }
            Button {
                text: "发送"
                onClicked: root.sendCurrent()
                background: Rectangle { radius: 6; color: "#07C160"; implicitWidth: 56; implicitHeight: 36 }
                contentItem: Label { text: parent.text; color: "white"; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
            }
        }
    }

    Rectangle {
        visible: root.overlay.length > 0
        anchors.fill: parent
        color: "#66000000"
        MouseArea { anchors.fill: parent }
        Rectangle {
            width: parent.width - 40
            implicitHeight: mobileOverlay.implicitHeight + 32
            anchors.centerIn: parent
            radius: 10
            color: "white"
            ColumnLayout {
                id: mobileOverlay
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 16
                spacing: 10
                Label {
                    text: root.overlay === "group" ? "创建群组" : "添加好友"
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                }
                TextField { id: mobileFriendId; visible: root.overlay === "friend"; Layout.fillWidth: true; placeholderText: "好友 ID" }
                TextField { id: mobileFriendRemark; visible: root.overlay === "friend"; Layout.fillWidth: true; placeholderText: "备注名称" }
                ListView {
                    visible: root.overlay === "group"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 200
                    clip: true
                    model: Chat.friends
                    delegate: CheckBox {
                        width: ListView.view.width
                        text: modelData.title
                        checked: !!root.groupPicked[modelData.id]
                        onToggled: {
                            const next = Object.assign({}, root.groupPicked)
                            if (checked) next[modelData.id] = true
                            else delete next[modelData.id]
                            root.groupPicked = next
                        }
                    }
                }
                Label { text: Chat.lastError; color: "#E35D5D"; wrapMode: Text.Wrap; Layout.fillWidth: true }
                RowLayout {
                    Layout.alignment: Qt.AlignRight
                    Button { text: "取消"; onClicked: root.overlay = "" }
                    Button {
                        text: root.overlay === "group" ? "创建" : "添加"
                        onClicked: {
                            if (root.overlay === "friend") {
                                if (Chat.addFriend(mobileFriendId.text, mobileFriendRemark.text)) {
                                    root.overlay = ""
                                }
                            } else if (Chat.createGroup(Object.keys(root.groupPicked))) {
                                root.overlay = ""
                            }
                        }
                    }
                }
            }
        }
    }
}
