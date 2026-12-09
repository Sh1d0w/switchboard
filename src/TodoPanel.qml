import QtQuick
import QtQuick.Controls
import QtQuick.Effects

// The chat's plan: a floating card beside the transcript. Collapses to a pill showing
// progress and the current step; when the window is too narrow to sit beside the text it
// starts as the pill and floats over the transcript when opened. A pill that wouldn't clear
// the text either sits in the chat dock's row instead (docked), so it never lies on a
// message. Items animate in, out and
// into place as the agent edits its list. A finished (completed or cancelled) item stays a
// moment, then folds away behind an "N done · Show" row; the counts still include it.
Item {
    id: panel
    // The chat's own todo list; without one, its helpers stand in as the plan.
    readonly property bool team: !(backend.todos && backend.todos.length)
    readonly property var items: team ? (backend.helperRev, backend.chat.count, backend.teamPlan()) : backend.todos
    readonly property int done: items.filter(i => i.status === "completed" || i.status === "cancelled").length
    readonly property var current: items.find(i => i.status === "in_progress")
    readonly property real progress: items.length ? done / items.length : 0
    readonly property bool allDone: items.length > 0 && done === items.length
    property bool roomy: true          // there's space beside the transcript column
    property real maxHeight: 480
    property bool peek: false           // opened while narrow: floats over the text
    // The pill in the chat dock's row (ChatPane: no room for it beside the text): the height
    // of the dock's pills, and its step gives way to them (stepRoom; under 48 px it goes).
    property bool docked: false
    property real stepRoom: 220
    readonly property bool has: items.length > 0
    readonly property real pillWidth: pill.implicitWidth
    // its widest beside the text (a step at its 220 px) and its least in the dock (no step):
    // neither depends on where it is or on the step's words, so the chat decides its place
    // from them and a new step never moves it
    readonly property real widestWidth: pillRing.width + 8 + pillCount.implicitWidth + 8 + 220 + 26
    readonly property real baseWidth: pillRing.width + 8 + pillCount.implicitWidth + 20
    readonly property bool expanded: roomy ? openPref : peek

    // open or collapsed, remembered on this computer
    property bool openPref: String(backend.pref("todoPanel/open", true)) === "true" // (QSettings may hand back text)
    function toggle() {
        if (roomy) { openPref = !openPref; backend.setPref("todoPanel/open", openPref) }
        else peek = !peek
    }
    onRoomyChanged: peek = false

    // Finished items fold away `linger` ms after they were seen finishing; ones already finished
    // when a chat's list first loads start folded (the client only knows when it saw the change).
    property int linger: 5000
    // show the finished items anyway, remembered on this computer
    property bool showDone: String(backend.pref("todoPanel/showDone", false)) === "true"
    function setShowDone(on) { showDone = on; backend.setPref("todoPanel/showDone", on) }
    onShowDoneChanged: refresh()
    // id || content -> when seen finished (0: already finished on load). Keyed like the rows: two
    // id-less items with the same text share a stamp, and a reused id keeps its old one while it
    // stays finished. Both only shift when a row folds; nothing is lost.
    property var doneAt: ({})
    property bool seeded: false         // the chat's list (or its team plan) has loaded
    property bool seededTeam: false
    property int hidden: 0              // finished rows folded away
    property bool lingering: false      // some finished row is still waiting to fold
    function isFinished(st) { return st === "completed" || st === "cancelled" }
    function folded(status, k, now) { return isFinished(status) && !showDone && now - (doneAt[k] || 0) >= linger }
    function refresh() {
        const now = Date.now()
        let n = 0, waiting = false
        for (let j = 0; j < model.count; ++j) {
            const r = model.get(j)
            const k = r.id || r.content
            const fin = isFinished(r.status)
            const gone = folded(r.status, k, now)
            if (gone) n++
            else if (fin && !showDone) waiting = true
            if (r.gone !== gone) model.setProperty(j, "gone", gone)
        }
        hidden = n
        lingering = waiting
    }
    Timer { interval: 250; repeat: true; running: panel.lingering; onTriggered: panel.refresh() }

    // fades out before it hides
    opacity: items.length > 0 ? 1 : 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: Ui.slow } }
    // another chat's plan replaces this one outright rather than morphing into it; its list
    // loads afresh. (Later: the backend has cleared its list, but todosChanged comes after this
    // signal, so `items` here is still the old chat's binding value.)
    Connections { target: backend; function onThreadSelected() { model.clear(); panel.doneAt = {}; panel.seeded = false; Qt.callLater(panel.sync) } }
    width: expanded ? 300 : pill.implicitWidth
    height: expanded ? card.height : pill.height
    Behavior on width { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }

    // The list as a ListModel, edited in place so changes animate instead of resetting.
    ListModel { id: model }
    onItemsChanged: sync()
    function sync() {
        const want = items.map(i => ({ id: String(i.id || ""), content: String(i.content || ""), status: String(i.status || "pending"), gone: false }))
        // the first list of a chat (or its first own list after its team plan) is history: what's
        // finished in it starts folded; later finishes are stamped now and linger
        // (A heuristic: e.g. a cached chat's team plan can re-evaluate before threadSelected, or a
        // deleted project's chat clears without a new list, so a finished item may now and then
        // linger once instead of starting folded. Harmless: it folds after `linger`.)
        const fresh = !seeded || seededTeam !== team
        if (want.length) { if (fresh) doneAt = {}; seeded = true; seededTeam = team }
        for (const w of want) {
            const k = w.id || w.content
            if (!isFinished(w.status)) delete doneAt[k]
            else if (doneAt[k] === undefined) doneAt[k] = fresh ? 0 : Date.now()
            w.gone = folded(w.status, k, Date.now()) // (so a row loaded finished is folded from the start)
        }
        // first drop what's gone (so the rest don't animate as moved), then insert and order
        const counts = {}
        for (const w of want) counts[w.id || w.content] = (counts[w.id || w.content] || 0) + 1
        for (let j = model.count - 1; j >= 0; --j) {
            const k = model.get(j).id || model.get(j).content
            if (counts[k] > 0) counts[k]--
        }
        for (let j = model.count - 1; j >= 0; --j) {
            const k = model.get(j).id || model.get(j).content
            if (!want.some(w => (w.id || w.content) === k) || counts[k] < 0) { model.remove(j); if (counts[k] < 0) counts[k]++ }
        }
        for (let i = 0; i < want.length; ++i) {
            const k = want[i].id || want[i].content
            let at = -1
            for (let j = i; j < model.count; ++j)
                if ((model.get(j).id || model.get(j).content) === k) { at = j; break }
            if (at < 0)
                model.insert(i, want[i])
            else {
                if (at !== i) model.move(at, i, 1)
                if (model.get(i).status !== want[i].status) model.setProperty(i, "status", want[i].status)
            }
        }
        if (model.count > want.length)
            model.remove(want.length, model.count - want.length)
        refresh()
    }

    component Ring: Canvas {
        id: ring
        property real value: 0
        property real shown: value
        property color tint: Ui.accent
        Behavior on shown { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutCubic } }
        onShownChanged: requestPaint()
        onTintChanged: requestPaint()
        implicitWidth: 18; implicitHeight: 18
        onPaint: {
            const c = getContext("2d"), r = width / 2 - 2
            c.reset()
            c.lineWidth = 2.5
            c.lineCap = "round"
            c.strokeStyle = Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.25)
            c.beginPath(); c.arc(width / 2, height / 2, r, 0, 2 * Math.PI); c.stroke()
            if (shown > 0) {
                c.strokeStyle = tint
                c.beginPath(); c.arc(width / 2, height / 2, r, -Math.PI / 2, -Math.PI / 2 + 2 * Math.PI * shown); c.stroke()
            }
        }
    }

    SoftShadow {
        visible: panel.expanded || !panel.docked // (in the dock's row it is one of the pills: flat)
        anchors.fill: panel.expanded ? card : pill
        radius: panel.expanded ? card.radius : pill.radius
        offsetY: 8
        blur: panel.roomy ? 22 : 30
        color: Qt.rgba(0, 0, 0, panel.roomy ? 0.28 : 0.45)
    }

    // the card is a surface of its own: clicks and scrolling never reach the transcript under it
    MouseArea {
        anchors.fill: panel.expanded ? card : pill
        acceptedButtons: Qt.AllButtons
        onWheel: (w) => w.accepted = true
        z: -1
    }

    // ---- collapsed ----
    Rectangle {
        id: pill
        objectName: "planPill"
        anchors.right: parent.right
        visible: opacity > 0
        opacity: panel.expanded ? 0 : 1
        Behavior on opacity { NumberAnimation { duration: Ui.fast } }
        height: panel.docked ? 26 : 34
        radius: height / 2
        implicitWidth: prow.implicitWidth + (panel.docked ? 20 : 26)
        color: pHover.hovered ? Ui.raised : Ui.surface
        border.color: Ui.line
        Behavior on color { ColorAnimation { duration: Ui.fast } }
        Row {
            id: prow
            anchors.centerIn: parent
            spacing: 8
            Ring { id: pillRing; anchors.verticalCenter: parent.verticalCenter; value: panel.progress; tint: panel.allDone ? Ui.ok : Ui.accent }
            Text {
                id: pillCount
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: qsTr("%1 / %2").arg(panel.done).arg(panel.items.length)
                color: Ui.strong
                font.pixelSize: Ui.fontSmall + 1
                font.weight: Font.DemiBold
                font.features: { "tnum": 1 }
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                id: pillStep
                width: Math.min(implicitWidth, panel.docked ? panel.stepRoom : 220)
                visible: text !== "" && (!panel.docked || panel.stepRoom >= 48)
                // (titles for chat ids, not links: the whole pill toggles the plan)
                text: panel.current ? (markdown.revision, markdown.chatTitled(panel.current.content)) : panel.allDone ? qsTr("All done") : ""
                color: Ui.text
                font.pixelSize: Ui.fontSmall + 1
                elide: Text.ElideRight
            }
        }
        HoverHandler { id: pHover; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: panel.toggle() }
        ToolTip.visible: pHover.hovered
        ToolTip.text: qsTr("Show the plan")
        ToolTip.delay: 600
    }

    // ---- expanded ----
    Rectangle {
        id: card
        objectName: "planCard"
        width: 300
        anchors.right: parent.right
        visible: opacity > 0
        opacity: panel.expanded ? 1 : 0
        scale: panel.expanded ? 1 : 0.96
        transformOrigin: Item.TopRight
        Behavior on opacity { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        Behavior on scale { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        height: Math.min(head.height + list.contentHeight + 20, panel.maxHeight)
        Behavior on height { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        radius: 14
        color: Ui.surface
        border.color: Ui.line
        clip: true

        Item {
            id: head
            width: parent.width
            height: 56
            Ring { x: 14; y: 13; width: 20; height: 20; value: panel.progress; tint: panel.allDone ? Ui.ok : Ui.accent }
            Column {
                x: 44; y: 10
                spacing: 1
                Text { textFormat: Text.PlainText; text: panel.team ? qsTr("Agents") : qsTr("Plan"); color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
                Text {
                    textFormat: Text.PlainText
                    text: panel.allDone ? qsTr("All %1 done").arg(panel.items.length) : qsTr("%1 of %2 done").arg(panel.done).arg(panel.items.length)
                    color: panel.allDone ? Ui.ok : Ui.muted
                    font.pixelSize: Ui.fontSmall
                }
            }
            IconButton {
                anchors.right: parent.right
                anchors.rightMargin: 8
                y: 12
                icon: "minimize-2"
                tip: qsTr("Collapse")
                onClicked: panel.toggle()
            }
            Rectangle { // progress
                x: 14; y: head.height - 8
                width: parent.width - 28; height: 3; radius: 1.5
                color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.18)
                Rectangle {
                    height: parent.height; radius: 1.5
                    width: parent.width * panel.progress
                    color: panel.allDone ? Ui.ok : Ui.accent
                    Behavior on width { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutCubic } }
                    Behavior on color { ColorAnimation { duration: Ui.slow } }
                }
            }
        }

        ListView {
            id: list
            anchors.top: head.bottom
            anchors.topMargin: 6
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 8
            width: parent.width
            clip: true
            interactive: contentHeight > height
            boundsBehavior: Flickable.StopAtBounds
            model: model
            spacing: 0 // (the gap is inside each row, so folded rows leave none)
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            add: Transition {
                ParallelAnimation {
                    NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.slow; easing.type: Easing.OutCubic }
                    NumberAnimation { property: "x"; from: 12; to: 0; duration: Ui.slow; easing.type: Easing.OutCubic }
                }
            }
            remove: Transition {
                ParallelAnimation {
                    NumberAnimation { property: "opacity"; to: 0; duration: Ui.normal }
                    NumberAnimation { property: "x"; to: -12; duration: Ui.normal; easing.type: Easing.InCubic }
                }
            }
            // (moved and displaced rows also finish an add that was cut short: faded, or off to the side)
            displaced: Transition {
                NumberAnimation { properties: "y"; duration: Ui.normal; easing.type: Easing.OutCubic }
                NumberAnimation { property: "opacity"; to: 1; duration: Ui.normal }
                NumberAnimation { property: "x"; to: 0; duration: Ui.normal }
            }
            move: Transition {
                NumberAnimation { properties: "y"; duration: Ui.normal; easing.type: Easing.OutCubic }
                NumberAnimation { property: "opacity"; to: 1; duration: Ui.normal }
                NumberAnimation { property: "x"; to: 0; duration: Ui.normal }
            }

            delegate: Item {
                id: row
                property string id: ""
                required property string content
                required property string status
                required property bool gone     // finished and folded away
                readonly property bool active: status === "in_progress"
                readonly property bool finished: status === "completed"
                readonly property bool dropped: status === "cancelled"
                width: ListView.view.width
                height: gone ? 0 : body.height + 2
                Behavior on height { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                visible: height > 0
                clip: true

                Item {
                    id: body
                    width: row.width
                    height: label.implicitHeight + 14
                    opacity: row.gone ? 0 : 1
                    Behavior on opacity { NumberAnimation { duration: Ui.normal } }

                    Rectangle { // the current step is lit
                        anchors.fill: parent
                        anchors.leftMargin: 6
                        anchors.rightMargin: 6
                        radius: 8
                        color: Ui.accentSoft
                        opacity: row.active ? 1 : 0
                        Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                    }
                    Item { // status mark
                        id: mark
                        x: 16; y: 8
                        width: 16; height: 16
                        Rectangle { // pending / cancelled: a hollow circle
                            anchors.fill: parent
                            radius: 8
                            color: "transparent"
                            border.width: 1.5
                            border.color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.6)
                            opacity: row.finished || row.active ? 0 : 1
                            Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                            Rectangle { visible: row.dropped; anchors.centerIn: parent; width: 9; height: 1.5; rotation: -45; color: Ui.muted }
                        }
                        Rectangle { // in progress: a ring with a breathing core
                            anchors.fill: parent
                            radius: 8
                            color: "transparent"
                            border.width: 1.5
                            border.color: Ui.accent
                            opacity: row.active ? 1 : 0
                            Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                            Rectangle {
                                anchors.centerIn: parent
                                width: 6; height: 6; radius: 3
                                color: Ui.accent
                                SequentialAnimation on scale {
                                    running: row.active
                                    loops: Animation.Infinite
                                    NumberAnimation { from: 0.7; to: 1.25; duration: 700; easing.type: Easing.InOutSine }
                                    NumberAnimation { from: 1.25; to: 0.7; duration: 700; easing.type: Easing.InOutSine }
                                }
                            }
                        }
                        Rectangle { // done: a filled check that pops in
                            anchors.fill: parent
                            radius: 8
                            color: Ui.ok
                            scale: row.finished ? 1 : 0.4
                            opacity: row.finished ? 1 : 0
                            Behavior on scale { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutBack; easing.overshoot: 2.2 } }
                            Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                            Icon { anchors.centerIn: parent; name: "check"; size: 12; color: Ui.bg }
                        }
                    }
                    Text {
                        id: label
                        x: 42; y: 7
                        objectName: "todoLabel"
                        width: row.width - x - 16
                        // a chat's id (as agents write them) shows as a link to it, by its title
                        textFormat: Text.StyledText
                        text: (markdown.revision, markdown.chatLinked(row.content))
                        linkColor: Ui.accent
                        onLinkActivated: (link) => backend.openLink(link)
                        wrapMode: Text.Wrap
                        maximumLineCount: 3
                        elide: Text.ElideRight
                        lineHeight: 1.1
                        color: row.active ? Ui.strong : row.finished || row.dropped ? Ui.muted : Ui.text
                        font.pixelSize: Ui.fontSmall + 1
                        font.weight: row.active ? Font.DemiBold : Font.Normal
                        font.strikeout: row.dropped
                        Behavior on color { ColorAnimation { duration: Ui.normal } }
                        HoverHandler { cursorShape: label.hoveredLink ? Qt.PointingHandCursor : Qt.ArrowCursor }
                    }
                }
            }

            // the finished items, folded away: one row to bring them back (or fold them again)
            footer: Item {
                width: ListView.view.width
                readonly property bool shown: panel.hidden > 0 || (panel.showDone && panel.done > 0)
                height: shown ? 30 : 0
                visible: shown
                Text {
                    id: doneToggle
                    objectName: "todoDoneToggle"
                    Accessible.role: Accessible.Button
                    Accessible.name: text
                    Accessible.onPressAction: panel.setShowDone(!panel.showDone)
                    x: 42; y: 7
                    textFormat: Text.PlainText
                    text: panel.showDone ? qsTr("Hide done") : qsTr("%1 done · Show").arg(panel.hidden)
                    color: tHover.hovered ? Ui.accent : Ui.muted
                    font.pixelSize: Ui.fontSmall
                    Behavior on color { ColorAnimation { duration: Ui.fast } }
                    HoverHandler { id: tHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: panel.setShowDone(!panel.showDone) }
                }
            }
        }
    }
}
