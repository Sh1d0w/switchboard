import QtQuick

// A file as a compact card: a badge with its type, its name, and its size (or what is
// happening to it), with a thin bar while it uploads.
Rectangle {
    id: chip
    property string name: ""
    property real size: 0
    property string mime: ""
    property string note: ""     // shown instead of the size (an error, "Uploading…")
    property bool failed: false
    property real progress: -1   // 0…1 while uploading
    property bool clickable: false
    readonly property bool hovered: hover.hovered
    signal clicked()

    implicitWidth: Math.min(240, Math.max(150, 74 + Math.max(nameText.implicitWidth, subText.implicitWidth)))
    implicitHeight: 56
    radius: 12
    color: clickable && hover.hovered ? Ui.selection : Ui.raised
    border.color: failed ? Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.7) : clickable && hover.hovered ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.45) : Ui.line
    scale: tap.pressed ? 0.98 : 1
    Behavior on color { ColorAnimation { duration: Ui.fast } }
    Behavior on border.color { ColorAnimation { duration: Ui.fast } }
    Behavior on scale { NumberAnimation { duration: Ui.fast } }

    readonly property string ext: {
        const i = name.lastIndexOf(".")
        return i > 0 && name.length - i <= 5 ? name.slice(i + 1).toUpperCase() : ""
    }
    readonly property color tint: {
        const m = mime.toLowerCase(), e = ext.toLowerCase()
        if (failed) return Ui.bad
        if (m === "application/pdf") return Ui.bad
        if (m.startsWith("image/")) return Ui.ok
        if (m.startsWith("video/") || m.startsWith("audio/")) return Ui.agent
        if (/zip|tar|gzip|compressed|x-7z|rar|xz|bzip/.test(m) || ["zip", "gz", "tgz", "tar", "7z", "rar", "xz"].indexOf(e) >= 0) return Ui.warn
        if (m.startsWith("text/") || /json|xml|yaml|javascript|x-sh|sql|toml/.test(m)) return Ui.link
        return Ui.accent
    }

    Rectangle { // the type badge
        id: badge
        x: 10
        anchors.verticalCenter: parent.verticalCenter
        width: 36; height: 36
        radius: 9
        color: Qt.rgba(chip.tint.r, chip.tint.g, chip.tint.b, 0.16)
        Behavior on color { ColorAnimation { duration: Ui.normal } }
        Text {
            textFormat: Text.PlainText
            anchors.centerIn: parent
            visible: !chip.failed
            text: chip.ext !== "" ? chip.ext : "▤"
            color: chip.tint
            font.pixelSize: chip.ext.length > 3 ? 9 : chip.ext !== "" ? 10 : 15
            font.weight: Font.Bold
            font.letterSpacing: 0.3
        }
        Text { textFormat: Text.PlainText; anchors.centerIn: parent; visible: chip.failed; text: "!"; color: Ui.bad; font.pixelSize: 17; font.bold: true }
    }
    Column {
        anchors.left: badge.right
        anchors.leftMargin: 10
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2
        Text {
            id: nameText
            textFormat: Text.PlainText
            width: parent.width
            text: chip.name
            elide: Text.ElideMiddle
            color: Ui.strong
            font.pixelSize: Ui.fontSmall + 1
            font.weight: Font.Medium
        }
        Text {
            id: subText
            textFormat: Text.PlainText
            width: parent.width
            text: chip.note !== "" ? chip.note : Ui.fileSize(chip.size)
            elide: Text.ElideRight
            color: chip.failed ? Ui.bad : Ui.muted
            font.pixelSize: Ui.fontSmall
        }
    }
    Rectangle { // upload progress
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.leftMargin: 12
        anchors.bottomMargin: 5
        height: 2
        radius: 1
        width: Math.max(0, (parent.width - 24) * Math.max(0, chip.progress))
        color: Ui.accent
        opacity: chip.progress >= 0 && chip.progress < 1 ? 1 : 0
        Behavior on width { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        Behavior on opacity { NumberAnimation { duration: Ui.slow } }
    }
    HoverHandler { id: hover; cursorShape: chip.clickable ? Qt.PointingHandCursor : Qt.ArrowCursor }
    TapHandler { id: tap; enabled: chip.clickable; onTapped: chip.clicked() }
}
