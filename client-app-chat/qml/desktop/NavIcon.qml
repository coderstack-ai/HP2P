import QtQuick

Item {
    id: root
    property string name: "chat"
    property color iconColor: "#7A7A7A"
    property int iconSize: 18

    readonly property bool useFluent: Qt.platform.os === "windows"
                                     || Qt.platform.os === "winrt"
    readonly property string glyph: {
        switch (name) {
        case "chat": return "\uE8BD"
        case "contacts": return "\uE77B"
        case "groups": return "\uE902"
        case "lan": return "\uE968"
        case "settings": return "\uE713"
        case "close": return "\uE8BB"
        case "add": return "\uE710"
        case "image": return "\uE8B9"
        case "video": return "\uE714"
        case "file": return "\uE8A5"
        case "phone": return "\uE717"
        default: return "\uE8BD"
        }
    }

    Text {
        visible: root.useFluent
        anchors.centerIn: parent
        text: root.glyph
        color: root.iconColor
        font.family: "Segoe MDL2 Assets"
        font.pixelSize: root.iconSize
    }

    Canvas {
        id: canvas
        visible: !root.useFluent
        anchors.fill: parent
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.strokeStyle = root.iconColor
            ctx.fillStyle = root.iconColor
            ctx.lineWidth = Math.max(1.4, root.iconSize / 12)
            ctx.lineCap = "round"
            ctx.lineJoin = "round"
            const w = width
            const h = height
            const cx = w / 2
            const cy = h / 2
            const s = Math.min(w, h) * 0.36

            if (root.name === "chat") {
                ctx.beginPath()
                ctx.roundedRect(cx - s, cy - s * 0.75, s * 2, s * 1.45, 3, 3)
                ctx.stroke()
                ctx.beginPath()
                ctx.moveTo(cx - s * 0.35, cy + s * 0.7)
                ctx.lineTo(cx - s * 0.7, cy + s * 1.15)
                ctx.lineTo(cx + s * 0.05, cy + s * 0.7)
                ctx.stroke()
            } else if (root.name === "contacts") {
                ctx.beginPath()
                ctx.arc(cx, cy - s * 0.35, s * 0.42, 0, Math.PI * 2)
                ctx.stroke()
                ctx.beginPath()
                ctx.arc(cx, cy + s * 1.15, s * 0.95, Math.PI * 1.15, Math.PI * 1.85)
                ctx.stroke()
            } else if (root.name === "groups") {
                ctx.beginPath()
                ctx.arc(cx - s * 0.45, cy - s * 0.3, s * 0.34, 0, Math.PI * 2)
                ctx.stroke()
                ctx.beginPath()
                ctx.arc(cx + s * 0.5, cy - s * 0.22, s * 0.3, 0, Math.PI * 2)
                ctx.stroke()
                ctx.beginPath()
                ctx.arc(cx - s * 0.4, cy + s * 1.05, s * 0.8, Math.PI * 1.15, Math.PI * 1.85)
                ctx.stroke()
                ctx.beginPath()
                ctx.arc(cx + s * 0.5, cy + s * 1.05, s * 0.7, Math.PI * 1.2, Math.PI * 1.8)
                ctx.stroke()
            } else if (root.name === "lan") {
                ctx.beginPath()
                ctx.arc(cx, cy + s * 0.55, s * 0.16, 0, Math.PI * 2)
                ctx.fill()
                ctx.beginPath()
                ctx.arc(cx, cy + s * 0.55, s * 0.7, Math.PI * 1.15, Math.PI * 1.85)
                ctx.stroke()
                ctx.beginPath()
                ctx.arc(cx, cy + s * 0.55, s * 1.15, Math.PI * 1.15, Math.PI * 1.85)
                ctx.stroke()
            } else if (root.name === "settings") {
                ctx.beginPath()
                ctx.arc(cx, cy, s * 0.38, 0, Math.PI * 2)
                ctx.stroke()
                for (let i = 0; i < 6; ++i) {
                    const a = i * Math.PI / 3
                    ctx.beginPath()
                    ctx.moveTo(cx + Math.cos(a) * s * 0.55, cy + Math.sin(a) * s * 0.55)
                    ctx.lineTo(cx + Math.cos(a) * s * 0.95, cy + Math.sin(a) * s * 0.95)
                    ctx.stroke()
                }
            } else if (root.name === "close") {
                ctx.beginPath()
                ctx.moveTo(cx - s * 0.7, cy - s * 0.7)
                ctx.lineTo(cx + s * 0.7, cy + s * 0.7)
                ctx.moveTo(cx + s * 0.7, cy - s * 0.7)
                ctx.lineTo(cx - s * 0.7, cy + s * 0.7)
                ctx.stroke()
            } else if (root.name === "add") {
                ctx.beginPath()
                ctx.moveTo(cx - s * 0.7, cy)
                ctx.lineTo(cx + s * 0.7, cy)
                ctx.moveTo(cx, cy - s * 0.7)
                ctx.lineTo(cx, cy + s * 0.7)
                ctx.stroke()
            } else if (root.name === "image") {
                ctx.strokeRect(cx - s, cy - s * 0.75, s * 2, s * 1.5)
                ctx.beginPath()
                ctx.arc(cx - s * 0.35, cy - s * 0.2, s * 0.22, 0, Math.PI * 2)
                ctx.stroke()
                ctx.beginPath()
                ctx.moveTo(cx - s * 0.85, cy + s * 0.5)
                ctx.lineTo(cx - s * 0.15, cy - s * 0.05)
                ctx.lineTo(cx + s * 0.25, cy + s * 0.3)
                ctx.lineTo(cx + s * 0.55, cy + s * 0.05)
                ctx.lineTo(cx + s * 0.9, cy + s * 0.5)
                ctx.stroke()
            } else if (root.name === "video") {
                ctx.strokeRect(cx - s, cy - s * 0.65, s * 1.35, s * 1.3)
                ctx.beginPath()
                ctx.moveTo(cx + s * 0.45, cy - s * 0.25)
                ctx.lineTo(cx + s, cy - s * 0.55)
                ctx.lineTo(cx + s, cy + s * 0.55)
                ctx.lineTo(cx + s * 0.45, cy + s * 0.25)
                ctx.closePath()
                ctx.stroke()
            } else if (root.name === "phone") {
                ctx.beginPath()
                ctx.moveTo(cx - s * 0.85, cy - s * 0.15)
                ctx.quadraticCurveTo(cx - s * 0.95, cy - s * 0.85, cx - s * 0.25, cy - s * 0.95)
                ctx.quadraticCurveTo(cx + s * 0.05, cy - s * 0.55, cx - s * 0.15, cy - s * 0.25)
                ctx.quadraticCurveTo(cx + s * 0.15, cy + s * 0.15, cx + s * 0.55, cy + s * 0.05)
                ctx.quadraticCurveTo(cx + s * 0.95, cy + s * 0.25, cx + s * 0.85, cy + s * 0.85)
                ctx.quadraticCurveTo(cx + s * 0.15, cy + s * 1.05, cx - s * 0.35, cy + s * 0.55)
                ctx.quadraticCurveTo(cx - s * 0.85, cy + s * 0.15, cx - s * 0.85, cy - s * 0.15)
                ctx.stroke()
            } else if (root.name === "file") {
                ctx.beginPath()
                ctx.moveTo(cx - s * 0.7, cy - s)
                ctx.lineTo(cx + s * 0.25, cy - s)
                ctx.lineTo(cx + s * 0.7, cy - s * 0.5)
                ctx.lineTo(cx + s * 0.7, cy + s)
                ctx.lineTo(cx - s * 0.7, cy + s)
                ctx.closePath()
                ctx.stroke()
                ctx.beginPath()
                ctx.moveTo(cx + s * 0.25, cy - s)
                ctx.lineTo(cx + s * 0.25, cy - s * 0.5)
                ctx.lineTo(cx + s * 0.7, cy - s * 0.5)
                ctx.stroke()
            }
        }
        onVisibleChanged: requestPaint()
    }

    onIconColorChanged: canvas.requestPaint()
    onNameChanged: canvas.requestPaint()
    onWidthChanged: canvas.requestPaint()
    onHeightChanged: canvas.requestPaint()
}
