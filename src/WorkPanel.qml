import QtQuick
import Switchboard
import QtQuick.Controls
import QtQuick.Layouts

// The Work view: what the agents of this chat did, one card each, grouped by what the user has
// to do with it (backend.work; switchboard-core: docs/site/reference/client-contract.md, "Work
// cards"). Opening a card marks it seen, and so does Mark all seen; showing the list doesn't.
Item {
    id: wp
    objectName: "workPanel"
    signal closed()
    signal openPull(var pr)
    signal openInboxAt(string id)
    signal saveImage(var item, var from)

    readonly property var work: backend.work
    readonly property var cards: work.cards || []
    readonly property var counts: work.counts || ({ needs: 0, ready: 0, "new": 0, working: 0 })
    readonly property var groups: [{ key: "needs", text: qsTr("Needs you") }, { key: "ready", text: qsTr("Ready to merge") }, { key: "new", text: qsTr("New results") }, { key: "working", text: qsTr("Working") }]
    readonly property var earlier: cards.filter(c => c.group === "earlier")
    property bool showEarlier: false
    property var now: Date.now()
    Timer { interval: 30000; repeat: true; running: wp.visible; onTriggered: wp.now = Date.now() }

    // ---- one card, opened: it stays as fresh as the list, its "new since" as it was
    property string openId: ""
    property double since: 0
    property double sinceAt: 0
    property var card: null
    property Item openedFrom: null // the row that opened it: the keyboard goes back there
    readonly property bool detailed: card !== null
    implicitHeight: detailed ? 720 : cards.length ? 51 + groupsCol.implicitHeight + 36 : 320
    function find(id) { return cards.find(c => c.id === id) || null }
    function openCard(id) {
        const c = find(id)
        if (!c) return
        since = c.seen
        sinceAt = c.seen_at || 0
        openId = id
        openedFrom = wp.Window.activeFocusItem
        card = c
        mark(c)
    }
    function mark(c) { if (c && c.through > c.seen) backend.markWorkSeen([{ id: c.id, through: c.through }]) }
    function back() { // (what came while it was on screen was seen)
        const c = find(openId)
        openId = ""
        card = null
        if (visible) (openedFrom && openedFrom.visible ? openedFrom : wp).forceActiveFocus()
        Qt.callLater(keepPlace)
        mark(c)
    }
    onCardsChanged: {
        if (openId !== "") { const c = find(openId); if (c) card = c; else back() }
        Qt.callLater(keepPlace)
    }

    // ---- the keyboard in the list: Up and Down go from card to card (Tab to what is in one)
    property var place: null // {id, at}: the row it is in; one that goes or moves leaves its place
    readonly property Item focused: visible ? Window.activeFocusItem : null
    onFocusedChanged: {
        if (!focused || detailed) return
        const all = rows(), at = all.indexOf(rowOf(focused))
        if (at >= 0) place = { id: all[at].rowId, at: at }
        else if (focused.activeFocusOnTab) place = null // (it went to another control)
        else Qt.callLater(keepPlace)
    }
    function rowOf(item) { for (let p = item; p && p !== wp; p = p.parent) if (p.rowKey) return p; return null }
    function rows() { // in the order they show
        const byId = {}
        const look = (item) => {
            for (const c of item.children) {
                if (!c.visible) continue
                if (c.rowKey) byId[c.rowId] = c
                else look(c)
            }
        }
        look(groupsCol)
        const ids = [].concat(...groups.map(g => cards.filter(c => c.group === g.key)), { id: "earlier" }, earlier).map(c => c.id)
        return ids.map(id => byId[id]).filter(r => r)
    }
    function step(e, forward) {
        const all = rows(), row = rowOf(focused), at = all.indexOf(row)
        const to = !forward && row && focused !== row.rowKey ? row : all[at + (forward ? 1 : -1)]
        e.accepted = at >= 0 && !!to
        if (e.accepted) to.rowKey.forceActiveFocus(forward ? Qt.TabFocusReason : Qt.BacktabFocusReason)
    }
    function dropped() { // the keyboard is on nothing here: not on a control, nor in what is over the list (the picture viewer)
        for (let p = wp; p; p = p.parent) if (p === focused) return true
        return false
    }
    function keepPlace() {
        if (!place || settling || !visible || detailed || !dropped()) return
        const all = rows()
        const to = all.find(r => r.rowId === place.id) || all[Math.min(place.at, all.length - 1)]
        if (to) to.rowKey.forceActiveFocus()
    }
    onVisibleChanged: { if (visible) { now = Date.now(); backend.loadWork() } else { if (openId !== "") back(); showEarlier = false; place = null } }

    function openMedia(c, index) {
        const m = c.proof[index]
        if (!m) return
        if (Ui.isImage(m.mime) || Ui.isVideo(m.mime)) {
            const seen = c.proof.filter(x => Ui.isImage(x.mime) || Ui.isVideo(x.mime))
            viewer.show(seen, seen.indexOf(m))
        } else // a document is read, and commented on, in its chat
            openChat(c)
    }
    function openChat(c) { backend.selectThread(c.id) } // (Main closes the view as a chat opens)
    focus: true

    // The picture viewer, over the dialog and as large as the window
    Popup {
        id: viewer
        objectName: "workViewer"
        parent: Overlay.overlay
        width: parent ? parent.width : 0; height: parent ? parent.height : 0
        padding: 0
        modal: true
        focus: true
        closePolicy: Popup.NoAutoClose
        background: null
        function show(items, at) { open(); box.show(items, at) }
        contentItem: Item {
            focus: true
            Keys.onEscapePressed: box.hide()
            Lightbox {
                id: box
                objectName: "workLightbox"
                anchors.fill: parent
                onSaveImage: (item) => wp.saveImage(item, box)
                onShownChanged: if (!shown) viewer.close()
            }
        }
    }

    Loader {
        anchors.fill: parent
        active: wp.detailed
        onLoaded: item.forceActiveFocus()
        sourceComponent: WorkDetail {
            card: wp.card
            since: wp.since
            sinceAt: wp.sinceAt
            now: wp.now
            onBack: wp.back()
            onClosed: wp.closed()
            onOpenChat: wp.openChat(wp.card)
            onOpenPull: (pr) => wp.openPull(pr)
            onOpenMedia: (index) => wp.openMedia(wp.card, index)
            onOpenInboxAt: (id) => wp.openInboxAt(id)
            onLinkActivated: (link) => backend.openLink(link)
        }
    }

    // an answered card leaves, and another comes under the pointer: a double click's second one isn't for it, nor a second Enter
    // (by the clock: a Timer keeps the animations' time, which can run ahead of it)
    property int settleMs: 700
    property double answeredAt: 0
    property bool settling: false
    Timer {
        interval: 50; repeat: true; running: wp.settling
        onTriggered: {
            const since = Date.now() - wp.answeredAt
            if (since >= 0 && since < wp.settleMs) return
            wp.settling = false
            wp.keepPlace()
        }
    }
    MouseArea { objectName: "workSettle"; anchors.fill: parent; z: 1; visible: wp.settling }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        visible: !wp.detailed
        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: 50
            Layout.leftMargin: 20; Layout.rightMargin: 20
            spacing: 16
            component Count: Row {
                height: 20
                property string icon: ""
                property color tint: Ui.muted
                property string text: ""
                spacing: 5
                Icon { visible: parent.icon !== ""; anchors.verticalCenter: parent.verticalCenter; name: parent.icon; size: 13; color: Ui.ink(parent.tint) }
                Item { visible: parent.icon === ""; width: 12; height: 14; anchors.verticalCenter: parent.verticalCenter; StatusLamp { anchors.centerIn: parent; status: "running" } }
                Text { anchors.verticalCenter: parent.verticalCenter; textFormat: Text.PlainText; text: parent.text; color: Ui.ink(parent.tint); font.pixelSize: Ui.fontSmall + 1 }
            }
            Row {
                objectName: "workCounts"
                spacing: 16
                Count { visible: wp.counts.needs > 0; icon: "circle-alert"; tint: Ui.bad; text: wp.counts.needs === 1 ? qsTr("1 needs you") : qsTr("%1 need you").arg(wp.counts.needs) }
                Count { visible: wp.counts.ready > 0; icon: "git-merge"; tint: Ui.ok; text: qsTr("%1 ready to merge").arg(wp.counts.ready) }
                Count { visible: wp.counts.working > 0; tint: Ui.accent; text: qsTr("%1 working").arg(wp.counts.working) }
                Chip { objectName: "workNewCount"; visible: wp.counts.new > 0; anchors.verticalCenter: parent.verticalCenter; text: qsTr("%1 new").arg(wp.counts.new); tint: Ui.accent; ink: Ui.accentInk; filled: true }
            }
            Text {
                objectName: "workSeenAt"
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignRight
                textFormat: Text.PlainText
                text: !wp.cards.length || !wp.work.seen_at ? "" : (wp.counts.new > 0 ? qsTr("You last looked at %1") : qsTr("Nothing new since %1")).arg(Ui.moment(wp.work.seen_at, wp.now))
                color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
                elide: Text.ElideRight
            }
            PrimaryButton {
                objectName: "workMarkAll"
                Layout.preferredHeight: 30
                quiet: true
                icon: "check-check"
                text: qsTr("Mark all seen")
                enabled: wp.counts.new > 0
                onClicked: backend.markWorkSeen(wp.cards.filter(c => c.new).map(c => ({ id: c.id, through: c.through })))
            }
        }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Ui.line }

        Item {
            visible: wp.cards.length === 0
            Layout.fillWidth: true; Layout.fillHeight: true
            Spinner { anchors.centerIn: parent; size: 18; running: parent.visible && !backend.workLoaded && !backend.workError }
            EmptyState {
                anchors.centerIn: parent
                width: Math.min(420, parent.width - 40)
                visible: backend.workLoaded || backend.workError !== ""
                icon: backend.workError !== "" ? "circle-alert" : "list-checks"
                title: backend.workError !== "" ? qsTr("The work couldn't be read") : qsTr("No work yet")
                text: backend.workError !== "" ? backend.workError : qsTr("When this chat starts agents, each piece of work gets a card here: its result, proof and pull requests.")
                actionText: backend.workError !== "" ? qsTr("Try again") : ""
                onAction: backend.loadWork()
            }
        }
        Flickable {
            id: list
            objectName: "workList"
            visible: wp.cards.length > 0
            Layout.fillWidth: true; Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentWidth: width
            contentHeight: groupsCol.implicitHeight + 36
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded; width: 6 }
            ColumnLayout {
                id: groupsCol
                readonly property bool ownArrows: true
                Keys.onDownPressed: (e) => wp.step(e, true)
                Keys.onUpPressed: (e) => wp.step(e, false)
                x: 20; y: 16
                width: list.width - 40
                spacing: 18
                Repeater {
                    model: wp.groups
                    delegate: ColumnLayout {
                        id: grp
                        required property var modelData
                        objectName: "workGroup_" + modelData.key
                        readonly property var rows: wp.cards.filter(c => c.group === modelData.key)
                        visible: rows.length > 0
                        Layout.fillWidth: true
                        spacing: 8
                        Text { textFormat: Text.PlainText; text: grp.modelData.text; color: Ui.muted; font.pixelSize: Ui.fontSmall; font.weight: Font.Medium; font.capitalization: Font.AllUppercase; font.letterSpacing: 0.6 }
                        GridLayout {
                            Layout.fillWidth: true
                            columns: grp.modelData.key === "working" && grp.rows.length > 1 && list.width > 820 ? 2 : 1
                            columnSpacing: 10; rowSpacing: 10
                            Repeater {
                                model: KeyedModel { key: "id"; rows: grp.rows }
                                delegate: WorkCard {
                                    required property var modelData
                                    card: modelData
                                    now: wp.now
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    Layout.preferredWidth: 1
                                    onOpened: wp.openCard(card.id)
                                    onOpenPull: (pr) => wp.openPull(pr)
                                    onOpenMedia: (index) => wp.openMedia(card, index)
                                    onOpenInboxAt: (id) => wp.openInboxAt(id)
                                    onAnswered: { wp.answeredAt = Date.now(); wp.settling = true }
                                }
                            }
                        }
                    }
                }
                ColumnLayout {
                    visible: wp.earlier.length > 0
                    Layout.fillWidth: true
                    spacing: 8
                    Item {
                        objectName: "workEarlier"
                        readonly property string rowId: "earlier"
                        property alias rowKey: earlierKey
                        implicitWidth: earlierRow.implicitWidth + 8; implicitHeight: 24
                        function act() { wp.showEarlier = !wp.showEarlier }
                        KeyPress { id: earlierKey; inset: false; onPressed: parent.act() }
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Earlier, %1").arg(wp.earlier.length)
                        Accessible.onPressAction: act()
                        Row {
                            id: earlierRow
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 6
                            Icon { anchors.verticalCenter: parent.verticalCenter; name: wp.showEarlier ? "chevron-down" : "chevron-right"; size: 14; color: Ui.muted; mirror: !wp.showEarlier && Qt.application.layoutDirection === Qt.RightToLeft }
                            Text { textFormat: Text.PlainText; text: qsTr("Earlier"); color: earlierHover.hovered || earlierKey.activeFocus ? Ui.strong : Ui.text; font.pixelSize: Ui.fontSmall + 1; font.weight: Font.Medium }
                            Text { textFormat: Text.PlainText; text: wp.earlier.length; color: Ui.muted; font.pixelSize: Ui.fontSmall + 1 }
                        }
                        HoverHandler { id: earlierHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: parent.act() }
                    }
                    Rectangle {
                        visible: wp.showEarlier
                        Layout.fillWidth: true
                        implicitHeight: earlierCol.implicitHeight + 8
                        radius: Math.max(Ui.smallRadius, 6)
                        color: Ui.surface
                        border.color: Ui.line
                        Column {
                            id: earlierCol
                            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 4
                            Repeater {
                                model: KeyedModel { key: "id"; rows: wp.showEarlier ? wp.earlier : [] }
                                delegate: GlanceRow {
                                    id: er
                                    required property var modelData
                                    readonly property var card: modelData
                                    readonly property var glyph: Ui.workGlyph(card)
                                    readonly property var pr: card.pulls[0] || null
                                    objectName: "workEarlierRow"
                                    readonly property string rowId: card.id
                                    keyed: true
                                    width: parent ? parent.width : 0
                                    implicitHeight: 40
                                    accessibleName: card.title + ", " + card.outcome
                                    onTapped: wp.openCard(card.id)
                                    Icon { name: er.glyph.icon; size: 14; color: Ui.ink(er.glyph.tint) }
                                    Text { Layout.fillWidth: true; Layout.maximumWidth: Math.min(Math.ceil(implicitWidth), er.width * 0.4); textFormat: Text.PlainText; text: er.card.title; color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; font.weight: Font.Medium; elide: Text.ElideRight }
                                    Text { Layout.fillWidth: true; textFormat: Text.PlainText; text: er.card.outcome; color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; elide: Text.ElideRight }
                                    WorkPic { visible: er.card.proof.length > 0; Layout.preferredWidth: 42; Layout.preferredHeight: 26; media: er.card.proof[0] || ({}); interactive: false }
                                    Text { visible: !!er.pr; textFormat: Text.PlainText; text: er.pr ? er.pr.repo + " #" + er.pr.number : ""; color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono }
                                    Tag { readonly property var look: er.pr ? Ui.prLook(er.pr.state, er.pr.draft) : null; visible: !!er.pr; text: look ? look.text : ""; tone: look ? look.tint : Ui.muted }
                                    Text { textFormat: Text.PlainText; text: schedule.ago(er.card.updated || 0, wp.now); color: Ui.muted; font.pixelSize: Ui.fontSmall }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
