import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The design canvas's Feedback panel, beside the canvas in the artifact view. The page (an
// agent's HTML, in the sandbox) only says which regions are picked (ArtifactPanel hears it
// over the sb-canvas bridge); the notes, the message and the send are the app's own, so the
// page can never put words in a chat. One message goes to the chat that made the canvas:
//
//   Feedback on [Title](artifact:<id>) v3:
//
//   A3: the note
//   C2
//
//   Anything else the user wrote.
Rectangle {
    id: fb
    property var regions: []        // [{id, board, label}], in the order they were picked
    property var boards: []         // [{id, title}]
    property var notes: ({})        // region id → note (kept across versions and reloads)
    property string message: ""
    property string targetId: ""    // the chat the feedback goes to
    property string targetTitle: ""
    property string focusId: ""     // a region just picked: its note takes the keyboard
    property bool busy: false
    property string sentTo: ""      // "Sent to …" for a moment after a send
    property string sentId: ""
    readonly property bool dirty: message.trim() !== "" || regions.some(r => (notes[r.id] || "").trim() !== "")
    readonly property bool canSend: !busy && targetId !== "" && (regions.length > 0 || message.trim() !== "")
    signal focusRegion(string id)
    signal removeRegion(string id)
    signal clearAll()
    signal openChat(string id)

    implicitWidth: 320
    color: Ui.sidebar
    Rectangle { width: 1; height: parent.height; color: Ui.line }

    function boardTitle(id) {
        const b = boards.find(x => x.id === id)
        return b ? b.title : id
    }
    function setNote(id, text) {
        const n = Object.assign({}, notes)
        n[id] = text
        notes = n
    }
    // The message: ids and the user's own words only. Labels and artboard titles come from
    // the page: they're shown here, never sent.
    function compose(title, artifactId, version) {
        const lines = regions.map(r => {
            const note = (notes[r.id] || "").trim().replace(/\n+/g, "\n    ")
            return note ? r.id + ": " + note : r.id
        })
        let text = qsTr("Feedback on [%1](artifact:%2) v%3:").arg(title.replace(/[\[\]]/g, "")).arg(artifactId).arg(version)
        if (lines.length)
            text += "\n\n" + lines.join("\n")
        if (message.trim() !== "")
            text += "\n\n" + message.trim()
        return text
    }
    function reset() {
        notes = ({})
        message = ""
        noteBox.text = ""
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 1
        spacing: 0

        RowLayout { // head
            Layout.fillWidth: true
            Layout.preferredHeight: 40
            Layout.leftMargin: 14
            Layout.rightMargin: 8
            spacing: 8
            Text { textFormat: Text.PlainText; text: qsTr("Feedback"); color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
            Text { textFormat: Text.PlainText; text: fb.regions.length || ""; color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono }
            Item { Layout.fillWidth: true }
            PrimaryButton {
                objectName: "canvasFeedbackClear"
                visible: fb.regions.length > 0
                quiet: true; flat: true
                text: qsTr("Clear")
                onClicked: fb.clearAll()
            }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }

        Item { // the picked regions, or how to pick one
            Layout.fillWidth: true
            Layout.fillHeight: true

            Column {
                anchors.centerIn: parent
                width: parent.width - 48
                spacing: 10
                visible: fb.regions.length === 0
                Icon { anchors.horizontalCenter: parent.horizontalCenter; name: "message-square-text"; size: 22; color: Ui.muted }
                Text {
                    width: parent.width
                    textFormat: Text.PlainText
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: qsTr("Click a part of the design to comment on it. Shift+drag picks several.")
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall + 1
                    lineHeight: 1.2
                }
            }

            ListView {
                id: list
                objectName: "canvasFeedbackList"
                anchors.fill: parent
                clip: true
                model: fb.regions
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                onCountChanged: if (fb.focusId !== "") positionViewAtEnd()
                delegate: Item {
                    id: row
                    required property var modelData
                    width: list.width
                    implicitHeight: rowCol.implicitHeight + 20
                    HoverHandler { id: rowHover }
                    Rectangle { anchors.fill: parent; color: rowHover.hovered || note.activeFocus ? Ui.surface : "transparent" }
                    Column {
                        id: rowCol
                        x: 14
                        y: 10
                        width: parent.width - 28
                        spacing: 6
                        RowLayout {
                            width: parent.width
                            spacing: 8
                            Rectangle { // the region's id: a click shows it on the canvas
                                implicitWidth: idText.implicitWidth + 12
                                implicitHeight: idText.implicitHeight + 4
                                radius: Math.min(3, Ui.radius)
                                color: Ui.accentSoft
                                Text { id: idText; anchors.centerIn: parent; textFormat: Text.PlainText; text: row.modelData.id; color: Ui.accent; font.family: Ui.mono; font.pixelSize: Ui.fontSmall; font.weight: Font.DemiBold }
                                TapHandler { onTapped: fb.focusRegion(row.modelData.id) }
                                HoverHandler { cursorShape: Qt.PointingHandCursor }
                            }
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: row.modelData.label || ""
                                color: Ui.strong
                                font.pixelSize: Ui.fontSmall + 1
                                elide: Text.ElideRight
                                TapHandler { onTapped: fb.focusRegion(row.modelData.id) }
                            }
                            Text {
                                Layout.maximumWidth: 110
                                textFormat: Text.PlainText
                                text: fb.boardTitle(row.modelData.board)
                                color: Ui.muted
                                font.pixelSize: Ui.fontSmall
                                elide: Text.ElideRight
                            }
                            IconButton {
                                icon: "x"
                                iconSize: 14
                                tip: qsTr("Remove")
                                opacity: rowHover.hovered || note.activeFocus ? 1 : 0
                                onClicked: fb.removeRegion(row.modelData.id)
                            }
                        }
                        TextArea {
                            id: note
                            width: parent.width
                            objectName: "canvasNote"
                            text: fb.notes[row.modelData.id] || ""
                            placeholderText: qsTr("Note for %1").arg(row.modelData.id)
                            placeholderTextColor: Ui.muted
                            color: Ui.text
                            font.pixelSize: Ui.fontSmall + 1
                            wrapMode: TextEdit.Wrap
                            selectionColor: Ui.selection
                            leftPadding: 8; rightPadding: 8; topPadding: 6; bottomPadding: 6
                            background: Rectangle {
                                color: Ui.bg
                                radius: Math.min(4, Ui.radius)
                                border.color: note.activeFocus ? Ui.accent : Ui.line
                            }
                            onTextChanged: if (text !== (fb.notes[row.modelData.id] || "")) fb.setNote(row.modelData.id, text)
                            Keys.onEscapePressed: (e) => { note.focus = false; e.accepted = true }
                            Component.onCompleted: if (row.modelData.id === fb.focusId) { forceActiveFocus(); fb.focusId = "" }
                        }
                    }
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Ui.line; opacity: 0.6 }
                }
            }
        }

        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }

        ColumnLayout { // the message and the send
            Layout.fillWidth: true
            Layout.margins: 12
            spacing: 8
            ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(120, Math.max(56, noteBox.implicitHeight))
                TextArea {
                    id: noteBox
                    objectName: "canvasMessage"
                    placeholderText: qsTr("Anything else? (optional)")
                    placeholderTextColor: Ui.muted
                    color: Ui.text
                    font.pixelSize: Ui.fontSmall + 1
                    wrapMode: TextEdit.Wrap
                    selectionColor: Ui.selection
                    leftPadding: 8; rightPadding: 8; topPadding: 6; bottomPadding: 6
                    background: Rectangle { color: Ui.bg; radius: Math.min(4, Ui.radius); border.color: noteBox.activeFocus ? Ui.accent : Ui.line }
                    onTextChanged: fb.message = text
                    Keys.onEscapePressed: (e) => { noteBox.focus = false; e.accepted = true }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: fb.sentTo !== "" ? qsTr("Sent to %1").arg(fb.sentTo)
                        : fb.targetId === "" ? qsTr("No chat to send to")
                        : qsTr("Goes to %1").arg(fb.targetTitle)
                    color: fb.sentTo !== "" ? Ui.ok : Ui.muted
                    font.pixelSize: Ui.fontSmall
                    elide: Text.ElideRight
                }
                Text {
                    visible: fb.sentTo !== ""
                    textFormat: Text.PlainText
                    text: qsTr("Open chat")
                    color: Ui.link
                    font.pixelSize: Ui.fontSmall
                    TapHandler { onTapped: fb.openChat(fb.sentId) }
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Text { textFormat: Text.PlainText; text: "Ctrl+Enter"; color: Ui.muted; font.family: Ui.mono; font.pixelSize: Ui.fontSmall }
                Item { Layout.fillWidth: true }
                PrimaryButton {
                    objectName: "canvasSend"
                    icon: "send"
                    text: qsTr("Send feedback")
                    enabled: fb.canSend
                    busy: fb.busy
                    onClicked: fb.sendRequested()
                }
            }
        }
    }
    signal sendRequested()
    Timer { id: sentFade; interval: 4000; onTriggered: fb.sentTo = "" }
    function showSent(title, id) { sentTo = title; sentId = id; sentFade.restart() }
}
