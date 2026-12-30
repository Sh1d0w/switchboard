import QtQuick
import Switchboard
import QtQuick.Layouts

// A piece of work in a list (a project's card on the Dashboard, the Work tab, beside the chat): a
// glyph, its title, what came of it and one fact. On the Dashboard what it asks is answered under
// it and an urgent alert is read under it; plain, the row alone, which opens the work.
ColumnLayout {
    id: dr
    objectName: "dashWork"
    required property var row // GET /work's, or a work card
    property bool plain: false
    property bool chosen: false // (the one shown beside the list)
    readonly property string rowId: row.id
    property alias rowKey: line.rowKey
    property var now: Date.now()
    property string projectId: ""
    signal opened()
    signal openPull(var pr)
    signal openInboxAt(string id)
    signal answered()
    signal linkActivated(string link)

    readonly property bool working: row.group === "working"
    readonly property var ready: (row.pulls || []).filter(p => p.ready !== false && p.state === "open" && row.group === "ready")
    readonly property bool alert: row.kind === "alert"
    readonly property bool pending: row.kind === "pending" // (an agent that waits for a free slot)
    readonly property bool asks: !plain && (row.asks || []).length > 0
    readonly property var glyph: pending ? { icon: "circle-dashed", tint: Ui.muted } : alert ? { icon: "triangle-alert", tint: Ui.bad } : row.kind === "automation" ? { icon: "calendar-clock", tint: Ui.bad }
                               : row.kind === "pull" ? { icon: "git-pull-request", tint: Ui.ok } : Ui.workGlyph(row)
    function named(text) { return (backend.models, backend.providers, backend.withModelNames(text)) }
    readonly property string note: alert ? "" : plain && (row.asks || []).length ? Ui.inboxTitle(row.asks[0]) : row.error ? named(row.error) : named(Ui.workLine(row))
                                 || (row.kind === "automation" ? qsTr("Its last run failed") : row.kind === "pull" ? row.id.replace("#", " #") : "")
    // the one fact: how far it is, how many requests wait, else when it last moved
    readonly property string fact: working && row.steps ? qsTr("%1 of %2").arg(row.steps.done).arg(row.steps.total)
                                 : ready.length > 1 ? qsTr("%1 requests").arg(ready.length) : row.updated ? schedule.ago(row.updated, now) : ""

    // ---- an alert's text: from the feed, or read when its page isn't loaded
    property bool reading: false
    property var fetched: null
    readonly property var post: !alert ? null : backend.feed.find(i => i.id === row.id) || fetched
    function act() {
        if (!alert) { ready.length === 1 && row.kind === "pull" ? openPull(ready[0]) : opened(); return }
        reading = !reading
        if (reading && !post)
            backend.request("GET", "/feed?project=" + encodeURIComponent(projectId) + "&kinds=alert&unread=1", null, (e, r) => { if (!e && r) dr.fetched = (r.items || []).find(i => i.id === dr.row.id) || null })
    }
    Layout.fillWidth: true
    spacing: 4

    GlanceRow {
        id: line
        objectName: "dashRow"
        keyed: dr.plain && !dr.pending
        actionable: !dr.pending
        chosen: dr.chosen
        visible: !dr.asks // (its question says more; the work's name is under it)
        implicitHeight: words.implicitHeight + 18
        accessibleName: dr.row.title + (dr.row.new ? ", " + Ui.workNew(dr.row.new_kind) : "") + (dr.note ? ", " + dr.note : "") + (dr.fact ? ", " + dr.fact : "")
        onTapped: dr.act()
        Item {
            Layout.preferredWidth: 18; Layout.preferredHeight: 18
            Layout.alignment: Qt.AlignTop
            Layout.topMargin: 9
            StatusLamp { anchors.centerIn: parent; visible: dr.working && !dr.pending; status: "running" }
            Icon { anchors.centerIn: parent; visible: !dr.working || dr.pending; name: dr.glyph.icon; size: 16; color: dr.glyph.tint }
        }
        ColumnLayout {
            id: words
            Layout.fillWidth: true
            spacing: 2
            RowLayout {
                Layout.fillWidth: true
                spacing: 7
                Text {
                    id: titleText
                    Layout.fillWidth: true
                    Layout.maximumWidth: Math.ceil(implicitWidth)
                    textFormat: Text.PlainText // (agent-written)
                    text: dr.row.title || qsTr("Untitled")
                    color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                Rectangle {
                    objectName: "dashNew"
                    visible: !!dr.row.new
                    implicitWidth: 7; implicitHeight: 7; radius: height / 2
                    color: Ui.accent
                    Accessible.name: qsTr("New since you looked")
                }
                Item { Layout.fillWidth: true }
            }
            Text {
                visible: text !== ""
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: dr.note
                color: Ui.muted; font.pixelSize: Ui.fontBody
                elide: Text.ElideRight
            }
        }
        Text {
            textFormat: Text.PlainText
            text: dr.fact
            color: Ui.muted; font.pixelSize: Ui.fontBody
        }
        PrimaryButton {
            objectName: "dashReview"
            visible: !dr.plain && dr.ready.length > 0
            implicitHeight: 30
            quiet: true
            text: dr.width < 420 ? qsTr("Review") : qsTr("Review and merge")
            Accessible.name: qsTr("Review and merge")
            onClicked: dr.ready.length === 1 ? dr.openPull(dr.ready[0]) : dr.opened()
        }
        PrimaryButton {
            objectName: "dashRead"
            visible: dr.alert
            implicitHeight: 30
            quiet: true
            text: dr.reading ? qsTr("Mark read") : qsTr("Read")
            onClicked: dr.reading ? backend.patchFeed(dr.row.id, { read: true }) : dr.act()
        }
    }
    RichMessage {
        objectName: "dashAlertBody"
        visible: dr.reading && !!dr.post && (dr.post.body || "") !== ""
        Layout.fillWidth: true
        Layout.leftMargin: 36; Layout.rightMargin: 12; Layout.bottomMargin: 6
        text: visible ? dr.post.body : ""
        fontSize: Ui.fontBody
        noLinks: !!dr.post && dr.post.from === "operator"
    }
    PrimaryButton {
        visible: dr.reading && !!dr.post && dr.post.from !== "operator" && (!!dr.post.artifact || !!dr.post.url)
        Layout.leftMargin: 36; Layout.bottomMargin: 6
        implicitHeight: 30
        quiet: true
        text: dr.post && dr.post.artifact ? qsTr("Open the report") : qsTr("Open the link")
        onClicked: backend.openLink(dr.post.artifact ? "artifact:" + dr.post.artifact : dr.post.url)
    }
    Repeater {
        model: KeyedModel { key: "id"; rows: dr.plain ? [] : dr.row.asks || [] }
        delegate: WorkAsk {
            required property var modelData
            item: modelData
            inPlace: true
            note: dr.row.title
            Layout.bottomMargin: 4
            onNoteTapped: dr.opened()
            onOpened: dr.openInboxAt(modelData.id)
            onAnswered: dr.answered()
            onLinkActivated: (link) => dr.linkActivated(link)
        }
    }
    Text {
        visible: !dr.plain && (dr.row.asks_total || 0) > (dr.row.asks || []).length
        Layout.leftMargin: 12; Layout.bottomMargin: 4
        textFormat: Text.PlainText
        text: qsTr("%1 more waiting").arg((dr.row.asks_total || 0) - (dr.row.asks || []).length)
        color: moreHover.hovered ? Ui.strong : Ui.link; font.pixelSize: Ui.fontBody
        HoverHandler { id: moreHover; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: dr.openInboxAt("") }
    }
}
