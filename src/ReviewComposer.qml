import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The inline comment box under a diff line: Markdown, Ctrl+Enter adds it to the review,
// Ctrl+Shift+Enter sends it to the agent at once, Esc cancels (twice when there's text).
// Its text lives in Review.composers (one box per file), so it survives closing the panel and
// switching files. stale: the branch moved and its lines aren't in the diff any more; it then
// sits at the end of the file and attaches to the lines it was opened on.
Item {
    id: box
    property var composer: null  // its Review.composers entry: {repo, path, side, line_start, line_end, text, ...}
    property bool stale: false
    property int drafts: 0
    property bool busy: false
    property bool preview: false
    property bool armedCancel: false
    signal cancelled()
    signal submitted()
    implicitHeight: card.height + 16
    readonly property string text: area.text

    function add() {
        if (busy || area.text.trim() === "") return
        busy = true
        Review.addDraft(composer, area.text, (err) => { busy = false; if (!err) box.submitted() })
    }
    function sendNow() {
        if (busy || area.text.trim() === "") return
        busy = true
        Review.sendNow(composer, area.text, (err) => { busy = false; if (!err) box.submitted() })
    }
    function cancel() {
        if (area.text.trim() !== "" && !armedCancel) { armedCancel = true; disarm.restart(); return }
        cancelled()
    }
    Timer { id: disarm; interval: 2500; onTriggered: box.armedCancel = false }

    // a gentle drop-in
    opacity: 0
    transform: Translate { id: drop; y: -6 }
    // focus only when the box opens, not when the diff rebuilds it (a reload, scrolling back)
    Component.onCompleted: {
        appear.start()
        if (composer && composer.fresh && !stale) {
            composer.fresh = false
            area.forceActiveFocus()
            area.cursorPosition = area.text.length
        }
    }
    ParallelAnimation {
        id: appear
        NumberAnimation { target: box; property: "opacity"; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }
        NumberAnimation { target: drop; property: "y"; to: 0; duration: Ui.normal; easing.type: Easing.OutCubic }
    }

    Rectangle {
        id: card
        x: 12
        y: 8
        width: parent.width - 24
        height: col.implicitHeight + 24
        radius: Math.max(Ui.radius, 8)
        color: Ui.surface
        border.color: area.activeFocus ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.7) : Ui.line
        Behavior on border.color { ColorAnimation { duration: Ui.normal } }
        Behavior on height { NumberAnimation { duration: Ui.fast; easing.type: Easing.OutCubic } }

        ColumnLayout {
            id: col
            x: 12
            y: 12
            width: parent.width - 24
            spacing: 8

            RowLayout { // the branch moved under the box
                Layout.fillWidth: true
                visible: box.stale
                spacing: 8
                Icon { name: "triangle-alert"; size: 14; color: Ui.warn; Layout.alignment: Qt.AlignTop }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: Ui.warn
                    font.pixelSize: Ui.fontSmall + 1
                    text: qsTr("The code moved; this comment will attach to the old lines. Cancel it, or press + on a line to move it there (your text stays).")
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Icon { name: "message-square-plus"; size: 14; color: Ui.accent }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody
                    font.weight: Font.DemiBold
                    text: !box.composer ? "" : (box.composer.line_end > box.composer.line_start
                          ? qsTr("Comment on lines %1–%2").arg(box.composer.line_start).arg(box.composer.line_end)
                          : qsTr("Comment on line %1").arg(box.composer.line_start))
                          + (box.composer.side === "old" ? qsTr(" (removed)") : "")
                }
                IconButton {
                    icon: box.preview ? "pencil" : "eye"
                    iconSize: 14
                    tip: box.preview ? qsTr("Write") : qsTr("Preview the Markdown")
                    onClicked: { box.preview = !box.preview; if (!box.preview) area.forceActiveFocus() }
                }
            }

            Rectangle { // the field
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(Math.max(area.implicitHeight, 64), 240) + 16
                radius: Math.max(Ui.smallRadius, 5)
                color: Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.6)
                border.color: Ui.line
                Flickable {
                    anchors.fill: parent
                    anchors.margins: 8
                    visible: !box.preview
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar {}
                    TextArea.flickable: TextArea {
                        id: area
                        Keys.onTabPressed: (e) => Ui.tabOn(area, true, e)
                        Keys.onBacktabPressed: (e) => Ui.tabOn(area, false, e)
                        text: box.composer ? box.composer.text : ""
                        onTextChanged: if (box.composer) box.composer.text = text // kept while the box is closed or rebuilt
                        color: Ui.strong
                        font.pixelSize: Ui.fontBody
                        wrapMode: TextEdit.Wrap
                        background: null
                        selectionColor: Ui.selection
                        leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 0
                        readOnly: box.busy
                        Text {
                            textFormat: Text.PlainText
                            visible: area.text === "" && !area.preeditText
                            text: qsTr("Ask a question or ask for a change… (Markdown)")
                            color: Ui.muted
                            font: area.font
                        }
                        Keys.onPressed: (e) => {
                            const enter = e.key === Qt.Key_Return || e.key === Qt.Key_Enter
                            if (enter && (e.modifiers & Qt.ControlModifier)) {
                                if (e.modifiers & Qt.ShiftModifier) box.sendNow(); else box.add()
                                e.accepted = true
                            } else if (e.key === Qt.Key_Escape) {
                                box.cancel()
                                e.accepted = true
                            }
                        }
                    }
                }
                Flickable {
                    anchors.fill: parent
                    anchors.margins: 8
                    visible: box.preview
                    clip: true
                    contentHeight: rendered.implicitHeight
                    TextEdit {
                        id: rendered
                        width: parent.width
                        readOnly: true
                        selectByMouse: true
                        textFormat: TextEdit.RichText
                        wrapMode: Text.Wrap
                        color: Ui.text
                        font.pixelSize: Ui.fontBody
                        text: box.preview ? (theme.accent, markdown.revision, markdown.render(area.text.trim() || qsTr("Nothing to preview"), Ui.fontBody)) : ""
                        onLinkActivated: (link) => backend.openLink(link)
                        LinkCursor {}
                    }
                }
            }

            ReviewGrants { text: area.text; key: box.composer ? "composer:" + box.composer.repo + "|" + box.composer.path : "" } // (for Send to agent)

            RowLayout { // the keys (a line of their own: the box can be narrow)
                Layout.fillWidth: true
                Item {
                    Layout.fillWidth: true
                    implicitHeight: hints.implicitHeight
                    clip: true
                    Flow {
                        id: hints
                        width: parent.width
                        spacing: 5
                        anchors.verticalCenter: parent.verticalCenter
                        opacity: area.activeFocus ? 0.9 : 0.55
                        Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                        Repeater {
                            model: box.armedCancel ? [{ k: "Esc", t: qsTr("again to discard") }]
                                 : [{ k: "Ctrl+Enter", t: qsTr("add") }, { k: "Ctrl+Shift+Enter", t: qsTr("send now") }, { k: "Esc", t: qsTr("cancel") }]
                            delegate: Row {
                                required property var modelData
                                spacing: 4
                                rightPadding: 6
                                KeyCap { text: modelData.k; tint: box.armedCancel ? Ui.warn : Ui.muted; pixelSize: Ui.fontSmall - 1 }
                                Text {
                                    textFormat: Text.PlainText
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: modelData.t
                                    color: box.armedCancel ? Ui.warn : Ui.muted
                                    font.pixelSize: Ui.fontSmall
                                }
                            }
                        }
                    }
                }
            }
            RowLayout { // actions
                Layout.fillWidth: true
                spacing: 8
                Item { Layout.fillWidth: true }
                PrimaryButton {
                    text: qsTr("Cancel")
                    quiet: true
                    flat: true
                    implicitHeight: 30
                    onClicked: box.cancelled()
                }
                PrimaryButton {
                    text: qsTr("Send to agent")
                    icon: "send"
                    quiet: true
                    implicitHeight: 30
                    enabled: area.text.trim() !== "" && !box.busy
                    onClicked: box.sendNow()
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    ToolTip.text: qsTr("Send just this comment to the agent now (Ctrl+Shift+Enter)")
                }
                PrimaryButton {
                    text: box.drafts > 0 ? qsTr("Add to review") : qsTr("Start a review")
                    icon: "message-square-plus"
                    implicitHeight: 30
                    busy: box.busy
                    enabled: area.text.trim() !== ""
                    onClicked: box.add()
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    ToolTip.text: qsTr("Collect it with your other comments and send them together (Ctrl+Enter)")
                }
            }
        }
    }
}
