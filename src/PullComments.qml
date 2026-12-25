import QtQuick
import Switchboard
import QtQuick.Controls
import QtQuick.Layouts

// A request's conversation: its comments, reviews' words and review threads in the order they
// were written, and a box to answer in, on GitHub/GitLab or to the agent.
ColumnLayout {
    id: pc
    property var pv: null
    property string draftKey: ""      // whose draft the box holds (Review.pullDrafts)
    property bool canComment: false   // the server posts comments (whoami pull_review)
    property bool canAsk: false       // the agent's chat is there
    property bool busy: false
    property string error: ""
    property double now: Date.now()
    property var ago: (iso) => ""
    readonly property string host: pv && pv.kind === "merge_request" ? "GitLab" : "GitHub"
    signal comment(string text)
    signal ask(string text)
    signal openLine(string path, int line)
    spacing: 0

    readonly property var items: {
        if (!pv) return []
        const out = []
        const n = {}
        const add = (kind, at, o) => { n[kind] = (n[kind] || 0) + 1; out.push(Object.assign({ kind: kind, at: at || "", key: kind + n[kind] }, o)) }
        for (const c of pv.comments || []) add("comment", c.at, { author: c.author, body: c.body })
        for (const r of pv.reviews || []) if (r.body) add("review", r.at, { author: r.author, body: r.body, state: r.state })
        for (const t of pv.threads || []) add("thread", (t.comments || []).length ? t.comments[0].at : "", { path: t.path || "", line: t.line || 0, resolved: t.resolved, comments: t.comments || [] })
        return out.sort((a, b) => (Date.parse(a.at) || 0) - (Date.parse(b.at) || 0))
    }
    function toEnd() { list.follow = true; list.end() }
    function clearDraft() { area.text = "" }

    component Said: RowLayout { // who, when, what
        id: said
        property string author
        property string at
        property string body
        property string did: ""
        Layout.fillWidth: true
        spacing: 12
        Rectangle {
            Layout.alignment: Qt.AlignTop
            implicitWidth: 28; implicitHeight: 28; radius: 14
            color: Ui.raised
            Text { anchors.centerIn: parent; text: (said.author || "?").charAt(0).toUpperCase(); color: Ui.text; font.pixelSize: Ui.fontSmall + 1; font.weight: Font.DemiBold; textFormat: Text.PlainText }
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            RowLayout {
                spacing: 8
                Text { text: said.author; color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold; textFormat: Text.PlainText }
                Text { text: [said.did, (pc.now, pc.ago(said.at))].filter(x => x).join(" · "); color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; textFormat: Text.PlainText }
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
                text: (theme.accent, markdown.revision, markdown.renderCached(said.body || "", Ui.fontBody))
                onLinkActivated: (link) => backend.openLink(link)
                LinkCursor {}
            }
        }
    }

    Flickable {
        id: list
        objectName: "pullConversation"
        property bool follow: false // a comment just posted: down to it as it's laid out, until the user scrolls
        function end() { contentY = Math.max(0, contentHeight - height) }
        onContentHeightChanged: if (follow) end()
        onMovementStarted: follow = false
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        contentWidth: width
        contentHeight: col.implicitHeight + 32
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        ColumnLayout {
            id: col
            x: Math.max(16, (list.width - width) / 2)
            y: 16
            width: Math.min(list.width - 32, 860)
            spacing: 20
            Text {
                visible: text !== ""
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: pc.pv ? [pc.pv.comments_note, pc.pv.threads_note, pc.pv.reviews_note].filter(x => x).join("; ") : ""
                color: Ui.ink(Ui.warn)
                font.pixelSize: Ui.fontSmall + 1
            }
            EmptyState {
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: 32
                Layout.preferredWidth: 380
                visible: pc.items.length === 0
                icon: "messages-square"
                title: qsTr("No comments yet")
                text: qsTr("Comments and review threads on the request show here.")
            }
            Repeater {
                model: KeyedModel { key: "key"; rows: pc.items }
                delegate: Loader {
                    id: slot
                    required property var modelData
                    Layout.fillWidth: true
                    sourceComponent: modelData.kind === "thread" ? threadCard : oneComment
                    Component {
                        id: oneComment
                        RowLayout {
                            objectName: "pullComment"
                            Said {
                                author: slot.modelData.author
                                at: slot.modelData.at
                                body: slot.modelData.body || ""
                                did: ({ approved: qsTr("approved"), changes_requested: qsTr("asked for changes"), dismissed: qsTr("review dismissed"), commented: qsTr("reviewed") })[slot.modelData.state || ""] || ""
                            }
                        }
                    }
                    Component {
                        id: threadCard
                        SettingsCard {
                            objectName: "pullThread"
                            padding: 14
                            spacing: 14
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10
                                Text {
                                    objectName: "threadLine"
                                    readonly property bool links: slot.modelData.path !== "" && slot.modelData.line > 0
                                    Layout.fillWidth: true
                                    text: (slot.modelData.path || qsTr("The request")) + (slot.modelData.line ? ":" + slot.modelData.line : "")
                                    elide: Text.ElideMiddle
                                    color: links ? Ui.link : Ui.muted
                                    font.family: Ui.mono
                                    font.pixelSize: Ui.fontSmall + 1
                                    font.underline: links && lh.hovered
                                    textFormat: Text.PlainText
                                    HoverHandler { id: lh; cursorShape: parent.links ? Qt.PointingHandCursor : Qt.ArrowCursor }
                                    TapHandler { enabled: parent.links; onTapped: pc.openLine(slot.modelData.path, slot.modelData.line) }
                                    KeyPress { inset: false; enabled: parent.links; onPressed: pc.openLine(slot.modelData.path, slot.modelData.line) }
                                }
                                Chip { text: slot.modelData.resolved ? qsTr("resolved") : qsTr("open"); tint: slot.modelData.resolved ? Ui.ok : Ui.warn }
                            }
                            Repeater {
                                model: slot.modelData.comments
                                delegate: Said {
                                    required property var modelData
                                    author: modelData.author
                                    at: modelData.at
                                    body: modelData.body || ""
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
    ColumnLayout { // the box
        Layout.alignment: Qt.AlignHCenter
        Layout.fillWidth: true
        Layout.maximumWidth: 860
        Layout.margins: 12
        Layout.leftMargin: 16
        Layout.rightMargin: 16
        spacing: 8
        Text {
            objectName: "pullCommentError"
            Layout.fillWidth: true
            visible: pc.error !== ""
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: pc.error
            color: Ui.bad
            font.pixelSize: Ui.fontSmall + 1
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(Math.max(area.implicitHeight, 40), 160) + 16
            radius: Math.max(Ui.smallRadius, 6)
            color: Ui.surface
            border.color: area.activeFocus ? Ui.accent : Ui.line
            Flickable {
                anchors.fill: parent
                anchors.margins: 8
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                TextArea.flickable: TextArea {
                    id: area
                    Keys.onTabPressed: (e) => Ui.tabOn(area, true, e)
                    Keys.onBacktabPressed: (e) => Ui.tabOn(area, false, e)
                    objectName: "pullCommentText"
                    Accessible.name: qsTr("Comment")
                    // (its own binding goes once typed in: a new request's draft is put in by hand)
                    readonly property string key: pc.draftKey
                    onKeyChanged: text = Review.pullDrafts[key] || ""
                    Component.onCompleted: text = Review.pullDrafts[key] || ""
                    onTextChanged: if (key !== "") Review.pullDrafts[key] = text
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody
                    wrapMode: TextEdit.Wrap
                    background: null
                    readOnly: pc.busy
                    selectionColor: Ui.selection
                    leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 0
                    Text {
                        visible: area.text === "" && !area.preeditText
                        textFormat: Text.PlainText
                        text: pc.canComment ? qsTr("Comment on the request, or tell the agent what to change… (Markdown)") : qsTr("Tell the agent what to change…")
                        color: Ui.muted
                        font: area.font
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: Ui.muted
                font.pixelSize: Ui.fontSmall + 1
                text: !pc.canComment ? qsTr("Update the server to comment on %1 from here.").arg(pc.host)
                    : pc.pv && pc.pv.comment_as ? qsTr("Comments on %1 are posted as %2.").arg(pc.host).arg(pc.pv.comment_as) : ""
            }
            PrimaryButton {
                objectName: "pullAskAgent"
                quiet: true
                icon: "bot"
                text: qsTr("Send to agent")
                enabled: pc.canAsk && !pc.busy && area.text.trim() !== ""
                onClicked: pc.ask(area.text.trim())
            }
            PrimaryButton {
                objectName: "pullPostComment"
                visible: pc.canComment
                icon: "message-square-plus"
                text: qsTr("Comment on %1").arg(pc.host)
                enabled: !pc.busy && area.text.trim() !== ""
                busy: pc.busy
                onClicked: pc.comment(area.text.trim())
            }
        }
    }
}
