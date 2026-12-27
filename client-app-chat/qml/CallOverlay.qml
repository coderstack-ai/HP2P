import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root
    color: "#E6121212"
    visible: Chat.callVisible

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 24
        spacing: 12

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            Image {
                anchors.fill: parent
                visible: Chat.callVideo && Chat.remoteVideoUrl.length > 0
                source: Chat.remoteVideoUrl
                fillMode: Image.PreserveAspectFit
                cache: false
            }

            Column {
                anchors.centerIn: parent
                spacing: 12
                visible: !Chat.callVideo || Chat.remoteVideoUrl.length === 0
                Rectangle {
                    width: 88
                    height: 88
                    radius: 8
                    color: "#2A2A2A"
                    anchors.horizontalCenter: parent.horizontalCenter
                    Label {
                        anchors.centerIn: parent
                        text: Chat.avatarText(Chat.callPeerTitle)
                        color: "white"
                        font.pixelSize: 32
                        font.weight: Font.DemiBold
                    }
                }
                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: Chat.callPeerTitle
                    color: "white"
                    font.pixelSize: 22
                }
            }

            Rectangle {
                visible: Chat.callVideo && Chat.localVideoUrl.length > 0
                width: 180
                height: 120
                radius: 6
                color: "#333333"
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                clip: true
                Image {
                    anchors.fill: parent
                    source: Chat.localVideoUrl
                    fillMode: Image.PreserveAspectCrop
                    cache: false
                }
            }
        }

        Label {
            Layout.alignment: Qt.AlignHCenter
            text: Chat.callStatus
            color: "#D0D0D0"
            font.pixelSize: 14
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 16
            Button {
                visible: Chat.callIncoming
                text: "接听"
                onClicked: Chat.acceptCall()
                background: Rectangle { radius: 18; color: "#07C160"; implicitWidth: 96; implicitHeight: 36 }
                contentItem: Label { text: parent.text; color: "white"; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
            }
            Button {
                visible: Chat.callIncoming
                text: "拒绝"
                onClicked: Chat.rejectCall()
                background: Rectangle { radius: 18; color: "#E35D5D"; implicitWidth: 96; implicitHeight: 36 }
                contentItem: Label { text: parent.text; color: "white"; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
            }
            Button {
                visible: Chat.callLive && !Chat.callIncoming
                text: "挂断"
                onClicked: Chat.hangupCall()
                background: Rectangle { radius: 18; color: "#E35D5D"; implicitWidth: 96; implicitHeight: 36 }
                contentItem: Label { text: parent.text; color: "white"; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
            }
        }
    }
}
