import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

Item {
    id: root
    property var selected: null
    property bool showSettings: false
    property string overlay: ""
    property var groupPicked: ({})

    function openSelected(item) {
        selected = item
        if (Chat.nav === "chats") {
            Chat.openItem(item.id, item.title)
        } else {
            Chat.closeChat()
        }
    }

    function sendCurrent() {
        if (Chat.sendText(inputBox.text)) {
            inputBox.text = ""
        }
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
            Layout.preferredWidth: 54
            Layout.fillHeight: true
            color: "#E6E6E6"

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
                        { id: "chats", label: "聊" },
                        { id: "contacts", label: "讯" },
                        { id: "groups", label: "群" },
                        { id: "lan", label: "域" }
                    ]
                    delegate: Button {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: 40
                        Layout.preferredHeight: 40
                        text: modelData.label
                        onClicked: {
                            root.showSettings = false
                            root.selected = null
                            Chat.nav = modelData.id
                        }
                        background: Item {}
                        contentItem: Label {
                            text: parent.text
                            font.pixelSize: 16
                            color: Chat.nav === modelData.id && !root.showSettings ? "#07C160" : "#7A7A7A"
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }

                Item { Layout.fillHeight: true }

                Button {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: 32
                    Layout.preferredHeight: 32
                    text: "设"
                    onClicked: {
                        root.showSettings = true
                        Chat.closeChat()
                        nameBox.text = Chat.displayName
                        blockBox.checked = Chat.blockStranger
                        sendKeyBox.currentIndex = Chat.sendOnEnter ? 0 : 1
                    }
                    background: Rectangle { radius: 16; color: "#D8D8D8" }
                    contentItem: Label { text: parent.text; color: "#5A5A5A"; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                }
                Button {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: 32
                    Layout.preferredHeight: 32
                    Layout.bottomMargin: 14
                    text: "退"
                    onClicked: Chat.logout()
                    background: Rectangle { radius: 16; color: "#D8D8D8" }
                    contentItem: Label { text: parent.text; color: "#5A5A5A"; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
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
                                Layout.preferredWidth: 28
                                Layout.preferredHeight: 28
                                text: "+"
                                onClicked: {
                                    if (Chat.nav === "groups") {
                                        root.groupPicked = ({})
                                        root.overlay = "group"
                                    } else {
                                        root.overlay = "friend"
                                    }
                                }
                                background: Rectangle { radius: 4; color: "#EDEDED" }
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
                                    Rectangle {
                                        width: Math.min(420, bodyLabel.implicitWidth + 20)
                                        height: bodyLabel.implicitHeight + 16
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
                                    Label {
                                        visible: modelData.mine && modelData.status === 0
                                        text: "…"
                                        color: "#B0B0B0"
                                        anchors.verticalCenter: parent.verticalCenter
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
                            color: "#F5F5F5"
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                spacing: 8
                                Button {
                                    text: "图片"
                                    onClicked: { fileDialog.nameFilters = ["图片 (*.png *.jpg *.jpeg *.gif *.bmp *.webp)"]; fileDialog.open() }
                                    background: Rectangle { radius: 4; color: "#E9E9E9"; implicitWidth: 56; implicitHeight: 28 }
                                }
                                Button {
                                    text: "视频"
                                    onClicked: { fileDialog.nameFilters = ["视频 (*.mp4 *.mov *.mkv *.avi)"]; fileDialog.open() }
                                    background: Rectangle { radius: 4; color: "#E9E9E9"; implicitWidth: 56; implicitHeight: 28 }
                                }
                                Button {
                                    text: "文件"
                                    onClicked: { fileDialog.nameFilters = ["所有文件 (*)"]; fileDialog.open() }
                                    background: Rectangle { radius: 4; color: "#E9E9E9"; implicitWidth: 56; implicitHeight: 28 }
                                }
                            }
                            Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: "#E5E5E5" }
                        }

                        TextArea {
                            id: inputBox
                            Layout.fillWidth: true
                            Layout.preferredHeight: 120
                            wrapMode: TextEdit.Wrap
                            font.pixelSize: 14
                            background: Rectangle { color: "#F5F5F5" }
                            Keys.onPressed: function(event) {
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
                        }

                        Item {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 42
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
            visible: root.showSettings
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentHeight: settingsCol.implicitHeight + 48
            clip: true

            ColumnLayout {
                id: settingsCol
                width: Math.min(560, parent.width - 48)
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: parent.top
                anchors.topMargin: 24
                spacing: 16

                Label { text: "设置"; font.pixelSize: 22; font.weight: Font.DemiBold; color: "#191919" }
                RowLayout {
                    Layout.fillWidth: true
                    Label { text: "名称："; color: "#191919" }
                    TextField { id: nameBox; Layout.fillWidth: true; Layout.preferredHeight: 36 }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Label { text: "屏蔽陌生人消息"; color: "#191919"; Layout.fillWidth: true }
                    Switch { id: blockBox }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Label { text: "发送消息："; color: "#191919" }
                    ComboBox {
                        id: sendKeyBox
                        Layout.fillWidth: true
                        model: ["按 Enter 发送，Shift+Enter 换行", "按 Shift+Enter 发送，Enter 换行"]
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Label { text: "网卡："; color: "#191919" }
                    ComboBox {
                        id: nicBox
                        Layout.fillWidth: true
                        model: Chat.adapters
                        textRole: "title"
                        Component.onCompleted: {
                            for (let i = 0; i < Chat.adapters.length; ++i) {
                                if (Chat.adapters[i].ipv4 === Chat.lanAdapter) {
                                    currentIndex = i
                                    break
                                }
                            }
                        }
                    }
                }
                Label { text: Chat.status; color: "#E35D5D"; wrapMode: Text.Wrap; Layout.fillWidth: true }
                Button {
                    text: "保存"
                    Layout.alignment: Qt.AlignRight
                    onClicked: {
                        const adapter = Chat.adapters.length > nicBox.currentIndex ? Chat.adapters[nicBox.currentIndex].ipv4 : ""
                        Chat.saveSettings(nameBox.text, blockBox.checked, sendKeyBox.currentIndex === 0, adapter)
                    }
                    background: Rectangle { radius: 4; color: "#07C160"; implicitWidth: 88; implicitHeight: 36 }
                    contentItem: Label { text: parent.text; color: "white"; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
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
}
