import QtQuick
import Switchboard
import QtQuick.Controls
import QtQuick.Layouts

// The feed: what agents and automations posted, beside the Dashboard's cards. The page puts it
// in a column of its own or, narrow, below them, and leaves it out while there is nothing.
Item {
    id: page
    objectName: "dashFeed"
    property var now: Date.now()
    property string scope: "" // a project id, "" all of them
    property bool feedUnreadOnly: false
    property var shownElsewhere: [] // alerts that are a row of their project's card
    readonly property alias menuOpen: feedMenu.menuOpen
    readonly property bool failed: backend.feedError !== "" && (backend.connected || feedItems.length === 0) // (offline: what was read stays)
    readonly property bool wanted: backend.feedSupported && (feedItems.length > 0 || backend.feedNext !== "" || backend.feedError !== "" || scope !== "" || feedUnreadOnly)
    signal dismissed(var item)
    implicitHeight: head.height + 6 + feedCol.implicitHeight
    onScopeChanged: backend.loadFeed(scope)

    readonly property var feedItems: backend.feed.filter(i => (scope === "" || i.project_id === scope) && shownElsewhere.indexOf(i.id) < 0)
    // the server's count for the scope shown (it covers every page, not just the one loaded)
    readonly property int feedNew: Math.max(0, (backend.feedProject === page.scope ? backend.feedUnread : feedItems.filter(i => !i.read).length)
                                               - (backend.feedProject === page.scope ? backend.feed.filter(i => !i.read && shownElsewhere.indexOf(i.id) >= 0).length : 0))
    function feedIcon(kind) {
        return ({ digest: "notebook-pen", list: "tag", alert: "triangle-alert", reminder: "alarm-clock", note: "message-square-text" })[kind] || "notebook-pen"
    }
    function feedTint(kind) {
        return ({ digest: Ui.accent, list: Ui.link, alert: Ui.bad, reminder: Ui.warn, note: Ui.muted })[kind] || Ui.muted
    }
    function dayLabel(day) {
        const t = new Date(page.now); t.setHours(0, 0, 0, 0)
        if (day === t.getTime()) return qsTr("Today")
        if (day === t.getTime() - 86400000) return qsTr("Yesterday")
        return new Date(day).toLocaleDateString(Qt.locale(), "ddd d MMM")
    }
    // Needs a look (every unread alert), Pinned, then a day each; unread before read in a
    // group. Nothing here reads page.now: the 30 s clock changes a due time or a label, not
    // the groups, so a tick never rebuilds the list (the labels are drawn by the delegates).
    readonly property var feedGroups: {
        const all = feedItems.filter(i => !page.feedUnreadOnly || !i.read)
        const byTime = (a, b) => (b.updated || 0) - (a.updated || 0)
        const looks = all.filter(i => !i.read && i.kind === "alert").sort(byTime)
        const pinned = all.filter(i => looks.indexOf(i) < 0 && i.pinned).sort(byTime)
        const rest = all.filter(i => looks.indexOf(i) < 0 && pinned.indexOf(i) < 0)
        const out = []
        if (looks.length) out.push({ key: "looks", kind: "looks", tone: Ui.bad, items: looks })
        if (pinned.length) out.push({ key: "pinned", kind: "pinned", tone: Ui.accent, items: pinned })
        const days = []
        rest.forEach(i => {
            const d = new Date(i.updated || 0); d.setHours(0, 0, 0, 0)
            let g = days.find(x => x.day === d.getTime())
            if (!g) { g = { key: "d" + d.getTime(), kind: "day", day: d.getTime(), tone: Ui.muted, items: [] }; days.push(g) }
            g.items.push(i)
        })
        days.sort((a, b) => b.day - a.day)
        days.forEach(g => {
            g.items.sort((a, b) => (a.read ? 1 : 0) - (b.read ? 1 : 0) || byTime(a, b))
            out.push(g)
        })
        return out
    }
    // One flat list for the card: a header row per group, then its items, keyed by the item's
    // id (group headers "g/…") so KeyedModel keeps a row's delegate — its markdown and its
    // hover state — while another item or a tick changes the rest.
    readonly property var feedRows: {
        const out = []
        for (const g of feedGroups) {
            out.push({ id: "g/" + g.key, group: true, gkey: g.key, kind: g.kind, day: g.day || 0, tone: g.tone, count: g.items.length })
            for (const it of g.items)
                out.push({ id: it.id, group: false, item: it })
        }
        return out
    }
    function feedGroupLabel(row) {
        if (row.kind === "looks") return qsTr("Needs a look")
        if (row.kind === "pinned") return qsTr("Pinned")
        return page.dayLabel(row.day)
    }
    function fmtTime(ms) { return new Date(ms).toLocaleTimeString(Qt.locale(), Locale.ShortFormat) }
    // a reminder's due time: "Due today · 17:00", "2 h late", "Due 14 Dec · 09:00"
    function fmtDue(item) {
        const due = item.due || 0
        if (!due) return ""
        const d = new Date(due), at = d.toLocaleTimeString(Qt.locale(), "HH:mm")
        const start = new Date(due); start.setHours(0, 0, 0, 0)
        const today = new Date(page.now); today.setHours(0, 0, 0, 0)
        const day = start.getTime() === today.getTime() ? qsTr("today")
                  : start.getTime() === today.getTime() + 86400000 ? qsTr("tomorrow")
                  : new Date(due).toLocaleDateString(Qt.locale(), "d MMM")
        if (due < page.now) {
            const late = page.now - due
            return late < 3600000 ? qsTr("Due %1 · %2 · late").arg(day).arg(at)
                                  : qsTr("%1 h late").arg(Math.floor(late / 3600000))
        }
        return qsTr("Due %1 · %2").arg(day).arg(at)
    }
    function soft(c, a) { return Qt.rgba(c.r, c.g, c.b, a) }
    function projectName(pid) {
        const p = backend.projects.find(x => x.id === pid)
        return p ? (p.name || p.id) : pid
    }

    RowLayout {
        id: head
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
        height: 32
        spacing: 8
        Text { textFormat: Text.PlainText; text: qsTr("Feed"); color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold }
        Text {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            text: [page.scope === "" ? "" : page.projectName(page.scope), page.feedNew > 0 ? qsTr("%1 new").arg(page.feedNew) : "", page.feedUnreadOnly ? qsTr("unread only") : ""].filter(x => x).join(" · ")
            color: Ui.muted; font.pixelSize: Ui.fontSmall
            elide: Text.ElideRight
        }
        RowMenu {
            id: feedMenu
            objectName: "feedMenu"
            items: [{ key: "read", icon: "check-check", label: qsTr("Mark all read") },
                    { key: "unread", icon: page.feedUnreadOnly ? "check" : "circle-dot", label: qsTr("Unread only") },
                    { key: "p/", icon: page.scope === "" ? "check" : "layers", label: qsTr("All projects") }]
                .concat(backend.projects.map(p => ({ key: "p/" + p.id, icon: page.scope === p.id ? "check" : "folder", label: p.name || p.id })))
            onPicked: (k) => {
                if (k === "read") backend.feedReadAll(page.scope)
                else if (k === "unread") page.feedUnreadOnly = !page.feedUnreadOnly
                else page.scope = k.slice(2)
            }
        }
    }

    ColumnLayout {
        id: feedCol
        anchors.left: parent.left; anchors.right: parent.right
        anchors.top: head.bottom; anchors.topMargin: 6
        spacing: 2

        // the read failed (an unreachable server, a refused route): say so, and offer it again
        Column {
            visible: backend.feedSupported && page.failed
            Layout.fillWidth: true
            width: feedCol.width
            spacing: 8
            topPadding: 30
            Icon { anchors.horizontalCenter: parent.horizontalCenter; name: "circle-alert"; size: 18; color: page.soft(Ui.bad, 0.85) }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                textFormat: Text.PlainText
                text: qsTr("The feed couldn't be read")
                color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
            }
            Text {
                width: Math.min(parent.width - 40, 420)
                anchors.horizontalCenter: parent.horizontalCenter
                horizontalAlignment: Text.AlignHCenter
                textFormat: Text.PlainText
                text: backend.feedError
                color: Ui.muted; font.pixelSize: Ui.fontSmall; wrapMode: Text.Wrap
            }
            PrimaryButton {
                anchors.horizontalCenter: parent.horizontalCenter
                quiet: true
                text: qsTr("Try again")
                onClicked: backend.loadFeed(page.scope)
            }
        }

        Text {
            visible: backend.feedLoaded && !page.failed && page.feedGroups.length === 0
            Layout.fillWidth: true
            Layout.topMargin: 12
            horizontalAlignment: Text.AlignHCenter
            textFormat: Text.PlainText
            text: page.feedUnreadOnly ? qsTr("Nothing unread") : qsTr("Nothing posted yet")
            color: Ui.muted; font.pixelSize: Ui.fontBody
        }

        // one row list, keyed by id: a group header, then its items. A tick or another
        // item changing leaves every row's delegate (its markdown, its hover) in place.
        Repeater {
            model: KeyedModel {
                key: "id"
                rows: backend.feedSupported && backend.feedLoaded && !page.failed ? page.feedRows : []
            }
            delegate: Item {
                id: feedRow
                required property var modelData
                Layout.fillWidth: true
                Layout.topMargin: feedRow.modelData.group ? (feedRow.modelData.kind === "looks" ? 2 : 8) : 0
                implicitHeight: feedRow.modelData.group ? header.implicitHeight + 4 : itemLoader.height

                RowLayout { // a group's label, its hairline and count
                    id: header
                    visible: feedRow.modelData.group
                    width: parent.width
                    height: implicitHeight
                    spacing: 8
                    Text {
                        textFormat: Text.PlainText
                        text: feedRow.modelData.group ? page.feedGroupLabel(feedRow.modelData) : ""
                        color: feedRow.modelData.tone || Ui.muted
                        font.pixelSize: Ui.fontSmall; font.weight: Font.Medium
                    }
                    Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
                    Text {
                        textFormat: Text.PlainText
                        text: feedRow.modelData.count || 0
                        color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono
                    }
                }
                Loader {
                    id: itemLoader
                    active: !feedRow.modelData.group
                    width: parent.width
                    sourceComponent: itemRow
                    // (the row reads its item through the delegate, so an in-place update of
                    // a kept row — a read, a pin, another app's change — shows at once)
                    onLoaded: if (item) item.rowDelegate = feedRow
                }
            }
        }

        // the foot: what the feed is, and the page after
        RowLayout {
            visible: backend.feedLoaded && !page.failed && (page.feedGroups.length > 0 || backend.feedNext !== "")
            Layout.fillWidth: true
            Layout.leftMargin: 8; Layout.rightMargin: 8
            Layout.topMargin: 10; Layout.bottomMargin: 2
            spacing: 6
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: qsTr("Read items go after 30 days, unread after 90")
                color: Ui.muted; font.pixelSize: Ui.fontSmall; wrapMode: Text.Wrap
            }
            Text {
                visible: backend.feedNext !== ""
                textFormat: Text.PlainText
                text: qsTr("Older")
                color: olderHover.hovered ? Ui.strong : Ui.muted
                font.pixelSize: Ui.fontSmall
                HoverHandler { id: olderHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: backend.loadMoreFeed() }
            }
        }
    }

    // one item: a rail while unread, its kind's icon, the title, the source, and its body
    // (read ones keep one line); pin, read and dismiss on hover
    Component {
        id: itemRow
        Item {
            id: fi
            // (the delegate that loaded this row: its modelData is the row, kept live, so a
            // change the model makes in place shows here without a reload)
            property var rowDelegate
            property var item: rowDelegate ? rowDelegate.modelData.item : ({})
            readonly property bool unread: !item.read
            readonly property bool alert: item.kind === "alert"
            readonly property color tone: page.feedTint(item.kind)
            readonly property var labels: item.labels || []
            // Operator posted it (switchboard-core: docs/site/reference/operator.md, "Feed
            // post"): its headset, "from Operator", and nothing in it leads out of the app
            readonly property bool fromOperator: item.from === "operator"
            function sourceLine() {
                const src = fromOperator ? qsTr("from Operator") : item.source, project = page.scope === "" ? page.projectName(item.project_id) : ""
                return [src, project === src ? "" : project, page.fmtTime(item.updated || 0)].filter(x => x).join(" \u00b7 ")
            }
            readonly property bool hovered: fiHover.hovered
            implicitHeight: fiRow.implicitHeight + (unread ? 18 : 8)
            Layout.fillWidth: true

            // (the rail is the alert's red; no outline around the whole item)
            Rectangle {
                anchors.fill: parent
                radius: Ui.rowCorner
                color: fi.hovered ? Ui.raised : "transparent"
            }
            Rectangle {
                visible: fi.unread
                width: 3
                radius: width / 2
                color: fi.tone
                anchors.left: parent.left; anchors.leftMargin: 2
                anchors.top: parent.top; anchors.topMargin: 6
                anchors.bottom: parent.bottom; anchors.bottomMargin: 6
            }
            HoverHandler { id: fiHover }

            RowLayout {
                id: fiRow
                anchors.left: parent.left; anchors.right: parent.right
                anchors.top: parent.top; anchors.bottom: parent.bottom
                anchors.leftMargin: 12; anchors.rightMargin: 8
                anchors.topMargin: unread ? 8 : 6
                anchors.bottomMargin: unread ? 10 : 6
                spacing: 10
                Rectangle {
                    Layout.preferredWidth: 22; Layout.preferredHeight: 22
                    Layout.alignment: Qt.AlignTop
                    radius: Ui.thumbCorner
                    color: page.soft(fi.tone, fi.unread ? 0.16 : 0.08)
                    Icon {
                        objectName: "feedIcon"
                        anchors.centerIn: parent
                        name: fi.fromOperator ? "headset" : page.feedIcon(fi.item.kind)
                        size: 13
                        color: fi.unread ? fi.tone : page.soft(Ui.muted, 0.9)
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: fi.item.title || ""
                            color: fi.unread ? Ui.strong : Ui.text
                            font.pixelSize: Ui.fontBody
                            font.weight: fi.unread ? Font.DemiBold : Font.Normal
                            elide: Text.ElideRight
                        }
                        Rectangle {
                            visible: fi.alert && fi.unread && (fi.item.severity === "attention" || fi.item.severity === "urgent")
                            radius: Ui.thumbCorner
                            color: page.soft(Ui.bad, 0.16)
                            implicitWidth: sevText.implicitWidth + 10
                            implicitHeight: 16
                            Text {
                                id: sevText
                                anchors.centerIn: parent
                                textFormat: Text.PlainText
                                text: fi.item.severity === "urgent" ? qsTr("Urgent") : qsTr("Attention")
                                color: fi.item.severity === "urgent" ? Ui.bad : Ui.warn
                                font.pixelSize: Ui.fontSmall; font.weight: Font.Medium
                            }
                        }
                    }
                    Text { // (a line of its own: the title keeps its room)
                        textFormat: Text.PlainText
                        text: fi.sourceLine()
                        color: Ui.muted; font.pixelSize: Ui.fontSmall
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    RichMessage {
                        visible: fi.unread && (fi.item.body || "") !== ""
                        Layout.fillWidth: true
                        text: fi.item.body || ""
                        fontSize: Ui.fontBody
                        noLinks: fi.fromOperator
                    }
                    RowLayout {
                        visible: fi.unread && (fi.labels.length > 0 || fi.item.due > 0 || (!fi.fromOperator && (!!fi.item.artifact || !!fi.item.url)))
                        Layout.fillWidth: true
                        spacing: 6
                        Repeater {
                            model: fi.unread ? fi.labels.slice(0, 6) : []
                            delegate: Rectangle {
                                required property string modelData
                                radius: Ui.thumbCorner
                                color: page.soft(Ui.muted, 0.12)
                                implicitWidth: labText.implicitWidth + 10
                                implicitHeight: 16
                                Text {
                                    id: labText
                                    anchors.centerIn: parent
                                    textFormat: Text.PlainText
                                    text: modelData
                                    color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono
                                }
                            }
                        }
                        Text {
                            visible: fi.item.due > 0
                            textFormat: Text.PlainText
                            text: page.fmtDue(fi.item)
                            color: fi.item.due < page.now ? Ui.bad : Ui.warn
                            font.pixelSize: Ui.fontSmall; font.family: Ui.mono
                        }
                        Item { Layout.fillWidth: true }
                        Text {
                            visible: !fi.fromOperator && (!!fi.item.artifact || !!fi.item.url)
                            textFormat: Text.PlainText
                            text: fi.item.artifact ? qsTr("Open the report") : qsTr("Open the link")
                            color: linkHover.hovered ? Ui.strong : Ui.link
                            font.pixelSize: Ui.fontSmall
                            elide: Text.ElideRight
                            Layout.maximumWidth: fi.width * 0.5
                            HoverHandler { id: linkHover; cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: backend.openLink(fi.item.artifact ? "artifact:" + fi.item.artifact : fi.item.url) }
                        }
                    }
                }
            }
            // the actions, over the item's top right corner on hover: not in the row, so a
            // narrow card's title keeps its room and nothing runs past the edge
            Rectangle {
                anchors.right: parent.right; anchors.rightMargin: 6
                anchors.top: parent.top; anchors.topMargin: 8
                visible: fi.hovered
                radius: height / 2
                color: Ui.raised
                border.color: Ui.line
                implicitWidth: actionRow.implicitWidth + 4
                implicitHeight: 24
                Row {
                    id: actionRow
                    anchors.centerIn: parent
                    spacing: 2
                    Rectangle {
                        objectName: "feedPin"
                        width: 22; height: 22; radius: Ui.thumbCorner
                        color: pinHover.hovered ? Ui.surface : "transparent"
                        Icon { anchors.centerIn: parent; name: "bookmark"; size: 13; color: fi.item.pinned ? Ui.accentInk : Ui.muted }
                        HoverHandler { id: pinHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: backend.patchFeed(fi.item.id, { pinned: !fi.item.pinned }) }
                        Tip.shown: pinHover.hovered
                        Tip.text: fi.item.pinned ? qsTr("Unpin") : qsTr("Pin")
                    }
                    Rectangle {
                        objectName: "feedRead"
                        width: 22; height: 22; radius: Ui.thumbCorner
                        color: readHover.hovered ? Ui.surface : "transparent"
                        Icon { anchors.centerIn: parent; name: fi.unread ? "check" : "undo-2"; size: 13; color: Ui.muted }
                        HoverHandler { id: readHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: backend.patchFeed(fi.item.id, { read: !fi.item.read }) }
                        Tip.shown: readHover.hovered
                        Tip.text: fi.unread ? qsTr("Mark read") : qsTr("Mark unread")
                    }
                    Rectangle {
                        objectName: "feedDismiss"
                        width: 22; height: 22; radius: Ui.thumbCorner
                        color: xHover.hovered ? Ui.surface : "transparent"
                        Icon { anchors.centerIn: parent; name: "x"; size: 13; color: Ui.muted }
                        HoverHandler { id: xHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: page.dismissed(fi.item) }
                        Tip.shown: xHover.hovered
                        Tip.text: qsTr("Dismiss")
                    }
                }
            }
        }
    }
}
