import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Window

Item {
    id: root
    property var selected: null
    property bool showSettings: false
    property string overlay: ""
    property var groupPicked: ({})
    property string mediaMenuUrl: ""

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

    function openSelected(item) {
        selected = item
        if (Chat.nav === "chats") {
            Chat.openItem(item.id, item.title)
        } else {
            Chat.closeChat()
        }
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

    function indexByValue(list, key, value) {
        for (let i = 0; i < list.length; ++i) {
            if (list[i][key] === value) {
                return i
            }
        }
        return 0
    }

    function openSettings() {
        root.showSettings = true
        Chat.closeChat()
        Chat.refreshSettings()
        nameBox.text = Chat.displayName
        blockBox.checked = Chat.blockStranger
        sendKeyBox.currentIndex = Chat.sendOnEnter ? 0 : 1
        nicBox.currentIndex = indexByValue(Chat.adapters, "ipv4", Chat.lanAdapter)
        audioInBox.currentIndex = indexByValue(Chat.audioInputs, "id", Chat.audioIn)
        audioOutBox.currentIndex = indexByValue(Chat.audioOutputs, "id", Chat.audioOut)
        videoInBox.currentIndex = indexByValue(Chat.videoInputs, "id", Chat.videoIn)
        settingsStatus.text = ""
        nameBox.forceActiveFocus()
    }

    FileDialog {
        id: fileDialog
        title: "选择文件"
        onAccepted: Chat.sendFile(selectedFile)
    }

    Rectangle { anchors.fill: parent; color: "#F5F5F5" }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.preferredWidth: 72
            Layout.fillHeight: true
            color: "#E6E6E6"

            MouseArea {
                anchors.fill: parent
                onPressed: Window.window.startSystemMove()
            }

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.topMargin: 18
                    width: 36
                    height: 36
                    radius: 4
                    color: "#07C160"
                    Label {
                        anchors.centerIn: parent
                        text: Chat.avatarText(Chat.displayName)
                        color: "white"
                        font.pixelSize: 14
                        font.weight: Font.DemiBold
                    }
                }

                Repeater {
                    model: [
                        { id: "chats", icon: "chat", tip: "聊天" },
                        { id: "contacts", icon: "contacts", tip: "通讯录" },
                        { id: "groups", icon: "groups", tip: "群组" },
                        { id: "lan", icon: "lan", tip: "局域网" }
                    ]
                    delegate: Button {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: 52
                        Layout.preferredHeight: 52
                        hoverEnabled: true
                        onClicked: {
                            root.showSettings = false
                            root.selected = null
                            Chat.nav = modelData.id
                        }
                        background: Item {}
                        contentItem: NavIcon {
                            name: modelData.icon
                            iconSize: 18
                            iconColor: Chat.nav === modelData.id && !root.showSettings ? "#07C160" : "#7A7A7A"
                        }
                        ToolTip.visible: hovered
                        ToolTip.text: modelData.tip
                        ToolTip.delay: 400
                    }
                }

                Item { Layout.fillHeight: true }

                Button {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: 44
                    Layout.preferredHeight: 44
                    hoverEnabled: true
                    onClicked: root.openSettings()
                    background: Rectangle { radius: 22; color: "#D8D8D8" }
                    contentItem: NavIcon {
                        name: "settings"
                        iconSize: 14
                        iconColor: root.showSettings ? "#07C160" : "#5A5A5A"
                    }
                    ToolTip.visible: hovered
                    ToolTip.text: "设置"
                    ToolTip.delay: 400
                }
                Button {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: 44
                    Layout.preferredHeight: 44
                    Layout.bottomMargin: 14
                    hoverEnabled: true
                    onClicked: Chat.hideToTray()
                    background: Rectangle { radius: 22; color: "#D8D8D8" }
                    contentItem: NavIcon {
                        name: "close"
                        iconSize: 12
                        iconColor: "#5A5A5A"
                    }
                    ToolTip.visible: hovered
                    ToolTip.text: "关闭"
                    ToolTip.delay: 400
                }
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !root.showSettings

            RowLayout {
                anchors.fill: parent
                spacing: 0

                Rectangle {
                    Layout.preferredWidth: 260
                    Layout.fillHeight: true
                    color: "#F7F7F7"

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 0

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.margins: 12
                            Layout.topMargin: 16
                            spacing: 8
                            TextField {
                                id: searchBox
                                Layout.fillWidth: true
                                Layout.preferredHeight: 28
                                placeholderText: "搜索"
                                font.pixelSize: 13
                                background: Rectangle { radius: 4; color: "#EDEDED" }
                                onTextChanged: Chat.search = text
                            }
                            Button {
                                Layout.preferredWidth: 40
                                Layout.preferredHeight: 40
                                hoverEnabled: true
                                onClicked: {
                                    if (Chat.nav === "groups") {
                                        root.groupPicked = ({})
                                        root.overlay = "group"
                                    } else {
                                        root.overlay = "friend"
                                    }
                                }
                                background: Rectangle { radius: 4; color: "#EDEDED" }
                                contentItem: NavIcon {
                                    name: "add"
                                    iconSize: 12
                                    iconColor: "#5A5A5A"
                                }
                                ToolTip.visible: hovered
                                ToolTip.text: Chat.nav === "groups" ? "创建群组" : "添加好友"
                                ToolTip.delay: 400
                            }
                        }

                        ListView {
                            id: sessionList
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            model: Chat.items
                            delegate: ItemDelegate {
                                width: sessionList.width
                                height: 64
                                onClicked: root.openSelected(modelData)
                                background: Rectangle {
                                    color: root.selected && root.selected.id === modelData.id ? "#E5E5E5" : "transparent"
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
                                            font.pixelSize: 16
                                            font.weight: Font.DemiBold
                                            color: "#4A4A4A"
                                        }
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 4
                                        Label {
                                            Layout.fillWidth: true
                                            text: modelData.title
                                            elide: Text.ElideRight
                                            font.pixelSize: 14
                                            color: "#191919"
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            text: modelData.preview
                                            elide: Text.ElideRight
                                            font.pixelSize: 12
                                            color: "#B0B0B0"
                                        }
                                    }
                                    Label {
                                        text: modelData.timeText
                                        font.pixelSize: 11
                                        color: "#B0B0B0"
                                        Layout.alignment: Qt.AlignTop
                                    }
                                }
                            }
                        }
                    }

                    Rectangle {
                        anchors.right: parent.right
                        width: 1
                        height: parent.height
                        color: "#E5E5E5"
                    }
                }

                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    MouseArea {
                        anchors.fill: parent
                        enabled: Chat.sessionId.length === 0
                        onPressed: Window.window.startSystemMove()
                    }

                    Label {
                        visible: Chat.sessionId.length === 0 && !root.selected
                        anchors.centerIn: parent
                        text: "HP2PChat"
                        font.pixelSize: 28
                        font.weight: Font.DemiBold
                        color: "#C8C8C8"
                    }

                    ColumnLayout {
                        visible: Chat.sessionId.length === 0 && root.selected && Chat.nav !== "chats"
                        anchors.centerIn: parent
                        spacing: 12
                        Rectangle {
                            Layout.alignment: Qt.AlignHCenter
                            width: 64
                            height: 64
                            radius: 4
                            color: "#D8D8D8"
                            Label {
                                anchors.centerIn: parent
                                text: root.selected ? Chat.avatarText(root.selected.title) : ""
                                font.pixelSize: 24
                                font.weight: Font.DemiBold
                                color: "#4A4A4A"
                            }
                        }
                        Label {
                            Layout.alignment: Qt.AlignHCenter
                            text: root.selected ? root.selected.title : ""
                            font.pixelSize: 18
                            font.weight: Font.DemiBold
                            color: "#191919"
                        }
                        Label {
                            Layout.alignment: Qt.AlignHCenter
                            text: root.selected ? root.selected.preview : ""
                            font.pixelSize: 13
                            color: "#5A5A5A"
                            wrapMode: Text.Wrap
                            Layout.maximumWidth: 360
                        }
                        RowLayout {
                            Layout.alignment: Qt.AlignHCenter
                            spacing: 8
                            visible: Chat.nav === "contacts"
                            Button {
                                text: "设置备注"
                                onClicked: {
                                    remarkBox.text = root.selected.title
                                    root.overlay = "remark"
                                }
                                background: Rectangle { radius: 4; color: "#E9E9E9"; implicitWidth: 100; implicitHeight: 36 }
                            }
                            Button {
                                text: "发送消息"
                                onClicked: Chat.openChatByObj(root.selected.obj, root.selected.title)
                                background: Rectangle { radius: 4; color: "#07C160"; implicitWidth: 100; implicitHeight: 36 }
                                contentItem: Label { text: parent.text; color: "white"; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                            }
                            Button {
                                text: "删除好友"
                                onClicked: root.overlay = "deleteFriend"
                                background: Rectangle { radius: 4; color: "#E9E9E9"; implicitWidth: 100; implicitHeight: 36 }
                                contentItem: Label { text: parent.text; color: "#E35D5D"; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                            }
                        }
                        RowLayout {
                            Layout.alignment: Qt.AlignHCenter
                            spacing: 8
                            visible: Chat.nav === "groups"
                            Button {
                                text: "设置群名称"
                                onClicked: {
                                    groupNameBox.text = root.selected.title
                                    root.overlay = "groupName"
                                }
                                background: Rectangle { radius: 4; color: "#E9E9E9"; implicitWidth: 110; implicitHeight: 36 }
                            }
                            Button {
                                text: "发送消息"
                                onClicked: Chat.openChatByObj(root.selected.obj, root.selected.title)
                                background: Rectangle { radius: 4; color: "#07C160"; implicitWidth: 100; implicitHeight: 36 }
                                contentItem: Label { text: parent.text; color: "white"; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                            }
                            Button {
                                text: "删除群组"
                                onClicked: root.overlay = "deleteGroup"
                                background: Rectangle { radius: 4; color: "#E9E9E9"; implicitWidth: 100; implicitHeight: 36 }
                                contentItem: Label { text: parent.text; color: "#E35D5D"; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                            }
                        }
                        Button {
                            Layout.alignment: Qt.AlignHCenter
                            visible: Chat.nav === "lan"
                            text: root.selected && Chat.isFriend(root.selected.id) ? "发送消息" : "添加好友"
                            onClicked: {
                                if (Chat.isFriend(root.selected.id)) {
                                    Chat.openChatByObj(root.selected.id, root.selected.title)
                                } else {
                                    Chat.addFriend(root.selected.id, root.selected.title)
                                }
                            }
                            background: Rectangle { radius: 4; color: "#07C160"; implicitWidth: 140; implicitHeight: 36 }
                            contentItem: Label { text: parent.text; color: "white"; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                        }
                    }

                    ColumnLayout {
                        visible: Chat.sessionId.length > 0
                        anchors.fill: parent
                        spacing: 0

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 54
                            color: "#F5F5F5"
                            MouseArea {
                                anchors.fill: parent
                                onPressed: Window.window.startSystemMove()
                            }
                            Label {
                                anchors.left: parent.left
                                anchors.leftMargin: 16
                                anchors.verticalCenter: parent.verticalCenter
                                text: Chat.chatTitle
                                font.pixelSize: 16
                                color: "#191919"
                            }
                            Rectangle {
                                anchors.bottom: parent.bottom
                                width: parent.width
                                height: 1
                                color: "#E5E5E5"
                            }
                        }

                        ListView {
                            id: messageList
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            model: Chat.messages
                            spacing: 12
                            topMargin: 12
                            bottomMargin: 12
                            leftMargin: 16
                            rightMargin: 16
                            onCountChanged: positionViewAtEnd()
                            delegate: Column {
                                width: messageList.width - 32
                                spacing: 8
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
                                        width: 36
                                        height: 36
                                        radius: 4
                                        color: modelData.mine ? "#07C160" : "#D8D8D8"
                                        Label {
                                            anchors.centerIn: parent
                                            text: modelData.mine ? Chat.avatarText(Chat.displayName) : Chat.avatarText(Chat.chatTitle)
                                            color: modelData.mine ? "white" : "#4A4A4A"
                                            font.pixelSize: 14
                                            font.weight: Font.DemiBold
                                        }
                                    }
                                    Image {
                                        visible: modelData.isImage
                                        source: modelData.mediaUrl
                                        width: visible ? Math.min(240, sourceSize.width > 0 ? sourceSize.width : 240) : 0
                                        height: visible ? (sourceSize.width > 0 ? width * sourceSize.height / sourceSize.width : 160) : 0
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
                                        width: visible ? 300 : 0
                                        height: visible ? fileRow.implicitHeight + 16 : 0
                                        radius: 4
                                        color: modelData.mine ? "#95EC69" : "white"
                                        Row {
                                            id: fileRow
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
                                                id: fileCol
                                                width: 180
                                                spacing: 4
                                                anchors.verticalCenter: parent.verticalCenter
                                                Label {
                                                    width: parent.width
                                                    text: modelData.mediaName
                                                    elide: Text.ElideMiddle
                                                    font.pixelSize: 14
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
                                        width: visible ? Math.min(420, bodyLabel.implicitWidth + 20) : 0
                                        height: visible ? bodyLabel.implicitHeight + 16 : 0
                                        radius: 4
                                        color: modelData.mine ? "#95EC69" : "white"
                                        Label {
                                            id: bodyLabel
                                            anchors.centerIn: parent
                                            width: Math.min(400, implicitWidth)
                                            text: modelData.body
                                            wrapMode: Text.Wrap
                                            font.pixelSize: 14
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
                                    Label {
                                        visible: modelData.mine && modelData.via.length > 0
                                        text: modelData.via
                                        font.pixelSize: 10
                                        color: "#B0B0B0"
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 44
                            color: "#E6E6E6"
                            Rectangle {
                                anchors.top: parent.top
                                width: parent.width
                                height: 1
                                color: "#D8D8D8"
                            }
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 12
                                spacing: 8
                                Button {
                                    Layout.preferredWidth: 44
                                    Layout.preferredHeight: 44
                                    Layout.fillWidth: false
                                    hoverEnabled: true
                                    onClicked: { fileDialog.nameFilters = ["图片 (*.png *.jpg *.jpeg *.gif *.bmp *.webp)"]; fileDialog.open() }
                                    background: Rectangle { radius: 4; color: "#F5F5F5" }
                                    contentItem: NavIcon { name: "image"; iconSize: 16; iconColor: "#5A5A5A" }
                                    ToolTip.visible: hovered
                                    ToolTip.text: "图片"
                                    ToolTip.delay: 400
                                }
                                Button {
                                    Layout.preferredWidth: 44
                                    Layout.preferredHeight: 44
                                    Layout.fillWidth: false
                                    hoverEnabled: true
                                    onClicked: { fileDialog.nameFilters = ["视频 (*.mp4 *.mov *.mkv *.avi)"]; fileDialog.open() }
                                    background: Rectangle { radius: 4; color: "#F5F5F5" }
                                    contentItem: NavIcon { name: "video"; iconSize: 16; iconColor: "#5A5A5A" }
                                    ToolTip.visible: hovered
                                    ToolTip.text: "视频"
                                    ToolTip.delay: 400
                                }
                                Button {
                                    Layout.preferredWidth: 44
                                    Layout.preferredHeight: 44
                                    Layout.fillWidth: false
                                    hoverEnabled: true
                                    onClicked: { fileDialog.nameFilters = ["所有文件 (*)"]; fileDialog.open() }
                                    background: Rectangle { radius: 4; color: "#F5F5F5" }
                                    contentItem: NavIcon { name: "file"; iconSize: 16; iconColor: "#5A5A5A" }
                                    ToolTip.visible: hovered
                                    ToolTip.text: "文件"
                                    ToolTip.delay: 400
                                }
                                Item { Layout.fillWidth: true }
                                Button {
                                    Layout.preferredWidth: 44
                                    Layout.preferredHeight: 44
                                    Layout.fillWidth: false
                                    enabled: Chat.canCall
                                    hoverEnabled: true
                                    onClicked: Chat.startVoiceCall()
                                    background: Rectangle { radius: 4; color: parent.enabled ? "#F5F5F5" : "#EEEEEE" }
                                    contentItem: NavIcon {
                                        name: "phone"
                                        iconSize: 16
                                        iconColor: parent.enabled ? "#5A5A5A" : "#B0B0B0"
                                    }
                                    ToolTip.visible: hovered
                                    ToolTip.text: "语音通话"
                                    ToolTip.delay: 400
                                }
                                Button {
                                    Layout.preferredWidth: 44
                                    Layout.preferredHeight: 44
                                    Layout.fillWidth: false
                                    enabled: Chat.canCall
                                    hoverEnabled: true
                                    onClicked: Chat.startVideoCall()
                                    background: Rectangle { radius: 4; color: parent.enabled ? "#F5F5F5" : "#EEEEEE" }
                                    contentItem: NavIcon {
                                        name: "video"
                                        iconSize: 16
                                        iconColor: parent.enabled ? "#5A5A5A" : "#B0B0B0"
                                    }
                                    ToolTip.visible: hovered
                                    ToolTip.text: "视频通话"
                                    ToolTip.delay: 400
                                }
                            }
                        }

                        TextArea {
                            id: inputBox
                            Layout.fillWidth: true
                            Layout.preferredHeight: 120
                            wrapMode: TextEdit.Wrap
                            font.pixelSize: 14
                            background: Rectangle { color: inputDrop.containsDrag ? "#EAF7EF" : "#F7F7F7" }
                            ContextMenu.menu: null
                            ContextMenu.onRequested: function(position) {
                                inputMenu.popup()
                            }
                            Keys.onPressed: function(event) {
                                if (event.matches(StandardKey.Paste) && Chat.clipboardHasMedia()) {
                                    event.accepted = true
                                    root.pasteInput()
                                    return
                                }
                                const enter = event.key === Qt.Key_Return || event.key === Qt.Key_Enter
                                if (!enter) {
                                    return
                                }
                                const shift = (event.modifiers & Qt.ShiftModifier)
                                if (Chat.sendOnEnter ? !shift : shift) {
                                    event.accepted = true
                                    root.sendCurrent()
                                }
                            }
                            DropArea {
                                id: inputDrop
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

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 42
                            color: "#F7F7F7"
                            Button {
                                anchors.right: parent.right
                                anchors.rightMargin: 12
                                anchors.verticalCenter: parent.verticalCenter
                                text: "发送"
                                onClicked: root.sendCurrent()
                                background: Rectangle { radius: 4; color: "#E9E9E9"; implicitWidth: 72; implicitHeight: 28 }
                                contentItem: Label { text: parent.text; color: "#07C160"; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                            }
                        }
                    }
                }
            }
        }

        Flickable {
            id: settingsPane
            visible: root.showSettings
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentHeight: Math.max(height, settingsCol.implicitHeight + 48)
            clip: true

            MouseArea {
                anchors.fill: parent
                onPressed: Window.window.startSystemMove()
            }

            ColumnLayout {
                id: settingsCol
                width: Math.min(560, settingsPane.width - 48)
                anchors.horizontalCenter: parent.horizontalCenter
                y: Math.max(24, (settingsPane.height - implicitHeight) / 2)
                spacing: 16

                Label { text: "设置"; font.pixelSize: 22; font.weight: Font.DemiBold; color: "#191919" }
                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    columnSpacing: 12
                    rowSpacing: 16

                    Label { text: "名称："; font.pixelSize: 14; color: "#191919"; Layout.alignment: Qt.AlignVCenter }
                    TextField {
                        id: nameBox
                        Layout.fillWidth: true
                        Layout.preferredHeight: 36
                        font.pixelSize: 14
                        background: Rectangle { radius: 4; color: "white"; border.color: "#D2D2D7"; border.width: 1 }
                    }

                    Label { text: "屏蔽陌生人消息"; font.pixelSize: 14; color: "#191919"; Layout.alignment: Qt.AlignVCenter }
                    CheckBox {
                        id: blockBox
                        Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                    }

                    Label { text: "发送消息："; font.pixelSize: 14; color: "#191919"; Layout.alignment: Qt.AlignVCenter }
                    ComboBox {
                        id: sendKeyBox
                        Layout.fillWidth: true
                        Layout.preferredHeight: 36
                        model: ["按 Enter 发送，Shift+Enter 换行", "按 Shift+Enter 发送，Enter 换行"]
                    }

                    Label { text: "网卡："; font.pixelSize: 14; color: "#191919"; Layout.alignment: Qt.AlignVCenter }
                    ComboBox {
                        id: nicBox
                        Layout.fillWidth: true
                        Layout.preferredHeight: 36
                        model: Chat.adapters
                        textRole: "title"
                    }

                    Label { text: "音频输入："; font.pixelSize: 14; color: "#191919"; Layout.alignment: Qt.AlignVCenter }
                    ComboBox {
                        id: audioInBox
                        Layout.fillWidth: true
                        Layout.preferredHeight: 36
                        model: Chat.audioInputs
                        textRole: "title"
                    }

                    Label { text: "音频输出："; font.pixelSize: 14; color: "#191919"; Layout.alignment: Qt.AlignVCenter }
                    ComboBox {
                        id: audioOutBox
                        Layout.fillWidth: true
                        Layout.preferredHeight: 36
                        model: Chat.audioOutputs
                        textRole: "title"
                    }

                    Label { text: "摄像头："; font.pixelSize: 14; color: "#191919"; Layout.alignment: Qt.AlignVCenter }
                    ComboBox {
                        id: videoInBox
                        Layout.fillWidth: true
                        Layout.preferredHeight: 36
                        model: Chat.videoInputs
                        textRole: "title"
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    Label {
                        id: settingsStatus
                        color: "#E35D5D"
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                        font.pixelSize: 22
                    }
                    Button {
                        text: "保存"
                        Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                        onClicked: {
                            const adapter = Chat.adapters.length > nicBox.currentIndex ? Chat.adapters[nicBox.currentIndex].ipv4 : ""
                            const audioIn = Chat.audioInputs.length > audioInBox.currentIndex ? Chat.audioInputs[audioInBox.currentIndex].id : ""
                            const audioOut = Chat.audioOutputs.length > audioOutBox.currentIndex ? Chat.audioOutputs[audioOutBox.currentIndex].id : ""
                            const videoIn = Chat.videoInputs.length > videoInBox.currentIndex ? Chat.videoInputs[videoInBox.currentIndex].id : ""
                            if (Chat.saveSettings(nameBox.text, blockBox.checked, sendKeyBox.currentIndex === 0, adapter, audioIn, audioOut, videoIn)) {
                                settingsStatus.text = "保存成功"
                            } else {
                                settingsStatus.text = Chat.lastError
                            }
                        }
                    }
                }
            }
        }
    }

    Rectangle {
        visible: root.overlay.length > 0
        anchors.fill: parent
        color: "#66000000"
        MouseArea { anchors.fill: parent }

        Rectangle {
            width: root.overlay === "group" ? 360 : 320
            implicitHeight: overlayCol.implicitHeight + 40
            anchors.centerIn: parent
            radius: 8
            color: "white"

            ColumnLayout {
                id: overlayCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 20
                spacing: 12

                Label {
                    text: root.overlay === "friend" ? "添加好友"
                        : root.overlay === "group" ? "创建群组"
                        : root.overlay === "remark" ? "设置备注"
                        : root.overlay === "groupName" ? "设置群名称"
                        : root.overlay === "deleteFriend" ? "删除好友"
                        : "删除群组"
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                    color: "#191919"
                }

                TextField { id: friendIdBox; visible: root.overlay === "friend"; Layout.fillWidth: true; placeholderText: "好友 ID" }
                TextField { id: friendRemarkBox; visible: root.overlay === "friend"; Layout.fillWidth: true; placeholderText: "备注名称" }
                TextField { id: remarkBox; visible: root.overlay === "remark"; Layout.fillWidth: true; placeholderText: "备注名称" }
                TextField { id: groupNameBox; visible: root.overlay === "groupName"; Layout.fillWidth: true; placeholderText: "群名称" }

                Label {
                    visible: root.overlay === "group"
                    text: Chat.friends.length < 2 ? "好友不足，至少需要 2 位好友" : "至少勾选 2 位好友"
                    color: "#B0B0B0"
                }
                ListView {
                    visible: root.overlay === "group"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 220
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

                Label {
                    visible: root.overlay === "deleteFriend" || root.overlay === "deleteGroup"
                    text: root.selected ? ("确定删除 " + root.selected.title + "？") : ""
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                    color: "#5A5A5A"
                }
                Label { text: Chat.lastError; color: "#E35D5D"; wrapMode: Text.Wrap; Layout.fillWidth: true }

                RowLayout {
                    Layout.alignment: Qt.AlignRight
                    Button { text: "取消"; onClicked: root.overlay = "" }
                    Button {
                        text: root.overlay.indexOf("delete") === 0 ? "删除" : (root.overlay === "group" ? "创建" : (root.overlay === "friend" ? "添加" : "保存"))
                        onClicked: {
                            if (root.overlay === "friend") {
                                if (Chat.addFriend(friendIdBox.text, friendRemarkBox.text)) {
                                    friendIdBox.text = ""
                                    friendRemarkBox.text = ""
                                    root.overlay = ""
                                }
                            } else if (root.overlay === "group") {
                                const ids = Object.keys(root.groupPicked)
                                if (ids.length < 2) {
                                    return
                                }
                                if (Chat.createGroup(ids)) {
                                    root.overlay = ""
                                }
                            } else if (root.overlay === "remark") {
                                if (Chat.setRemark(root.selected.id, remarkBox.text)) {
                                    root.selected = Object.assign({}, root.selected, { title: remarkBox.text.trim() || root.selected.id })
                                    root.overlay = ""
                                }
                            } else if (root.overlay === "groupName") {
                                if (Chat.setGroupTitle(root.selected.id, groupNameBox.text)) {
                                    root.selected = Object.assign({}, root.selected, { title: groupNameBox.text.trim() })
                                    root.overlay = ""
                                }
                            } else if (root.overlay === "deleteFriend") {
                                if (Chat.deleteFriend(root.selected.id)) {
                                    root.selected = null
                                    root.overlay = ""
                                }
                            } else if (root.overlay === "deleteGroup") {
                                if (Chat.deleteGroup(root.selected.id)) {
                                    root.selected = null
                                    root.overlay = ""
                                }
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
