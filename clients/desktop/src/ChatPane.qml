import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The open chat: header, live todos, the transcript, and the composer.
Rectangle {
    id: pane
    color: Ui.bg
    signal pickModel()
    signal openImage(string url)
    property alias composer: input
    readonly property var t: backend.thread
    readonly property bool working: t.status === "running" || t.status === "starting"

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        visible: backend.threadId !== ""

        // ---- header ----
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 52
            color: Ui.bg
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 20
                anchors.rightMargin: 14
                spacing: 10
                // back to parent for helpers
                Chip {
                    visible: (pane.t.parent_id || "") !== ""
                    text: "‹ " + qsTr("parent")
                    tint: Ui.link
                    filled: true
                    clickable: true
                    onClicked: backend.selectThread(pane.t.parent_id)
                }
                Column {
                    Layout.fillWidth: true
                    spacing: 1
                    Text {
                        width: parent.width
                        text: pane.t.kind === "sub" ? qsTr("Helper · %1").arg(pane.t.role) : (pane.t.title || "")
                        color: Ui.strong
                        font.pixelSize: Ui.fontLarge
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }
                    Row {
                        spacing: 6
                        StatusLamp { status: pane.t.status || "idle"; anchors.verticalCenter: parent.verticalCenter }
                        Text {
                            text: ({ running: qsTr("working"), starting: qsTr("starting container…"), idle: qsTr("ready"),
                                     done: qsTr("finished"), stopped: qsTr("stopped"), error: qsTr("error") })[pane.t.status] || ""
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall
                        }
                        Text { text: "·  " + (pane.t.branch || ""); color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono; visible: !!pane.t.branch }
                    }
                }
                // model chip → picker
                Rectangle {
                    implicitWidth: modelLabel.implicitWidth + 30
                    implicitHeight: 30
                    radius: Math.max(Ui.smallRadius, 4)
                    color: mHover.hovered ? Ui.selection : Ui.surface
                    border.color: Ui.line
                    Behavior on color { ColorAnimation { duration: Ui.fast } }
                    Row {
                        anchors.centerIn: parent
                        spacing: 6
                        Text { id: modelLabel; text: (backend.models, backend.providers, backend.modelLabel(pane.t.model_id || "")); color: Ui.strong; font.pixelSize: Ui.fontSmall + 1 }
                        Text { text: "⌄"; color: Ui.muted; font.pixelSize: Ui.fontSmall }
                    }
                    HoverHandler { id: mHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: pane.pickModel() }
                    ToolTip.visible: mHover.hovered
                    ToolTip.text: qsTr("Switch model (Ctrl+K)")
                    ToolTip.delay: 500
                }
                IconButton {
                    glyph: "■"
                    tip: qsTr("Stop this chat and its helpers (Ctrl+Shift+.)")
                    tint: Ui.bad
                    visible: pane.working
                    onClicked: backend.stop(true)
                }
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Ui.line }
        }

        TodoBar { Layout.fillWidth: true }

        // ---- transcript ----
        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: backend.chat
            spacing: 4
            topMargin: 18
            bottomMargin: 18
            boundsBehavior: Flickable.StopAtBounds
            cacheBuffer: 1600
            ScrollBar.vertical: ScrollBar { id: vbar; policy: ScrollBar.AsNeeded }
            // Stick to the bottom while the user is there; leave them alone when they
            // scroll up (by wheel, drag, flick or the scrollbar).
            property bool atEnd: true
            onContentYChanged: if (moving || dragging || vbar.pressed) atEnd = (contentY + height >= contentHeight - 40)
            onContentHeightChanged: if (atEnd && !moving) Qt.callLater(() => list.positionViewAtEnd())
            onCountChanged: if (atEnd && !moving) Qt.callLater(() => list.positionViewAtEnd())
            Connections {
                target: backend
                function onThreadSelected() { list.atEnd = true; Qt.callLater(() => list.positionViewAtEnd()) }
            }
            add: Transition {
                NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }
            }
            delegate: MessageDelegate {
                columnWidth: 760
                onOpenThread: (id) => backend.selectThread(id)
                onOpenImage: (url) => pane.openImage(url)
            }

            // jump-to-latest pill
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: list.atEnd ? -40 : 14
                opacity: list.atEnd ? 0 : 1
                width: jl.implicitWidth + 24; height: 28
                radius: 14
                color: Ui.raised
                border.color: Ui.line
                Behavior on anchors.bottomMargin { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                Text { id: jl; anchors.centerIn: parent; text: qsTr("↓ Latest"); color: Ui.strong; font.pixelSize: Ui.fontSmall }
                TapHandler { onTapped: { list.atEnd = true; list.positionViewAtEnd() } }
                HoverHandler { cursorShape: Qt.PointingHandCursor }
            }

            // empty transcript
            Column {
                anchors.centerIn: parent
                spacing: 8
                visible: list.count === 0
                opacity: visible ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: Ui.slow } }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: pane.t.kind === "orchestrator" ? qsTr("Tell the orchestrator what you want built.") : qsTr("What should we work on?")
                    color: Ui.strong
                    font.pixelSize: Ui.fontTitle
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: pane.t.kind === "orchestrator"
                          ? qsTr("It plans, starts helpers in their own containers, and merges their work.")
                          : qsTr("Runs in its own container on branch %1.").arg(pane.t.branch || "sb/…")
                    color: Ui.muted
                    font.pixelSize: Ui.fontBody
                }
            }
        }

        // ---- composer ----
        Item {
            Layout.fillWidth: true
            implicitHeight: box.height + 24
            Rectangle {
                id: box
                anchors.horizontalCenter: parent.horizontalCenter
                y: 6
                width: Math.min(784, parent.width - 32)
                height: Math.min(Math.max(input.implicitHeight + 20, 52), 220)
                radius: Math.max(Ui.radius, 10)
                color: Ui.surface
                border.color: input.activeFocus ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.7) : Ui.line
                Behavior on border.color { ColorAnimation { duration: Ui.normal } }
                Behavior on height { NumberAnimation { duration: Ui.fast; easing.type: Easing.OutCubic } }
                ScrollView {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 48
                    anchors.topMargin: 4
                    anchors.bottomMargin: 4
                    TextArea {
                        id: input
                        placeholderText: pane.working ? qsTr("Message — delivered when the agent finishes its step") : qsTr("Message  (Enter to send, Shift+Enter for a new line)")
                        placeholderTextColor: Ui.muted
                        color: Ui.strong
                        font.pixelSize: Ui.fontBody + 1
                        wrapMode: TextEdit.Wrap
                        background: null
                        selectionColor: Ui.selection
                        Keys.onPressed: (e) => {
                            if ((e.key === Qt.Key_Return || e.key === Qt.Key_Enter) && !(e.modifiers & Qt.ShiftModifier)) {
                                pane.send()
                                e.accepted = true
                            }
                        }
                    }
                }
                Rectangle {
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.margins: 9
                    width: 32; height: 32
                    radius: 16
                    color: input.text.trim() !== "" ? Ui.accent : Ui.selection
                    scale: sendTap.pressed ? 0.92 : 1
                    Behavior on color { ColorAnimation { duration: Ui.normal } }
                    Behavior on scale { NumberAnimation { duration: Ui.fast } }
                    Text { anchors.centerIn: parent; text: "↑"; color: input.text.trim() !== "" ? Ui.accentText : Ui.muted; font.pixelSize: 16; font.bold: true }
                    TapHandler { id: sendTap; onTapped: pane.send() }
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                }
            }
        }
    }

    Connections {
        target: backend
        // A failed send gives the text back instead of losing it.
        function onMessageFailed(text, error) { if (input.text.trim() === "") input.text = text }
    }

    function send() {
        const text = input.text.trim()
        if (text === "")
            return
        backend.sendMessage(text)
        input.text = ""
        list.atEnd = true
    }

    // ---- no chat selected ----
    Column {
        anchors.centerIn: parent
        spacing: 12
        visible: backend.threadId === "" && backend.projectId !== ""
        Text { anchors.horizontalCenter: parent.horizontalCenter; text: backend.project.name || ""; color: Ui.strong; font.pixelSize: Ui.fontTitle + 4; font.weight: Font.DemiBold }
        Text { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("Start a chat, or an orchestrator that runs helpers for you."); color: Ui.muted; font.pixelSize: Ui.fontBody }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 10
            PrimaryButton { text: qsTr("New chat"); quiet: true; onClicked: backend.newChat("chat", "") }
            PrimaryButton { text: qsTr("Start orchestrator"); onClicked: backend.newChat("orchestrator", "") }
        }
    }
}
