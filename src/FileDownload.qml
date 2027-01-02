import QtQuick

// A file in the chat. A click downloads it, and the card opens into its own progress once it
// takes more than a moment, keeping that height to the end; then it offers the file. One that is
// here already opens, or shows its folder (src/downloads.h).
Rectangle {
    id: row
    objectName: "fileDownload"
    property var file: ({}) // {sha, name, size, mime}
    property real maxWidth: 320

    readonly property var info: d.info
    readonly property bool opensHere: !!info.opensHere
    readonly property bool done: d.phase === "done" && (!!info.saved || !!info.here || !!info.recent)
    readonly property bool going: d.phase !== "" && d.phase !== "done" && !(info.here && opensHere && !info.opened)
    readonly property bool failed: going && d.phase === "failed"
    readonly property bool gone: failed && !info.resumable
    readonly property bool fresh: done && !!info.recent && !!info.opened
    readonly property bool open: (going && !!info.opened && !gone) || fresh
    readonly property bool onDisk: done || (!!info.here && opensHere && !going)
    readonly property bool clickable: !fresh && (!going || d.phase === "stopped" || (failed && !gone))
    readonly property string face: fresh ? "check" : !going || d.phase === "stopped" ? "type" : failed ? "alert"
        : !(info.total > 0) || (d.phase === "running" && !info.started && !(info.received > 0)) ? "arrow" : "percent"

    implicitWidth: open || gone ? Math.min(320, maxWidth) : Math.min(320, maxWidth, Math.max(170, 106 + Math.max(nameText.implicitWidth, statusText.implicitWidth)))
    implicitHeight: 56 + (open ? foot.height + 12 : 0)
    radius: Ui.cardCorner
    clip: true
    readonly property color ground: failed ? Qt.tint(Ui.raised, Qt.alpha(Ui.bad, 0.10)) : Ui.raised
    color: clickable && hover.hovered ? Qt.tint(ground, Ui.lit) : ground
    border.color: failed ? Qt.alpha(Ui.bad, 0.6) : going && d.phase === "running" || clickable && hover.hovered ? Qt.alpha(Ui.accent, 0.45) : Ui.line
    Behavior on implicitHeight { enabled: !Ui.still; NumberAnimation { duration: 220; easing.type: Easing.InOutCubic } }
    Behavior on implicitWidth { enabled: !Ui.still; NumberAnimation { duration: 220; easing.type: Easing.InOutCubic } }
    Behavior on color { ColorAnimation { duration: Ui.normal } }
    Behavior on border.color { ColorAnimation { duration: Ui.normal } }
    Accessible.role: Accessible.Button
    Accessible.name: file.name || ""
    Accessible.description: statusText.text
    Accessible.onPressAction: if (clickable) d.start()
    activeFocusOnTab: Ui.tabStops || activeFocus
    Keys.onReturnPressed: (e) => { if (!e.isAutoRepeat && clickable) d.start() }
    Keys.onSpacePressed: (e) => { if (!e.isAutoRepeat && clickable) d.start() }
    FocusRing { inset: true; corner: row.radius }

    DownloadInfo { id: d; file: row.file }
    HoverHandler { id: hover; cursorShape: row.clickable ? Qt.PointingHandCursor : Qt.ArrowCursor }
    TapHandler { enabled: row.clickable; gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: d.start() }

    FileChip { id: kinds; visible: false; name: row.file.name || ""; mime: row.file.mime || "" } // (its icon by kind of file)

    Rectangle { // what it is, then how far it is
        id: tile
        x: 10; y: 10
        width: 36; height: 36
        radius: Ui.rowCorner
        clip: true
        readonly property bool waiting: d.phase === "waiting" && row.going
        color: row.face === "check" ? Qt.alpha(Ui.ok, 0.14) : row.face === "type" || row.face === "alert" ? Qt.alpha(Ui.bad, 0) : waiting ? Qt.alpha(Ui.warn, 0.14) : Ui.accentSoft
        Behavior on color { ColorAnimation { duration: Ui.normal } }
        Icon { anchors.centerIn: parent; visible: row.face === "type"; name: kinds.kind; size: 21; color: kinds.tint }
        Icon { anchors.centerIn: parent; visible: row.face === "alert"; name: "circle-alert"; size: 20; color: Ui.bad }
        Icon {
            id: arrow
            anchors.horizontalCenter: parent.horizontalCenter
            y: (parent.height - height) / 2 + fall
            property real fall: 0
            visible: row.face === "arrow"
            name: "arrow-down"; size: 20
            color: tile.waiting ? Ui.warn : Ui.accentInk
            SequentialAnimation on fall {
                running: arrow.visible && !tile.waiting && !Ui.still
                loops: Animation.Infinite
                alwaysRunToEnd: true
                NumberAnimation { from: -28; to: 0; duration: 385; easing.type: Easing.OutCubic }
                PauseAnimation { duration: 275 }
                NumberAnimation { from: 0; to: 28; duration: 440; easing.type: Easing.InCubic }
                PropertyAction { value: 0 }
            }
        }
        Text {
            id: percent
            objectName: "filePercent"
            anchors.centerIn: parent
            visible: row.face === "percent"
            textFormat: Text.PlainText
            text: qsTr("%1%").arg(Math.floor(d.fraction * 100))
            color: tile.waiting ? Ui.warn : Ui.accentInk
            font.pixelSize: Ui.fontSmall
            font.weight: Font.Bold
            font.features: ({ "tnum": 1 })
            SequentialAnimation on opacity {
                running: percent.visible && tile.waiting && !Ui.still
                loops: Animation.Infinite
                alwaysRunToEnd: true
                NumberAnimation { from: 1; to: 0.45; duration: 800; easing.type: Easing.InOutQuad }
                NumberAnimation { from: 0.45; to: 1; duration: 800; easing.type: Easing.InOutQuad }
            }
        }
        CheckMark { anchors.centerIn: parent; scale: 1.4; tint: Ui.ok; shown: row.fresh; visible: row.fresh }
    }
    Rectangle { // it is on this computer
        objectName: "fileHere"
        visible: row.onDisk && !row.fresh
        x: 34; y: 34
        width: 16; height: 16; radius: height / 2
        color: Ui.ok
        border.width: 2
        border.color: Ui.raised
        Icon { anchors.centerIn: parent; name: "check"; size: 9; color: Ui.raised }
    }
    Column {
        anchors.left: tile.right
        anchors.leftMargin: 10
        anchors.right: side.left
        anchors.rightMargin: 8
        y: 28 - height / 2
        spacing: 2
        Text {
            id: nameText
            objectName: "fileName"
            textFormat: Text.PlainText
            width: parent.width
            text: row.file.name || ""
            elide: Text.ElideMiddle
            color: Ui.strong
            font.pixelSize: Ui.fontBody
            font.weight: Font.Medium
        }
        Text {
            id: statusText
            objectName: "fileStatus"
            textFormat: Text.PlainText
            width: parent.width
            text: row.fresh ? d.status
                : row.going ? d.status
                : [kinds.ext, row.file.size > 0 ? Ui.fileSize(row.file.size) : "", row.onDisk ? (row.info.saved ? qsTr("in Downloads") : qsTr("on this computer")) : ""].filter((s) => s !== "").join(" · ") || qsTr("File")
            elide: Text.ElideRight
            color: row.failed ? Ui.bad : Ui.muted
            font.pixelSize: Ui.fontSmall
        }
    }
    Item {
        id: side
        x: row.width - width - 12
        y: 14
        width: 28; height: 28
        Icon {
            anchors.centerIn: parent
            visible: !row.going && !row.fresh
            name: !row.onDisk ? "download" : row.opensHere ? "external-link" : "folder"
            size: 15
            color: row.clickable && hover.hovered ? Ui.strong : Ui.muted
        }
        IconButton {
            objectName: "fileStop"
            anchors.fill: parent
            visible: row.going && d.active && row.info.opened && !row.info.saving
            icon: "x"
            tip: qsTr("Stop the download")
            onClicked: d.stop()
        }
        IconButton {
            objectName: "fileResume"
            anchors.fill: parent
            visible: row.going && !d.active && !row.gone
            icon: "rotate-ccw"
            tint: row.failed ? Ui.bad : Ui.text
            tip: d.again
            onClicked: d.start()
        }
    }

    Item { // the bar with its numbers, then what to do with the file
        id: foot
        x: 12; y: 56
        width: row.width - 24
        height: 32
        opacity: row.open ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: Ui.fast } }
        Item {
            anchors.fill: parent
            visible: !row.fresh
            Rectangle {
                id: track
                objectName: "fileBar"
                y: 2
                width: parent.width; height: 6
                radius: height / 2
                color: Ui.fillHot
                readonly property bool moving: row.visible && row.going && d.phase === "running" && !Ui.still
                readonly property bool unknown: d.phase === "running" && (row.face === "arrow" || !(row.info.total > 0))
                readonly property color tint: d.phase === "waiting" ? Ui.warn : d.phase === "stopped" ? Ui.muted : d.phase === "failed" ? Ui.bad : Ui.accent
                Item {
                    objectName: "fileBarFill"
                    clip: true
                    height: parent.height
                    width: track.unknown ? parent.width : parent.width * drawn
                    property real drawn: d.fraction // (not the width: it is the whole bar while the size is unknown)
                    Behavior on drawn { enabled: !Ui.still; NumberAnimation { duration: 400; easing.type: Easing.OutCubic } }
                    Rectangle {
                        id: fill
                        x: track.unknown ? -width * 1.1 + (track.width + width * 1.1) * loop.at : 0
                        width: track.unknown ? track.width * 0.36 : parent.width
                        height: parent.height
                        radius: height / 2
                        visible: !track.unknown || track.moving
                        color: track.tint
                        Behavior on color { ColorAnimation { duration: 300 } }
                    }
                    Rectangle { // a glint along it while bytes come, and only then
                        visible: track.moving && !track.unknown
                        width: 64; height: parent.height
                        x: -width + (track.width + width) * loop.at
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0; color: "#00ffffff" }
                            GradientStop { position: 0.5; color: "#73ffffff" }
                            GradientStop { position: 1; color: "#00ffffff" }
                        }
                    }
                }
                QtObject {
                    id: loop
                    property real at: 0
                }
                NumberAnimation { target: loop; property: "at"; running: track.moving; from: 0; to: 1; duration: 1400; loops: Animation.Infinite; easing.type: Easing.InOutQuad }
            }
            Text {
                id: sizes
                objectName: "fileSizes"
                y: 15
                textFormat: Text.PlainText
                text: d.sizes
                color: Ui.text
                font.pixelSize: Ui.fontSmall
                font.weight: Font.Medium
                font.features: ({ "tnum": 1 })
            }
            Text {
                objectName: "filePace"
                anchors.right: parent.right
                anchors.left: sizes.right
                anchors.leftMargin: 10
                y: 15
                horizontalAlignment: Text.AlignRight
                textFormat: Text.PlainText
                text: d.active ? d.pace : d.again
                elide: Text.ElideRight
                color: d.active ? Ui.muted : Ui.accentInk
                font.pixelSize: Ui.fontSmall
                font.weight: d.active ? Font.Normal : Font.Medium
                font.features: ({ "tnum": 1 })
            }
        }
        PrimaryButton {
            objectName: "fileOpen"
            visible: row.fresh
            implicitHeight: 30
            icon: row.opensHere ? "external-link" : "folder"
            text: row.opensHere ? qsTr("Open") : qsTr("Show in folder")
            onClicked: d.start()
        }
    }
}
