import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Switchboard

// One queued review note in the video viewer's list (VideoViewer.qml): its number, its time (a
// button: seek there; a range: seek to its start and mark it), its mark's icon; on hover or
// keyboard focus, edit and remove, and a grip to drag it to another place (Alt+↑/↓ on a focused
// card too). Under that, the frame with the mark on it (when the note has a mark: a point or an
// area, where the note is about) and the text, four lines at most until "Show more". Editing
// turns the text into a field in place: Enter saves, Esc cancels. Read only (a sent note): no
// buttons.
Rectangle {
    id: nc
    property var note: ({})
    property int number: 1
    property bool current: false   // the playhead is at it (its mark shows on the video)
    property bool editing: false
    property bool readOnly: false
    property real aspect: 16 / 9    // the video's width / height
    property bool flash: false
    signal seekRequested()
    signal editRequested()
    signal removeRequested()
    signal editSaved(string text)
    signal editCancelled()
    signal moveRequested(int by)    // Alt+↑/↓: one place up or down
    signal gripPressed(real y)      // the grip: a drag to another place starts (y in the list)
    signal gripMoved(real y)
    signal gripReleased()
    readonly property bool hasMark: !!note.mark
    readonly property bool range: note.to !== null && note.to !== undefined && note.to > note.at
    property bool more: false
    readonly property bool hot: hover.hovered || activeFocus || editField.activeFocus
    objectName: "videoNoteCard"
    implicitHeight: col.implicitHeight + 20
    radius: Ui.cardCorner
    color: Ui.raised
    border.color: flash ? Ui.accent : Ui.line
    Behavior on border.color { ColorAnimation { duration: Ui.normal } }
    activeFocusOnTab: !readOnly
    Accessible.role: Accessible.ListItem
    Accessible.name: qsTr("Note %1 at %2: %3").arg(number).arg(Ui.videoClock(note.at || 0)).arg(note.text || "")
    Accessible.description: note.mark === "point" ? qsTr("With a point marked on the video") : note.mark === "area" ? qsTr("With an area marked on the video") : ""
    Keys.onPressed: (e) => {
        if (readOnly || editing) return
        if ((e.modifiers & Qt.AltModifier) && (e.key === Qt.Key_Up || e.key === Qt.Key_Down)) {
            nc.moveRequested(e.key === Qt.Key_Up ? -1 : 1)
            e.accepted = true
        } else if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) {
            nc.seekRequested()
            e.accepted = true
        } else if (e.key === Qt.Key_Delete) {
            nc.removeRequested()
            e.accepted = true
        }
    }
    onEditingChanged: if (editing) {
        editField.text = note.text || ""
        Qt.callLater(() => { editField.forceActiveFocus(); editField.cursorPosition = editField.length })
    }
    Timer { id: unflash; interval: 900; onTriggered: nc.flash = false }
    onFlashChanged: if (flash) unflash.restart()

    Rectangle { // the playhead is at it
        visible: nc.current
        x: 0; y: 6; width: 2; height: parent.height - 12
        radius: width / 2
        color: Ui.accent
    }
    HoverHandler { id: hover }

    ColumnLayout {
        id: col
        x: 10; y: 10
        width: parent.width - 20
        spacing: 8
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Item { // the grip
                visible: !nc.readOnly
                implicitWidth: 12; implicitHeight: 20
                Icon { anchors.centerIn: parent; name: "grip-vertical"; size: 14; color: Ui.muted; opacity: nc.hot ? 1 : 0; Behavior on opacity { NumberAnimation { duration: Ui.fast } } }
                MouseArea {
                    anchors.fill: parent
                    anchors.margins: -4
                    cursorShape: Qt.SizeVerCursor
                    preventStealing: true
                    onPressed: (e) => nc.gripPressed(mapToItem(nc.parent, e.x, e.y).y)
                    onPositionChanged: (e) => { if (pressed) nc.gripMoved(mapToItem(nc.parent, e.x, e.y).y) }
                    onReleased: nc.gripReleased()
                    onCanceled: nc.gripReleased()
                }
            }
            Rectangle { // the number
                implicitWidth: 20; implicitHeight: 20; radius: height / 2
                color: Ui.accent
                Text { anchors.centerIn: parent; textFormat: Text.PlainText; text: nc.number; color: Ui.accentText; font.pixelSize: Ui.fontSmall; font.bold: true }
            }
            Rectangle { // the time: a button
                objectName: "videoNoteTime"
                implicitWidth: timeText.implicitWidth + 12
                implicitHeight: timeText.implicitHeight + 4
                radius: Ui.thumbCorner
                color: timeHover.hovered ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.26) : Ui.accentSoft
                Text {
                    id: timeText
                    anchors.centerIn: parent
                    textFormat: Text.PlainText
                    text: nc.range ? Ui.videoClock(nc.note.at) + "–" + Ui.videoClock(nc.note.to) : Ui.videoClock(nc.note.at || 0)
                    color: Ui.accentInk
                    font.family: Ui.mono
                    font.pixelSize: Ui.fontSmall
                }
                Accessible.role: Accessible.Button
                Accessible.name: nc.range ? qsTr("Go to the start and mark the range") : qsTr("Go to this moment")
                Accessible.onPressAction: nc.seekRequested()
                HoverHandler { id: timeHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: nc.seekRequested() }
                Tip.shown: timeHover.hovered
                Tip.text: nc.range ? qsTr("Go to the start and mark the range") : qsTr("Go to this moment")
            }
            Icon {
                visible: nc.hasMark
                name: nc.note.mark === "point" ? "crosshair" : "square-dashed"
                size: 14
                color: Ui.muted
            }
            Item { Layout.fillWidth: true }
            IconButton {
                objectName: "videoNoteEdit"
                visible: !nc.readOnly && !nc.editing
                opacity: nc.hot ? 1 : 0
                implicitWidth: 24; implicitHeight: 24
                icon: "pencil"; iconSize: 13
                tip: qsTr("Edit the note")
                onClicked: nc.editRequested()
            }
            IconButton {
                objectName: "videoNoteRemove"
                visible: !nc.readOnly && !nc.editing
                opacity: nc.hot ? 1 : 0
                implicitWidth: 24; implicitHeight: 24
                icon: "trash-2"; iconSize: 13
                hoverTint: Ui.bad
                tip: qsTr("Remove the note"); keys: "Delete"
                onClicked: nc.removeRequested()
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            Rectangle { // the frame, with the mark on it
                objectName: "videoNoteThumb"
                visible: nc.hasMark
                Layout.alignment: Qt.AlignTop
                implicitWidth: 96; implicitHeight: 54
                radius: Ui.thumbCorner
                color: "black"
                clip: true
                Image {
                    id: thumb
                    anchors.fill: parent
                    source: nc.note.thumb || ""
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    cache: false
                }
                VideoShape { // over the picture, where it was put
                    readonly property real pw: thumb.paintedWidth > 0 ? thumb.paintedWidth : (nc.aspect >= 96 / 54 ? 96 : 54 * nc.aspect)
                    readonly property real ph: thumb.paintedHeight > 0 ? thumb.paintedHeight : (nc.aspect >= 96 / 54 ? 96 / nc.aspect : 54)
                    x: (96 - pw) / 2; y: (54 - ph) / 2
                    width: pw; height: ph
                    shape: nc.note
                    small: true
                    stroke: 1.5
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignTop
                spacing: 2
                Text {
                    id: body
                    visible: !nc.editing
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: nc.note.text || ""
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody
                    wrapMode: Text.Wrap
                    maximumLineCount: nc.more ? 1000 : 4
                    elide: Text.ElideRight
                    lineHeight: 1.1
                }
                Text {
                    visible: !nc.editing && (body.truncated || nc.more)
                    textFormat: Text.PlainText
                    text: nc.more ? qsTr("Show less") : qsTr("Show more")
                    color: Ui.accentInk
                    font.pixelSize: Ui.fontSmall
                    Accessible.role: Accessible.Button
                    Accessible.name: text
                    Accessible.onPressAction: nc.more = !nc.more
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: nc.more = !nc.more }
                }
                TextArea {
                    id: editField
                    objectName: "videoNoteEditField"
                    visible: nc.editing
                    Layout.fillWidth: true
                    wrapMode: TextEdit.Wrap
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody
                    selectionColor: Ui.selection
                    leftPadding: 6; rightPadding: 6; topPadding: 4; bottomPadding: 4
                    background: Rectangle { radius: Ui.rowCorner; color: Ui.bg; border.color: editField.activeFocus ? Ui.accent : Ui.line }
                    Keys.onPressed: (e) => {
                        if ((e.key === Qt.Key_Return || e.key === Qt.Key_Enter) && !(e.modifiers & Qt.ShiftModifier)) {
                            e.accepted = true
                            if (editField.text.trim() !== "") nc.editSaved(editField.text.trim())
                        } else if (e.key === Qt.Key_Escape) {
                            e.accepted = true
                            nc.editCancelled()
                        }
                    }
                }
                Text {
                    visible: nc.editing
                    textFormat: Text.PlainText
                    text: nc.hasMark ? qsTr("Enter saves, Esc cancels. Drag the mark on the video to move it.") : qsTr("Enter saves, Esc cancels")
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
            }
        }
    }
}
