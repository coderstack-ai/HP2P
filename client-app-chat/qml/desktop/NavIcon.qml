import QtQuick

Item {
    id: root
    property string name: "chat"
    property color iconColor: "#7A7A7A"
    property int iconSize: 18
    readonly property int displaySize: iconSize * 2

    readonly property string iconFile: {
        switch (name) {
        case "image": return "photo"
        case "video": return "camera"
        case "file": return "document"
        default: return name
        }
    }

    readonly property string iconTone: {
        const value = root.iconColor.toString().toLowerCase()
        if (value.indexOf("07c160") >= 0) {
            return "green"
        }
        if (value.indexOf("5a5a5a") >= 0) {
            return "dark"
        }
        if (value.indexOf("b0b0b0") >= 0) {
            return "muted"
        }
        return "gray"
    }

    Image {
        anchors.centerIn: parent
        width: root.displaySize
        height: root.displaySize
        source: "qrc:/qt/qml/Hp2pChat/ico/" + root.iconFile + "-" + root.iconTone + ".ico"
        sourceSize: Qt.size(256, 256)
        fillMode: Image.PreserveAspectFit
        smooth: true
        mipmap: true
    }
}
