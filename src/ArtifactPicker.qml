import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// "#" references to artifacts in the composer: typing "#" (at the start, after a space or an
// opening bracket or quote; not in a word, a heading "# ", code or a link) opens the project's
// artifacts, newest first, filtered on their titles as you type with the @ picker's matcher
// (every word, any order: "#plan auth"; Mentions::matchRank), the best matches first.
// Arrows choose, Tab or Enter puts the link in ([Title](artifact:<id>), as agents write one),
// Esc closes it for that #. Nothing matching (or no artifacts): no list, and Enter sends. A
// query of digits alone ("#1", "#123": an issue's number) never opens it, whatever the titles
// hold (Mentions::refQuery). The server names the linked artifacts under the message for the agent to
// read (switchboard-core: internal/core/artifacts.go artifactRefNote). The links' look and
// their atomic delete are the composer's Mentions (artifactLinks).
//   ArtifactPicker { input: input; card: card; tracker: tokens; rivalAt: mentionPicker.live ? mentionPicker.at : -1 }
Item {
    id: ap
    required property Item input     // the composer's TextArea
    required property Item card      // the composer's card, which the list sits above
    required property QtObject tracker // the composer's Mentions
    property bool locked: false      // a send is waiting (for uploads): the message is fixed until it goes
    property int rivalAt: -1         // where an @ being typed starts: the one nearer the cursor wins
    z: 10
    // where the card is, in this item (which fills the chat pane); recomputed on resizes
    readonly property point cardAt: (width, height, card.width, card.height, card.parent.y, card.x, card.mapToItem(ap, 0, 0))

    // the # being typed after: re-read once the text and the cursor have settled
    property var q: ({ at: -1, query: "" })
    function reread() { q = tracker.refQuery(input.text, input.cursorPosition) }
    Connections {
        target: ap.input
        function onTextChanged() { Qt.callLater(ap.reread) }
        function onCursorPositionChanged() { Qt.callLater(ap.reread) }
    }
    readonly property int at: q.at
    readonly property string query: q.query || ""
    property int dismissedAt: -1 // the # Esc closed the list for
    // the # typed in this editing session: only that one opens the list (not a "#word" a draft,
    // a restored message or an undo brings back)
    property int armedAt: -1
    function reset() { armedAt = -1; dismissedAt = -1 }
    readonly property bool live: at >= 0 && at === armedAt && dismissedAt !== at
    // The rows, only while a typed # is open (never for a "#word" the text just holds), and
    // filtered in C++ over the backend's own list: a project can hold a thousand artifacts,
    // which are then not carried through QML on each keystroke. listRev: the list reloaded.
    property int listRev: 0
    Connections { target: backend; function onArtifactsChanged() { ap.listRev++ } }
    readonly property var rows: live && !locked ? (listRev, backend.artifactRefRows(query, 50)) : []
    readonly property bool contends: live && rows.length > 0 // (with an @ being typed: nothing to list doesn't hide the models)
    readonly property bool shown: contends && !(rivalAt > at) && input.activeFocus && input.preeditText === ""
    property double now: Date.now()
    onShownChanged: if (shown) { now = Date.now(); list.currentIndex = 0 }

    // the highlighted row, by artifact: kept when the list reloads (an agent saved one), the
    // first one again when the query changes
    property string selectedId: ""
    property string rowsQuery: ""
    onRowsChanged: {
        const keep = query === rowsQuery ? rows.findIndex(r => r.id === selectedId) : -1
        rowsQuery = query
        list.currentIndex = keep >= 0 ? keep : 0
    }
    // the # Esc closed it for is gone: a # typed there again opens it
    Connections {
        target: ap.input
        function onTextChanged() {
            if (ap.dismissedAt >= 0 && ap.input.text.charAt(ap.dismissedAt) !== "#") ap.dismissedAt = -1
            if (ap.input.text === "") ap.reset() // (sent, or cleared)
        }
    }

    function choose(r) {
        if (locked || !r || at < 0) return
        const a = at, end = input.cursorPosition
        input.remove(a, end)
        const spaced = input.text.charAt(a) === " "
        input.insert(a, r.link + (spaced ? "" : " "))
        input.cursorPosition = a + r.link.length + 1
        armedAt = -1
        input.forceActiveFocus()
    }

    // Called by the composer's key handler: true when the list took the key.
    function handleKey(e) {
        if (e.text === "#" && !locked) armedAt = Math.min(input.selectionStart, input.selectionEnd) // (where it goes)
        // (the list follows the text a moment later: a key that acts on it reads the text as it
        // is now, so "#zz" typed fast and Enter sends instead of inserting what "#" listed)
        if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter || e.key === Qt.Key_Tab) reread()
        if (!shown) return false
        const n = rows.length
        switch (e.key) {
        case Qt.Key_Up:
            list.currentIndex = (list.currentIndex - 1 + n) % n
            e.accepted = true
            return true
        case Qt.Key_Down:
            list.currentIndex = (list.currentIndex + 1) % n
            e.accepted = true
            return true
        case Qt.Key_Tab:
            choose(rows[list.currentIndex])
            e.accepted = true
            return true
        case Qt.Key_Return:
        case Qt.Key_Enter:
            if (e.modifiers & Qt.ShiftModifier) return false
            choose(rows[list.currentIndex])
            e.accepted = true
            return true
        case Qt.Key_Escape:
            dismissedAt = at
            e.accepted = true
            return true
        }
        return false
    }

    function ago(ms) {
        const s = (ap.now - ms) / 1000
        if (s < 45) return qsTr("just now")
        if (s < 3600) return qsTr("%1 min ago").arg(Math.max(1, Math.round(s / 60)))
        if (s < 86400) return qsTr("%1 h ago").arg(Math.round(s / 3600))
        if (s < 172800) return qsTr("yesterday")
        if (s < 7 * 86400) return qsTr("%1 days ago").arg(Math.round(s / 86400))
        return new Date(ms).toLocaleDateString(Qt.locale(), Locale.ShortFormat)
    }

    Item {
        id: panelBox
        objectName: "artifactRefPanel"
        x: ap.cardAt.x
        width: Math.min(ap.card.width, 560)
        height: panel.height
        y: ap.cardAt.y - height - 10
        opacity: ap.shown ? 1 : 0
        visible: opacity > 0.01
        transform: Translate { y: ap.shown ? 0 : 10; Behavior on y { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } } }
        Behavior on opacity { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }

        SoftShadow {
            anchors.fill: panel
            radius: panel.radius
            offsetY: 8
            blur: 30
            color: Qt.rgba(0, 0, 0, 0.45)
        }
        Rectangle {
            id: panel
            width: parent.width
            height: foot.y + foot.height
            Behavior on height { NumberAnimation { duration: Ui.fast; easing.type: Easing.OutCubic } }
            radius: Math.max(Ui.radius, 14)
            color: Ui.raised
            border.color: Ui.line
            clip: true

            RowLayout {
                id: head
                x: 14; y: 10
                width: parent.width - 28
                height: 22
                spacing: 6
                Icon { name: "hash"; size: 13; color: Ui.accent }
                Text { textFormat: Text.PlainText; text: qsTr("Artifacts"); color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; font.weight: Font.DemiBold }
                Item { Layout.fillWidth: true }
                KeyCap { text: qsTr("Enter"); tint: Ui.muted; pixelSize: Ui.fontSmall - 1 }
                Text { textFormat: Text.PlainText; text: qsTr("insert"); color: Ui.muted; font.pixelSize: Ui.fontSmall - 1; Layout.rightMargin: 6 }
                KeyCap { text: qsTr("Esc"); tint: Ui.muted; pixelSize: Ui.fontSmall - 1 }
                Text { textFormat: Text.PlainText; text: qsTr("close"); color: Ui.muted; font.pixelSize: Ui.fontSmall - 1 }
            }

            ListView {
                id: list
                objectName: "artifactRefList"
                onCurrentIndexChanged: {
                    ap.selectedId = ap.rows[currentIndex] ? ap.rows[currentIndex].id : ""
                    if (currentIndex >= 0) positionViewAtIndex(currentIndex, ListView.Contain)
                }
                x: 6
                y: head.y + head.height + 6
                width: parent.width - 12
                // (a short window: no taller than the room above the composer, two rows at least)
                height: Math.min(contentHeight, 6 * 46, Math.max(92, ap.cardAt.y - 10 - y - foot.height - 12))
                clip: true
                model: ap.rows
                boundsBehavior: Flickable.StopAtBounds
                highlightMoveDuration: 140
                highlightMoveVelocity: -1
                highlightFollowsCurrentItem: true
                highlight: Rectangle {
                    radius: Math.max(Ui.smallRadius, 9)
                    color: Ui.selection
                    border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.35)
                }
                ScrollBar.vertical: ScrollBar { policy: list.contentHeight > list.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff }
                delegate: Item {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property bool current: ListView.isCurrentItem
                    width: list.width
                    height: 46
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 12
                        spacing: 10
                        Rectangle { // its kind
                            implicitWidth: 30; implicitHeight: 30
                            radius: Math.max(Ui.smallRadius, 8)
                            color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, row.current ? 0.24 : 0.12)
                            Behavior on color { ColorAnimation { duration: Ui.fast } }
                            Icon { anchors.centerIn: parent; name: Ui.artifactIcon(row.modelData.kind); size: 15; color: Ui.accent }
                        }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText // (an agent's title: never markup)
                            text: row.modelData.title
                            color: Ui.strong
                            font.pixelSize: Ui.fontBody
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                        }
                        Text {
                            textFormat: Text.PlainText
                            text: (row.modelData.version > 1 ? "v" + row.modelData.version + "  ·  " : "") + ap.ago(row.modelData.updated)
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall
                        }
                    }
                    HoverHandler { cursorShape: Qt.PointingHandCursor; onHoveredChanged: if (hovered) list.currentIndex = row.index }
                    TapHandler { onTapped: ap.choose(row.modelData) }
                }
            }
            Item { // what a reference does
                id: foot
                x: 0
                y: list.y + list.height + 6
                width: parent.width
                height: footText.implicitHeight + 18
                Rectangle { x: 1; width: parent.width - 2; height: 1; color: Ui.line }
                Text {
                    id: footText
                    x: 14; y: 9
                    width: parent.width - 28
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: qsTr("Links the artifact in your message: the agent reads its current version before it acts.")
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                }
            }
        }
    }
}
