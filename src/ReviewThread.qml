import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One review comment and its thread, under the line it's on: the user's comment, the
// agent's and the user's replies, and what can be done with it (resolve / reopen, reply; a
// draft: edit, delete). Resolved and outdated threads fold to one line until opened.
Item {
    id: th
    property string commentId: ""
    readonly property var comment: Review.comments.find(c => c.id === commentId) || ({ id: commentId, replies: [] })
    property bool showSnippet: false // outdated: the code it was about, since the diff no longer shows it
    readonly property bool draft: comment.state === "draft"
    readonly property bool open: (Review.rev, Review.isExpanded(comment))
    readonly property color tint: Review.stateTint(comment)
    readonly property bool replying: (Review.rev, Review.note("reply:" + comment.id) !== undefined)
    readonly property bool editing: (Review.rev, Review.note("edit:" + comment.id) !== undefined)
    property bool busy: false
    implicitHeight: card.height + 10

    // a box closes: the keyboard goes back to what opened it, unless it has gone on elsewhere
    function closeBox(kind, opener) {
        const here = Ui.within(th, Window.activeFocusItem)
        Review.closeNote(kind + ":" + comment.id)
        if (here) opener.forceActiveFocus()
    }
    function md(s) { return (theme.accent, markdown.revision, markdown.render(s, Ui.fontBody)) }

    Rectangle {
        id: card
        x: 12
        y: 4
        width: parent.width - 24
        height: col.implicitHeight + 20
        radius: Math.max(Ui.radius, 8)
        color: Ui.surface
        border.color: th.draft ? Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.45) : Ui.line
        clip: true
        Behavior on height { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        Rectangle { width: 3; height: parent.height; color: th.tint; opacity: 0.85 }

        ColumnLayout {
            id: col
            x: 14
            y: 10
            width: parent.width - 26
            spacing: 8

            RowLayout { // header: who, state, where, when; actions
                Layout.fillWidth: true
                spacing: 8
                Icon { name: Review.stateIcon(th.comment); size: 14; color: th.tint }
                Text { textFormat: Text.PlainText; text: qsTr("You"); color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
                Chip {
                    text: Review.stateLabel(th.comment)
                    tint: th.tint
                    filled: true
                    implicitHeight: 18
                }
                Chip {
                    visible: !!th.comment.outdated
                    text: qsTr("Outdated")
                    icon: "history"
                    tint: Ui.muted
                    implicitHeight: 18
                }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                    text: th.open ? Review.lineLabel(th.comment) + " · " + Review.ago(th.comment.created)
                                  : (th.comment.body || "").split("\n")[0]
                }
                Text {
                    visible: !th.open && (th.comment.replies || []).length > 0
                    textFormat: Text.PlainText
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                    text: (th.comment.replies || []).length === 1 ? qsTr("1 reply") : qsTr("%1 replies").arg((th.comment.replies || []).length)
                }
                IconButton {
                    id: editButton
                    visible: th.draft && th.open
                    icon: "pencil"; iconSize: 14
                    tip: qsTr("Edit")
                    onClicked: { Review.openNote("edit:" + th.comment.id, th.comment.body); editArea.forceActiveFocus() }
                }
                IconButton { // two clicks: the first arms it (a double click doesn't count)
                    id: del
                    visible: th.draft
                    property bool armed: false
                    property double armedAt: 0
                    icon: "trash-2"; iconSize: 14
                    tint: armed ? Ui.bad : Ui.text
                    hoverTint: Ui.bad
                    active: armed
                    tip: armed ? qsTr("Click again to delete this draft") : qsTr("Delete this draft")
                    onClicked: {
                        if (!armed) { armed = true; armedAt = Date.now(); disarm.restart() }
                        else if (Date.now() - armedAt >= 500) { armed = false; Review.deleteDraft(th.comment.id) }
                    }
                    Timer { id: disarm; interval: 3500; onTriggered: del.armed = false }
                }
                IconButton {
                    visible: !th.draft
                    icon: th.comment.state === "resolved" ? "rotate-ccw" : "check"
                    iconSize: 14
                    tint: th.comment.state === "resolved" ? Ui.text : Ui.ok
                    tip: th.comment.state === "resolved" ? qsTr("Reopen") : qsTr("Resolve")
                    onClicked: Review.setState(th.comment.id, th.comment.state === "resolved" ? "open" : "resolved")
                }
                IconButton {
                    icon: th.open ? "chevron-up" : "chevron-down"
                    iconSize: 14
                    tip: th.open ? qsTr("Fold") : qsTr("Open")
                    onClicked: Review.setExpanded(th.comment.id, !th.open)
                }
            }

            // the code it was about (outdated: the diff no longer shows it)
            Rectangle {
                Layout.fillWidth: true
                visible: th.open && th.showSnippet && (th.comment.snippet || "") !== ""
                implicitHeight: snip.implicitHeight + 12
                radius: Ui.smallRadius
                color: Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.7)
                border.color: Ui.line
                Text {
                    id: snip
                    x: 10; y: 6
                    width: parent.width - 20
                    textFormat: Text.PlainText
                    text: th.comment.snippet || ""
                    color: Ui.muted
                    font.family: Ui.mono
                    font.pixelSize: Ui.fontSmall
                    wrapMode: Text.WrapAnywhere
                    maximumLineCount: 8
                    elide: Text.ElideRight
                }
            }
            Text {
                visible: th.open && th.showSnippet
                textFormat: Text.PlainText
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
                text: qsTr("Was on %1 (%2) at %3").arg(Review.lineLabel(th.comment)).arg(th.comment.side === "old" ? qsTr("removed side") : qsTr("new side")).arg(String(th.comment.commit || "").slice(0, 7))
            }

            TextEdit { // the comment
                Layout.fillWidth: true
                visible: th.open && !th.editing
                readOnly: true
                selectByMouse: true
                selectionColor: Ui.selection
                textFormat: TextEdit.RichText
                wrapMode: Text.Wrap
                color: Ui.text
                font.pixelSize: Ui.fontBody
                text: th.open ? th.md(th.comment.body || "") : ""
                onLinkActivated: (link) => backend.openLink(link)
                LinkCursor {}
            }
            ColumnLayout { // editing a draft
                Layout.fillWidth: true
                visible: th.editing
                spacing: 6
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(Math.max(editArea.implicitHeight, 48), 200) + 14
                    radius: Math.max(Ui.smallRadius, 5)
                    color: Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.6)
                    border.color: editArea.activeFocus ? Ui.accent : Ui.line
                    Flickable {
                        anchors.fill: parent
                        anchors.margins: 7
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar {}
                        TextArea.flickable: TextArea {
                            id: editArea
                            Keys.onTabPressed: (e) => Ui.tabOn(editArea, true, e)
                            Keys.onBacktabPressed: (e) => Ui.tabOn(editArea, false, e)
                            text: th.editing ? Review.note("edit:" + th.comment.id) : ""
                            onTextChanged: if (th.editing) Review.setNote("edit:" + th.comment.id, text)
                            color: Ui.strong
                            font.pixelSize: Ui.fontBody
                            wrapMode: TextEdit.Wrap
                            background: null
                            leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 0
                            Keys.onPressed: (e) => {
                                if ((e.key === Qt.Key_Return || e.key === Qt.Key_Enter) && (e.modifiers & Qt.ControlModifier)) { saveEdit.clicked(); e.accepted = true }
                                else if (e.key === Qt.Key_Escape) { th.closeBox("edit", editButton); e.accepted = true }
                            }
                        }
                    }
                }
                RowLayout {
                    Layout.alignment: Qt.AlignRight
                    spacing: 6
                    PrimaryButton { text: qsTr("Cancel"); quiet: true; flat: true; implicitHeight: 28; onClicked: th.closeBox("edit", editButton) }
                    PrimaryButton {
                        id: saveEdit
                        text: qsTr("Save")
                        implicitHeight: 28
                        enabled: editArea.text.trim() !== ""
                        busy: th.busy
                        onClicked: { th.busy = true; Review.editDraft(th.comment.id, editArea.text, (err) => { th.busy = false; if (!err) th.closeBox("edit", editButton) }) }
                    }
                }
            }

            Repeater { // the thread
                model: th.open ? (th.comment.replies || []) : []
                delegate: RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 10
                    Rectangle {
                        Layout.alignment: Qt.AlignTop
                        implicitWidth: 24; implicitHeight: 24
                        radius: 12
                        color: modelData.author === "agent" ? Qt.rgba(Ui.agent.r, Ui.agent.g, Ui.agent.b, 0.18) : Ui.accentSoft
                        Icon { anchors.centerIn: parent; name: modelData.author === "agent" ? "bot" : "user"; size: 13; color: modelData.author === "agent" ? Ui.agent : Ui.accent }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            textFormat: Text.PlainText
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall
                            text: (modelData.author === "agent" ? qsTr("Agent") : qsTr("You")) + " · " + Review.ago(modelData.created)
                        }
                        TextEdit {
                            Layout.fillWidth: true
                            readOnly: true
                            selectByMouse: true
                            selectionColor: Ui.selection
                            textFormat: TextEdit.RichText
                            wrapMode: Text.Wrap
                            color: Ui.text
                            font.pixelSize: Ui.fontBody
                            text: th.md(modelData.body)
                            onLinkActivated: (link) => backend.openLink(link)
                            LinkCursor {}
                        }
                    }
                }
            }

            // reply: a quiet field that opens into a box
            Rectangle {
                Layout.fillWidth: true
                visible: th.open && !th.draft && !th.replying
                implicitHeight: 30
                radius: Math.max(Ui.smallRadius, 5)
                color: Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.45)
                border.color: rh.hovered ? Qt.rgba(Ui.lineBase.r, Ui.lineBase.g, Ui.lineBase.b, 0.95) : Ui.line
                Behavior on border.color { ColorAnimation { duration: Ui.fast } }
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    x: 10
                    spacing: 8
                    Icon { name: "corner-down-right"; size: 13; color: Ui.muted; anchors.verticalCenter: parent.verticalCenter }
                    Text { textFormat: Text.PlainText; text: qsTr("Reply… (goes to the agent)"); color: Ui.muted; font.pixelSize: Ui.fontBody }
                }
                HoverHandler { id: rh; cursorShape: Qt.IBeamCursor }
                TapHandler { onTapped: { Review.openNote("reply:" + th.comment.id, ""); replyArea.forceActiveFocus() } }
                KeyPress { id: replyRow; onPressed: { Review.openNote("reply:" + th.comment.id, ""); replyArea.forceActiveFocus() } }
            }
            ColumnLayout {
                Layout.fillWidth: true
                visible: th.replying && th.open
                spacing: 6
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(Math.max(replyArea.implicitHeight, 48), 200) + 14
                    radius: Math.max(Ui.smallRadius, 5)
                    color: Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.6)
                    border.color: replyArea.activeFocus ? Ui.accent : Ui.line
                    Behavior on border.color { ColorAnimation { duration: Ui.fast } }
                    Flickable {
                        anchors.fill: parent
                        anchors.margins: 7
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar {}
                        TextArea.flickable: TextArea {
                            id: replyArea
                            Keys.onTabPressed: (e) => Ui.tabOn(replyArea, true, e)
                            Keys.onBacktabPressed: (e) => Ui.tabOn(replyArea, false, e)
                            objectName: "reply:" + th.comment.id
                            text: th.replying ? Review.note("reply:" + th.comment.id) : ""
                            onTextChanged: if (th.replying) Review.setNote("reply:" + th.comment.id, text)
                            color: Ui.strong
                            font.pixelSize: Ui.fontBody
                            wrapMode: TextEdit.Wrap
                            background: null
                            readOnly: th.busy
                            leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 0
                            Text {
                                textFormat: Text.PlainText
                                visible: replyArea.text === "" && !replyArea.preeditText
                                text: qsTr("Reply to the agent on this comment…")
                                color: Ui.muted
                                font: replyArea.font
                            }
                            Keys.onPressed: (e) => {
                                if ((e.key === Qt.Key_Return || e.key === Qt.Key_Enter) && (e.modifiers & Qt.ControlModifier)) { sendReply.clicked(); e.accepted = true }
                                else if (e.key === Qt.Key_Escape) { th.closeBox("reply", replyRow); e.accepted = true }
                            }
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    ReviewGrants { text: replyArea.text; key: "reply:" + th.comment.id }
                    Item { Layout.fillWidth: true }
                    KeyCap { text: "Ctrl+Enter"; tint: Ui.muted; pixelSize: Ui.fontSmall - 1; opacity: 0.7 }
                    PrimaryButton { text: qsTr("Cancel"); quiet: true; flat: true; implicitHeight: 28; onClicked: th.closeBox("reply", replyRow) }
                    PrimaryButton {
                        id: sendReply
                        text: qsTr("Reply")
                        icon: "send"
                        implicitHeight: 28
                        enabled: replyArea.text.trim() !== ""
                        busy: th.busy
                        onClicked: {
                            if (replyArea.text.trim() === "" || th.busy) return
                            th.busy = true
                            Review.reply(th.comment.id, replyArea.text, (err) => {
                                th.busy = false
                                if (!err) th.closeBox("reply", replyRow)
                            })
                        }
                    }
                }
            }
        }
        TapHandler { // a folded thread opens with a click anywhere on it
            enabled: !th.open
            onTapped: Review.setExpanded(th.comment.id, true)
        }
        HoverHandler { cursorShape: th.open ? Qt.ArrowCursor : Qt.PointingHandCursor }
    }
}
