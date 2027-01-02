import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Switchboard

// The comments that wait on a design canvas, over it: each with its part, its text, Edit and
// Remove (with Undo), and the button that sends them all as one message. That press is the
// confirmation: nothing leaves before it.
FocusScope {
    id: list
    property var queue: null // CanvasQueue
    property int latest: 0   // the canvas's newest version
    property bool open: false
    property string justAdded: "" // the comment that was still open at "Review and send"
    property int keepClear: 0 // (the bar under it: the card never covers the button that opened it, so a double click there can't send)
    readonly property int count: queue ? queue.count : 0
    readonly property var versions: queue ? queue.items.map(c => c.version).filter((v, i, all) => all.indexOf(v) === i) : []
    readonly property bool mixed: versions.length > 1
    signal editRequested(string uid)
    signal closeRequested()
    onOpenChanged: {
        if (open) {
            list.forceActiveFocus()
            rows.contentY = 0
        } else {
            justAdded = ""
            if (queue)
                queue.removed = null
        }
    }

    visible: opacity > 0
    opacity: open ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: Ui.fast } }

    Rectangle { // what's under it, out of reach while it's open: a click there closes it
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, Ui.light ? 0.28 : 0.5)
        MouseArea { anchors.fill: parent; enabled: list.open; hoverEnabled: true; onClicked: (e) => { if (e.y < list.height - list.keepClear) list.closeRequested() } }
    }
    SoftShadow {
        x: card.x; y: card.y; width: card.width; height: card.height
        radius: card.radius
        offsetY: 8
        blur: 28
        color: Qt.rgba(0, 0, 0, Ui.light ? 0.18 : 0.5)
    }
    Rectangle {
        id: card
        objectName: "canvasQueueCard"
        enabled: list.open // (fading out, it's in no one's way)
        readonly property real room: list.height - list.keepClear - 24
        anchors.horizontalCenter: parent.horizontalCenter
        y: list.height - list.keepClear - 12 - height
        width: Math.min(560, list.width - 24)
        height: Math.min(room, body.implicitHeight + 28)
        radius: Ui.cardCorner
        color: Ui.raised
        border.color: Ui.line
        MouseArea { anchors.fill: parent; hoverEnabled: true }

        ColumnLayout {
            id: body
            anchors.fill: parent
            anchors.margins: 14
            spacing: 10

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Column {
                    Layout.fillWidth: true
                    Layout.leftMargin: 2
                    spacing: 2
                    Text { textFormat: Text.PlainText; text: qsTr("Review comments"); color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.Bold }
                    Text {
                        objectName: "canvasQueueTo"
                        width: parent.width
                        textFormat: Text.PlainText
                        text: list.queue && list.queue.to.id ? qsTr("They go to %1 as one message.").arg(list.queue.to.title) : qsTr("No chat to send to")
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                        elide: Text.ElideRight
                    }
                }
                CloseButton { objectName: "canvasQueueClose"; Layout.alignment: Qt.AlignTop; onClicked: list.closeRequested() }
            }
            RowLayout { // they're on an older version than the newest: said once when it's the same one
                objectName: "canvasQueueVersion"
                visible: !list.mixed && list.versions.length === 1 && list.versions[0] < list.latest
                Layout.fillWidth: true
                Layout.leftMargin: 2
                spacing: 6
                Icon { name: "info"; size: 13; color: Ui.muted }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: qsTr("Written on v%1; newest is v%2. The message names v%1.").arg(list.versions[0] || 1).arg(list.latest)
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                    wrapMode: Text.Wrap
                }
            }

            Flickable {
                id: rows
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: col.implicitHeight
                Layout.minimumHeight: Math.min(col.implicitHeight, 60)
                contentWidth: width
                contentHeight: col.implicitHeight
                clip: contentHeight > height
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: rows.contentHeight > rows.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff }
                Column {
                    id: col
                    width: rows.width
                    spacing: 8
                    Repeater {
                        model: KeyedModel { key: "uid"; rows: list.queue ? list.queue.items : [] }
                        Rectangle {
                            id: row
                            required property var modelData
                            objectName: "canvasQueueRow"
                            readonly property bool locked: !!list.queue && list.queue.locked(modelData.uid)
                            readonly property bool blocking: !!list.queue && !!list.queue.blocked && list.queue.blocked.uids.indexOf(modelData.uid) >= 0
                            readonly property bool added: list.justAdded === modelData.uid
                            readonly property bool whole: /^[A-Z]$/.test(modelData.id)
                            width: col.width
                            height: inner.implicitHeight + 20
                            radius: Ui.rowCorner
                            color: Ui.fill
                            border.color: added ? Ui.accent : Ui.line
                            Column {
                                id: inner
                                x: 12; y: 10
                                width: parent.width - 24
                                spacing: 6
                                RowLayout {
                                    width: parent.width
                                    spacing: 8
                                    Rectangle {
                                        implicitWidth: partId.implicitWidth + 10
                                        implicitHeight: partId.implicitHeight + 4
                                        radius: Ui.thumbCorner
                                        color: Ui.accentSoft
                                        Text { id: partId; anchors.centerIn: parent; textFormat: Text.PlainText; text: row.modelData.id; color: Ui.accentInk; font.family: Ui.mono; font.pixelSize: Ui.fontSmall; font.weight: Font.Bold }
                                    }
                                    Text {
                                        Layout.maximumWidth: row.width - 210 // (room for the version and the buttons)
                                        textFormat: Text.PlainText
                                        text: row.whole ? qsTr("%1 · whole artboard").arg(row.modelData.label || row.modelData.id) : (row.modelData.label || qsTr("Region %1").arg(row.modelData.id))
                                        color: Ui.strong
                                        font.pixelSize: Ui.fontBody
                                        font.weight: Font.DemiBold
                                        elide: Text.ElideRight
                                    }
                                    Text { textFormat: Text.PlainText; text: "v" + row.modelData.version; color: Ui.muted; font.family: Ui.mono; font.pixelSize: Ui.fontSmall }
                                    Icon { visible: row.blocking; name: "circle-alert"; size: 14; color: Ui.bad }
                                    Item { Layout.fillWidth: true }
                                    IconButton {
                                        objectName: "canvasQueueEdit"
                                        implicitWidth: 28; implicitHeight: 28
                                        icon: "pencil"; iconSize: 14
                                        enabled: !row.locked
                                        opacity: enabled ? 1 : 0.3
                                        tip: qsTr("Edit")
                                        onClicked: list.editRequested(row.modelData.uid)
                                    }
                                    IconButton {
                                        objectName: "canvasQueueRemove"
                                        implicitWidth: 28; implicitHeight: 28
                                        icon: "trash-2"; iconSize: 14
                                        hoverTint: Ui.bad
                                        enabled: !row.locked
                                        opacity: enabled ? 1 : 0.3
                                        tip: qsTr("Remove")
                                        onClicked: list.queue.remove(row.modelData.uid)
                                    }
                                }
                                TextEdit {
                                    id: words
                                    objectName: "canvasQueueText"
                                    width: parent.width
                                    textFormat: TextEdit.PlainText
                                    text: row.modelData.text
                                    color: Ui.text
                                    font.pixelSize: Ui.fontBody
                                    wrapMode: TextEdit.Wrap
                                    readOnly: true
                                    activeFocusOnPress: false
                                    Mentions {
                                        document: words.textDocument
                                        mentions: row.modelData.mentions || []
                                        known: backend.models.map(m => m.id)
                                        checkKnown: backend.modelsLoaded
                                        tint: Ui.accentInk
                                        fill: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.18)
                                        goneTint: Ui.bad
                                        goneUnderline: Ui.bad
                                    }
                                }
                                Text { // (each on its own version: said on each that isn't the newest)
                                    visible: list.mixed && row.modelData.version < list.latest
                                    width: parent.width
                                    textFormat: Text.PlainText
                                    text: qsTr("Written on v%1; newest is v%2").arg(row.modelData.version).arg(list.latest)
                                    color: Ui.muted
                                    font.pixelSize: Ui.fontSmall
                                    wrapMode: Text.Wrap
                                }
                                Text {
                                    visible: row.added
                                    textFormat: Text.PlainText
                                    text: qsTr("Was still open, so it was added")
                                    color: Ui.accentInk
                                    font.pixelSize: Ui.fontSmall
                                }
                            }
                        }
                    }
                }
            }

            Rectangle { // the last one removed, until something else happens
                objectName: "canvasQueueRemoved"
                visible: !!list.queue && !!list.queue.removed
                Layout.fillWidth: true
                implicitHeight: 38
                radius: Ui.rowCorner
                color: "transparent"
                border.color: Ui.line
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 4
                    Text { Layout.fillWidth: true; textFormat: Text.PlainText; text: list.queue && list.queue.removed ? qsTr("Comment on %1 removed").arg(list.queue.removed.item.id) : ""; color: Ui.text; font.pixelSize: Ui.fontBody; elide: Text.ElideRight }
                    PrimaryButton { objectName: "canvasQueueUndo"; quiet: true; flat: true; implicitHeight: 30; text: qsTr("Undo"); onClicked: list.queue.undo() }
                }
            }
            Rectangle { // why they can't go as they are
                objectName: "canvasQueueBlocked"
                visible: !!list.queue && !!list.queue.blocked
                Layout.fillWidth: true
                implicitHeight: whyRow.implicitHeight + 16
                radius: Ui.rowCorner
                color: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.14)
                Accessible.role: Accessible.AlertMessage
                Accessible.name: why.text
                RowLayout {
                    id: whyRow
                    x: 12; y: 8
                    width: parent.width - 24
                    spacing: 8
                    Icon { name: "triangle-alert"; size: 14; color: Ui.bad; Layout.alignment: Qt.AlignTop; Layout.topMargin: 1 }
                    Text { id: why; objectName: "canvasQueueWhy"; Layout.fillWidth: true; textFormat: Text.PlainText; text: list.queue && list.queue.blocked ? list.queue.blocked.text : ""; color: Ui.strong; font.pixelSize: Ui.fontBody; wrapMode: Text.Wrap }
                }
            }
            RowLayout { // the last send failed
                objectName: "canvasQueueError"
                visible: !!list.queue && list.queue.error !== ""
                Layout.fillWidth: true
                Layout.leftMargin: 2
                spacing: 6
                Accessible.role: Accessible.AlertMessage
                Accessible.name: failed.text
                Icon { name: "circle-alert"; size: 13; color: Ui.bad; Layout.alignment: Qt.AlignTop; Layout.topMargin: 1 }
                Text {
                    id: failed
                    objectName: "canvasQueueErrorText"
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    readonly property string said: list.queue ? list.queue.error.replace(/\.\s*$/, "") : ""
                    text: list.count === 1 ? qsTr("Not sent: %1. It is kept.").arg(said) : list.count === 2 ? qsTr("Not sent: %1. Both are kept.").arg(said) : qsTr("Not sent: %2. All %1 are kept.").arg(list.count).arg(said)
                    color: Ui.bad
                    font.pixelSize: Ui.fontBody
                    wrapMode: Text.Wrap
                    maximumLineCount: 3
                    elide: Text.ElideRight
                }
            }
            PrimaryButton {
                objectName: "canvasQueueSend"
                readonly property bool again: !!list.queue && list.queue.error !== ""
                Layout.fillWidth: true
                implicitHeight: 38
                visible: list.count > 0
                enabled: !!list.queue && !list.queue.blocked
                busy: !!list.queue && list.queue.sending
                icon: again ? "rotate-ccw" : "send"
                text: again ? qsTr("Try again")
                    : !list.queue || !list.queue.to.id ? (list.count === 1 ? qsTr("Send 1 comment") : qsTr("Send %1 comments").arg(list.count))
                    : list.count === 1 ? qsTr("Send 1 comment to %1").arg(shortTitle) : qsTr("Send %1 comments to %2").arg(list.count).arg(shortTitle)
                readonly property string shortTitle: { const t = list.queue ? list.queue.to.title : ""; return t.length > 40 ? t.slice(0, 39).trim() + "…" : t }
                onClicked: list.queue.send()
            }
        }
    }
}
