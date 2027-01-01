import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

Item {
    id: root
    property var selected: null
    property string overlay: ""
    property var groupPicked: ({})
    property string mediaMenuUrl: ""
    property bool showLogs: false
    property string logText: ""

    function openLogs() {
        logText = Chat.readLogs()
        showLogs = true
        Qt.callLater(function() {
            logArea.cursorPosition = logArea.length
        })
    }

    function showMediaMenu(url) {
        if (!url || url.length === 0) {
            return
        }
        mediaMenuUrl = url
        mediaMenu.popup()
    }

    function openSaveMedia() {
        const suggested = Chat.mediaSaveUrl(mediaMenuUrl)
        if (suggested.length > 0) {
            saveMediaDialog.currentFile = suggested
        }
        saveMediaDialog.open()
    }

    function sendCurrent() {
        const body = inputBox.text
        if (body.trim().length === 0) {
            return
        }
        Chat.sendText(body)
        inputBox.clear()
        Qt.callLater(function() { inputBox.clear() })
    }

    function sendDropped(urls) {
        if (!urls) {
            return
        }
        for (let i = 0; i < urls.length; ++i) {
            Chat.sendFile(urls[i])
        }
    }

    function pasteInput() {
        if (Chat.clipboardHasMedia()) {
            Chat.pasteClipboard()
            return
        }
        inputBox.paste()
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
                width: 48
                height: 48
                text: Chat.nav === "groups" ? "创建群组" : "添加好友"
                onClicked: root.overlay = Chat.nav === "groups" ? "group" : "friend"
                background: Item {}
                contentItem: NavIcon {
                    name: "add"
                    iconSize: 18
                    iconColor: "#5A5A5A"
                }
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
                    id: logButton
                    text: "查看日志"
                    hoverEnabled: true
                    Layout.fillWidth: true
                    onClicked: root.openLogs()
                    background: Rectangle {
                        radius: 8
                        color: logButton.down ? "#D0D0D0" : (logButton.hovered ? "#DCDCDC" : "#E9E9E9")
                        implicitHeight: 44
                    }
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
            Layout.preferredHeight: 80
            color: "#F7F7F7"
            RowLayout {
                anchors.fill: parent
                Repeater {
                    model: [
                        { id: "chats", icon: "chat", label: "聊天" },
                        { id: "contacts", icon: "contacts", label: "通讯录" },
                        { id: "groups", icon: "groups", label: "群组" },
                        { id: "lan", icon: "lan", label: "附近" },
                        { id: "settings", icon: "settings", label: "我" }
                    ]
                    delegate: Button {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        text: modelData.label
                        onClicked: Chat.nav = modelData.id
                        background: Item {}
                        contentItem: NavIcon {
                            name: modelData.icon
                            iconSize: 22
                            iconColor: Chat.nav === modelData.id ? "#07C160" : "#7A7A7A"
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
                    Image {
                        visible: modelData.isImage
                        source: modelData.mediaUrl
                        width: visible ? Math.min(parent.parent.width * 0.7, sourceSize.width > 0 ? sourceSize.width : 200) : 0
                        height: visible ? (sourceSize.width > 0 ? width * sourceSize.height / sourceSize.width : 140) : 0
                        fillMode: Image.PreserveAspectFit
                        MouseArea {
                            anchors.fill: parent
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            onClicked: function(mouse) {
                                if (mouse.button === Qt.RightButton) {
                                    root.showMediaMenu(modelData.mediaUrl)
                                } else {
                                    Chat.openMedia(modelData.mediaUrl)
                                }
                            }
                        }
                    }
                    Rectangle {
                        visible: modelData.isFile
                        width: visible ? Math.min(parent.parent.width * 0.78, 300) : 0
                        height: visible ? mobileFileRow.implicitHeight + 16 : 0
                        radius: 6
                        color: modelData.mine ? "#95EC69" : "white"
                        Row {
                            id: mobileFileRow
                            anchors.centerIn: parent
                            spacing: 8
                            Image {
                                width: 72
                                height: 72
                                fillMode: Image.PreserveAspectFit
                                sourceSize: Qt.size(256, 256)
                                smooth: true
                                mipmap: true
                                source: modelData.mediaKind === "video" ? "qrc:/qt/qml/Hp2pChat/ico/video.ico"
                                      : modelData.mediaKind === "audio" ? "qrc:/qt/qml/Hp2pChat/ico/audio.ico"
                                      : modelData.mediaKind === "image" ? "qrc:/qt/qml/Hp2pChat/ico/image.ico"
                                      : "qrc:/qt/qml/Hp2pChat/ico/file.ico"
                            }
                            Column {
                                id: mobileFileCol
                                width: parent.parent.width - 100
                                spacing: 4
                                anchors.verticalCenter: parent.verticalCenter
                                Label {
                                    width: parent.width
                                    text: modelData.mediaName
                                    elide: Text.ElideMiddle
                                    font.pixelSize: 15
                                    color: "#191919"
                                }
                                Label {
                                    width: parent.width
                                    text: {
                                        const item = Chat.messages[index]
                                        if (!item) {
                                            return ""
                                        }
                                        if (item.receiving) {
                                            return "接收中 " + item.progress + "%"
                                        }
                                        if (item.sending) {
                                            return "发送中 " + item.progress + "%"
                                        }
                                        return item.body
                                    }
                                    font.pixelSize: 12
                                    color: "#5A5A5A"
                                }
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            enabled: !modelData.receiving && !modelData.sending && modelData.mediaUrl.length > 0
                            onClicked: function(mouse) {
                                if (mouse.button === Qt.RightButton) {
                                    root.showMediaMenu(modelData.mediaUrl)
                                } else {
                                    Chat.openMedia(modelData.mediaUrl)
                                }
                            }
                        }
                    }
                    Rectangle {
                        visible: !modelData.isImage && !modelData.isFile
                        width: visible ? Math.min(parent.parent.width * 0.7, bodyLabel.implicitWidth + 20) : 0
                        height: visible ? bodyLabel.implicitHeight + 16 : 0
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
                Keys.onPressed: function(event) {
                    if (event.matches(StandardKey.Paste) && Chat.clipboardHasMedia()) {
                        event.accepted = true
                        root.pasteInput()
                    }
                }
                ContextMenu.menu: null
                ContextMenu.onRequested: function(position) {
                    inputMenu.popup()
                }
                DropArea {
                    anchors.fill: parent
                    keys: ["text/uri-list"]
                    onEntered: function(drag) { drag.acceptProposedAction() }
                    onDropped: function(drop) {
                        const urls = []
                        if (drop.urls) {
                            for (let i = 0; i < drop.urls.length; ++i) {
                                urls.push(drop.urls[i])
                            }
                        }
                        drop.acceptProposedAction()
                        Qt.callLater(function() { root.sendDropped(urls) })
                    }
                }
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

    FileDialog {
        id: saveMediaDialog
        title: "另存为"
        fileMode: FileDialog.SaveFile
        nameFilters: ["所有文件 (*)"]
        onAccepted: Chat.saveMedia(root.mediaMenuUrl, selectedFile)
    }

    Rectangle {
        visible: root.showLogs
        anchors.fill: parent
        color: "#F5F5F5"
        z: 20
        ColumnLayout {
            anchors.fill: parent
            spacing: 0
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 52
                color: "#EDEDED"
                Button {
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    text: "返回"
                    onClicked: root.showLogs = false
                    background: Item {}
                }
                Label {
                    anchors.centerIn: parent
                    text: "日志"
                    font.pixelSize: 17
                    font.weight: Font.DemiBold
                    color: "#191919"
                }
                Button {
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: "刷新"
                    onClicked: root.openLogs()
                    background: Item {}
                }
            }
            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                TextArea {
                    id: logArea
                    readOnly: true
                    wrapMode: TextEdit.Wrap
                    selectByMouse: true
                    text: root.logText
                    font.pixelSize: 12
                    font.family: "monospace"
                    color: "#191919"
                    background: Rectangle { color: "#F5F5F5" }
                }
            }
        }
    }

    Connections {
        target: Chat
        function onNavChanged() {
            if (Chat.nav !== "settings") {
                root.showLogs = false
            }
        }
    }

    Menu {
        id: mediaMenu
        width: 128
        padding: 4
        background: Rectangle {
            radius: 8
            color: "#F7F7F7"
            border.color: "#E6E6E6"
            border.width: 1
        }
        MenuItem {
            text: "打开文件位置"
            implicitWidth: 120
            implicitHeight: 30
            background: Rectangle {
                radius: 6
                color: parent.highlighted ? "#E7F4EC" : "transparent"
            }
            contentItem: Label {
                text: parent.text
                font.pixelSize: 13
                color: "#333333"
                verticalAlignment: Text.AlignVCenter
                leftPadding: 10
            }
            onTriggered: Chat.openMediaFolder(root.mediaMenuUrl)
        }
        MenuItem {
            text: "另存为.."
            implicitWidth: 120
            implicitHeight: 30
            background: Rectangle {
                radius: 6
                color: parent.highlighted ? "#E7F4EC" : "transparent"
            }
            contentItem: Label {
                text: parent.text
                font.pixelSize: 13
                color: "#333333"
                verticalAlignment: Text.AlignVCenter
                leftPadding: 10
            }
            onTriggered: root.openSaveMedia()
        }
    }

    Menu {
        id: inputMenu
        width: 88
        padding: 4
        background: Rectangle {
            radius: 8
            color: "#FAFAFA"
            border.color: "#E6E6E6"
            border.width: 1
        }
        MenuItem {
            text: "复制"
            enabled: inputBox.selectedText.length > 0
            implicitWidth: 80
            implicitHeight: 30
            background: Rectangle {
                radius: 6
                color: parent.highlighted ? "#E7F4EC" : "transparent"
            }
            contentItem: Label {
                text: parent.text
                font.pixelSize: 13
                color: parent.enabled ? "#333333" : "#B0B0B0"
                verticalAlignment: Text.AlignVCenter
                leftPadding: 10
            }
            onTriggered: inputBox.copy()
        }
        MenuItem {
            text: "粘贴"
            enabled: inputBox.canPaste || Chat.clipboardHasMedia()
            implicitWidth: 80
            implicitHeight: 30
            background: Rectangle {
                radius: 6
                color: parent.highlighted ? "#E7F4EC" : "transparent"
            }
            contentItem: Label {
                text: parent.text
                font.pixelSize: 13
                color: parent.enabled ? "#333333" : "#B0B0B0"
                verticalAlignment: Text.AlignVCenter
                leftPadding: 10
            }
            onTriggered: root.pasteInput()
        }
    }
}
