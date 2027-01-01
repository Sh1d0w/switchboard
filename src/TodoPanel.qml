import QtQuick
import QtQuick.Controls
import Switchboard

// The chat's plan as a ribbon above the composer: a ring, the current step and "Step 3 of 4 ·
// 1 dropped" on one line. A click opens the stepper over the transcript: a segmented bar, done
// steps muted, the current one lit, dropped ones folded behind one line. A step that stands
// still (its agent stopped, waits, or is gone) says so and why, instead of "now". Rows animate in, out
// and into place as the agent edits its list. Labels match switchboard-android's PlanRibbon.
Item {
    id: panel
    // The chat's own todo list; without one, its helpers stand in as the plan.
    readonly property bool team: !(backend.todos && backend.todos.length)
    readonly property var items: team ? (backend.helperRev, backend.chat.count, backend.teamPlan()) : backend.todos
    readonly property var steps: items.filter(i => i.status !== "cancelled")
    readonly property int dropped: items.length - steps.length
    readonly property int completed: steps.filter(i => i.status === "completed").length
    // (an index: a var list hands back fresh copies, so its objects never compare equal)
    readonly property int currentIndex: {
        const i = steps.findIndex(s => s.status === "in_progress")
        return i >= 0 ? i : steps.findIndex(s => s.status !== "completed")
    }
    readonly property var current: currentIndex >= 0 ? steps[currentIndex] : undefined
    // What the server's records say of an open step that stands still (switchboard-core:
    // docs/site/reference/client-contract.md); "" at work, or a state this app doesn't know.
    function held(item) {
        const c = item && item.check, state = c && item.status !== "completed" && item.status !== "cancelled" ? String(c.state || "") : ""
        return state === "waiting" || state === "paused" || state === "outdated" ? state : ""
    }
    function heldWord(state) { return state === "waiting" ? qsTr("waiting") : state === "paused" ? qsTr("paused") : state === "outdated" ? qsTr("outdated") : "" }
    readonly property string currentHeld: held(current)
    readonly property real progress: steps.length ? completed / steps.length : 0
    readonly property bool allDone: steps.length > 0 && completed === steps.length
    readonly property bool has: items.length > 0
    function named(text) { return (backend.models, backend.providers, backend.withModelNames(text)) }
    readonly property string stepText: current ? (markdown.revision, markdown.chatTitled(named(current.content)))
                                     : allDone ? qsTr("All done") : has ? qsTr("Every step dropped") : ""
    readonly property string statusText: {
        const n = steps.length, parts = []
        if (n) parts.push(team ? qsTr("%1 of %2 agents done").arg(completed).arg(n)
                          : allDone ? qsTr("All %1 done").arg(n)
                          : qsTr("Step %1 of %2").arg(currentIndex + 1).arg(n))
        if (dropped > 0) parts.push(qsTr("%1 dropped").arg(dropped))
        else if (completed > 0 && !team && !allDone) parts.push(qsTr("%1 done").arg(completed))
        if (currentHeld) parts.push(heldWord(currentHeld))
        return parts.join(" · ")
    }
    property real maxHeight: 480        // the stepper's, over the transcript
    property bool expanded: false
    property bool showDropped: false
    function toggle() { expanded = !expanded && has }
    onHasChanged: if (!has) { expanded = false; showDropped = false }
    Shortcut { sequence: "Esc"; enabled: panel.expanded; onActivated: panel.expanded = false }

    // another chat's plan replaces this one outright rather than morphing into it
    Connections { target: backend; function onThreadSelected() { model.clear(); panel.expanded = false; panel.showDropped = false; Qt.callLater(panel.sync) } }

    implicitHeight: has ? ribbon.height + 8 : 0
    Behavior on implicitHeight { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
    opacity: has ? 1 : 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: Ui.slow } }

    // The list as a ListModel, edited in place so changes animate instead of resetting.
    ListModel { id: model }
    onItemsChanged: sync()
    onShowDroppedChanged: sync()
    function sync() {
        const want = items.map(i => ({ uid: String(i.id || ""), content: String(i.content || ""), status: String(i.status || "pending"),
                                       hold: held(i), why: held(i) ? String(i.check.why || "") : "" }))
                          .filter(w => w.status !== "cancelled" || showDropped)
        // first drop what's gone (so the rest don't animate as moved), then insert and order
        const counts = {}
        for (const w of want) counts[w.uid || w.content] = (counts[w.uid || w.content] || 0) + 1
        for (let j = model.count - 1; j >= 0; --j) {
            const k = model.get(j).uid || model.get(j).content
            if (counts[k] > 0) counts[k]--
        }
        for (let j = model.count - 1; j >= 0; --j) {
            const k = model.get(j).uid || model.get(j).content
            if (!want.some(w => (w.uid || w.content) === k) || counts[k] < 0) { model.remove(j); if (counts[k] < 0) counts[k]++ }
        }
        for (let i = 0; i < want.length; ++i) {
            const k = want[i].uid || want[i].content
            let at = -1
            for (let j = i; j < model.count; ++j)
                if ((model.get(j).uid || model.get(j).content) === k) { at = j; break }
            if (at < 0)
                model.insert(i, want[i])
            else {
                if (at !== i) model.move(at, i, 1)
                for (const k of ["status", "hold", "why"])
                    if (model.get(i)[k] !== want[i][k]) model.setProperty(i, k, want[i][k])
            }
        }
        if (model.count > want.length)
            model.remove(want.length, model.count - want.length)
    }

    component Ring: Canvas {
        id: ring
        property real value: 0
        property real shown: value
        property color tint: Ui.accentInk
        Behavior on shown { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutCubic } }
        onShownChanged: requestPaint()
        onTintChanged: requestPaint()
        implicitWidth: 22; implicitHeight: 22
        onPaint: {
            const c = getContext("2d"), r = width / 2 - 2
            c.reset()
            c.lineWidth = 3
            c.lineCap = "round"
            c.strokeStyle = Ui.lineBase
            c.beginPath(); c.arc(width / 2, height / 2, r, 0, 2 * Math.PI); c.stroke()
            if (shown > 0) {
                c.strokeStyle = tint
                c.beginPath(); c.arc(width / 2, height / 2, r, -Math.PI / 2, -Math.PI / 2 + 2 * Math.PI * shown); c.stroke()
            }
        }
    }

    // a click anywhere else closes the stepper (the composer stays usable)
    MouseArea {
        readonly property point origin: panel.expanded && panel.parent ? panel.mapFromItem(null, 0, 0) : Qt.point(0, 0)
        x: origin.x; y: origin.y
        width: panel.Window.width; height: panel.Window.height
        enabled: panel.expanded
        onPressed: (m) => { panel.expanded = false; m.accepted = false }
    }

    // ---- the ribbon ----
    Rectangle {
        id: ribbon
        objectName: "planRibbon"
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(800, parent.width - 40) // (as the composer's card)
        height: 46
        radius: Ui.cardCorner
        color: rHover.hovered || panel.expanded ? Ui.raised : Ui.surface
        border.color: Ui.line
        Behavior on color { ColorAnimation { duration: Ui.fast } }
        Ring { id: ring; x: 14; anchors.verticalCenter: parent.verticalCenter; value: panel.progress; tint: panel.allDone ? Ui.ok : Ui.accent }
        Column {
            anchors.left: ring.right
            anchors.leftMargin: 10
            anchors.right: chev.left
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            Text {
                objectName: "planStep"
                width: parent.width
                textFormat: Text.PlainText // (titles for chat ids, not links: the whole ribbon opens the stepper)
                text: panel.stepText
                color: Ui.strong
                font.pixelSize: Ui.fontLarge
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
            Text {
                objectName: "planStatus"
                width: parent.width
                textFormat: Text.PlainText
                text: panel.statusText
                color: panel.allDone ? Ui.ok : Ui.muted
                font.pixelSize: Ui.fontSmall
                font.features: { "tnum": 1 }
                elide: Text.ElideRight
            }
        }
        Icon {
            id: chev
            anchors.right: parent.right
            anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            name: "chevron-up"
            size: 16
            color: Ui.muted
            rotation: panel.expanded ? 180 : 0
            Behavior on rotation { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        }
        HoverHandler { id: rHover; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: panel.toggle() }
        Accessible.role: Accessible.Button
        Accessible.name: panel.stepText + ", " + panel.statusText
        Accessible.onPressAction: panel.toggle()
        Tip.shown: rHover.hovered && !panel.expanded
        Tip.text: panel.team ? qsTr("Show the agents") : qsTr("Show the plan")
    }

    // ---- the stepper, over the transcript ----
    SoftShadow {
        anchors.fill: card
        radius: card.radius
        offsetY: 8
        blur: 28
        color: Qt.rgba(0, 0, 0, 0.4)
        opacity: card.opacity
    }
    Rectangle {
        id: card
        objectName: "planCard"
        x: ribbon.x
        width: ribbon.width
        y: ribbon.y - height - 8
        height: Math.min(list.contentHeight + 62 + (foot.visible ? foot.height : 8), panel.maxHeight)
        Behavior on height { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        radius: Ui.cardCorner
        color: Ui.surface
        border.color: Ui.line
        clip: true
        visible: opacity > 0
        opacity: panel.expanded ? 1 : 0
        scale: panel.expanded ? 1 : 0.97
        transformOrigin: Item.Bottom
        Behavior on opacity { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        Behavior on scale { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        // a surface of its own: clicks and scrolling never reach the transcript under it
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: (w) => w.accepted = true }

        Item {
            id: head
            x: 14; y: 12
            width: parent.width - 28
            height: 44
            Text { textFormat: Text.PlainText; text: panel.team ? qsTr("Agents") : qsTr("Plan"); color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold }
            Text {
                anchors.right: parent.right
                textFormat: Text.PlainText
                text: qsTr("%1 of %2 done").arg(panel.completed).arg(panel.steps.length)
                color: panel.allDone ? Ui.ok : Ui.muted
                font.pixelSize: Ui.fontSmall
                font.features: { "tnum": 1 }
            }
            Row { // one segment a step: done, now, to do
                objectName: "planSegments"
                y: 26
                width: parent.width
                spacing: 4
                Repeater {
                    model: panel.steps.length // (a count: segments update in place, so colours animate)
                    Rectangle {
                        required property int index
                        width: (head.width - 4 * (panel.steps.length - 1)) / Math.max(1, panel.steps.length)
                        height: 5; radius: height / 2
                        color: index < panel.steps.length && panel.steps[index].status === "completed" ? Ui.ok
                             : index === panel.currentIndex ? (panel.currentHeld ? Ui.muted : Ui.accent) : Ui.lineBase
                        Behavior on color { ColorAnimation { duration: Ui.slow } }
                    }
                }
            }
        }

        ListView {
            id: list
            anchors.top: head.bottom
            anchors.topMargin: 6
            anchors.bottom: foot.visible ? foot.top : parent.bottom
            anchors.bottomMargin: foot.visible ? 0 : 8
            width: parent.width
            clip: true
            interactive: contentHeight > height
            boundsBehavior: Flickable.StopAtBounds
            model: model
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
                required property string uid
                required property string content
                required property string status
                required property string hold // what it stands still for ("" it doesn't), and why
                required property string why
                readonly property bool active: panel.current !== undefined && status !== "completed"
                                               && (uid ? String(panel.current.id || "") === uid : panel.current.content === content)
                readonly property bool finished: status === "completed"
                readonly property bool dropped: status === "cancelled"
                width: ListView.view.width
                height: label.implicitHeight + (reason.visible ? reason.implicitHeight + 2 : 0) + (active ? 16 : 12)

                Rectangle { // the current step is lit
                    anchors.fill: parent
                    anchors.leftMargin: 6
                    anchors.rightMargin: 6
                    anchors.topMargin: 1
                    anchors.bottomMargin: 1
                    radius: Ui.rowCorner
                    color: Ui.fill
                    opacity: row.active ? 1 : 0
                    Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                }
                Item { // status mark
                    id: mark
                    x: 14
                    anchors.verticalCenter: label.lineCount > 1 || reason.visible ? undefined : parent.verticalCenter
                    y: label.y + 1
                    width: 16; height: 16
                    Icon { // done: a check
                        anchors.centerIn: parent
                        name: "check"; size: 15; color: Ui.ok
                        scale: row.finished ? 1 : 0.4
                        opacity: row.finished ? 1 : 0
                        Behavior on scale { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutBack; easing.overshoot: 2.2 } }
                        Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                    }
                    Rectangle { // now: a ring with a breathing core
                        anchors.fill: parent
                        radius: Ui.rowCorner
                        color: "transparent"
                        border.width: 1.5
                        border.color: Ui.accent
                        opacity: row.active && !row.hold ? 1 : 0
                        Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                        Rectangle {
                            id: breathe
                            anchors.centerIn: parent
                            width: 6; height: 6; radius: height / 2
                            color: Ui.accent
                            SequentialAnimation on scale {
                                running: row.active && !row.hold && panel.expanded && breathe.visible
                                loops: Animation.Infinite
                                NumberAnimation { from: 0.7; to: 1.25; duration: 700; easing.type: Easing.InOutSine }
                                NumberAnimation { from: 1.25; to: 0.7; duration: 700; easing.type: Easing.InOutSine }
                            }
                        }
                    }
                    Icon { // to do (or dropped): a circle
                        anchors.centerIn: parent
                        name: row.dropped ? "circle-x" : "circle"; size: 15
                        color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.7)
                        opacity: row.finished || row.active || row.hold ? 0 : 1
                        Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                    }
                }
                Icon { // it stands still
                    objectName: "todoHold"
                    x: mark.x + (mark.width - width) / 2
                    y: mark.y + (mark.height - height) / 2
                    visible: row.hold !== ""
                    name: row.hold === "waiting" ? "clock" : row.hold === "paused" ? "pause" : "circle-alert"
                    size: 15
                    color: row.hold === "outdated" ? Ui.warn : Ui.muted
                }
                Text {
                    id: label
                    x: 40
                    y: (row.height - implicitHeight - (reason.visible ? reason.implicitHeight + 2 : 0)) / 2
                    objectName: "todoLabel"
                    width: row.width - x - (now.visible ? now.implicitWidth + 26 : 14)
                    // a chat's id (as agents write them) shows as a link to it, by its title
                    textFormat: Text.StyledText
                    text: (markdown.revision, markdown.chatLinked(panel.named(row.content)))
                    linkColor: Ui.accent
                    onLinkActivated: (link) => backend.openLink(link)
                    wrapMode: Text.Wrap
                    maximumLineCount: 3
                    elide: Text.ElideRight
                    lineHeight: 1.1
                    color: row.active ? Ui.strong : row.finished || row.dropped ? Ui.muted : Ui.text
                    font.pixelSize: Ui.fontBody
                    font.weight: row.active ? Font.DemiBold : Font.Normal
                    font.strikeout: row.dropped
                    Behavior on color { ColorAnimation { duration: Ui.normal } }
                    HoverHandler { cursorShape: label.hoveredLink ? Qt.PointingHandCursor : Qt.ArrowCursor }
                }
                Text {
                    id: reason
                    objectName: "todoWhy"
                    x: label.x
                    y: label.y + label.implicitHeight + 2
                    width: label.width
                    visible: row.why !== ""
                    textFormat: Text.PlainText
                    text: row.why
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                }
                Text {
                    id: now
                    objectName: "todoState"
                    anchors.right: parent.right
                    anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    visible: row.active || row.hold !== ""
                    textFormat: Text.PlainText
                    text: row.hold ? panel.heldWord(row.hold) : qsTr("now")
                    color: !row.hold ? Ui.accentInk : row.hold === "outdated" ? Ui.warn : Ui.muted
                    font.pixelSize: Ui.fontSmall
                    font.weight: Font.DemiBold
                }
            }
        }

        // the dropped steps, folded: one line to bring them back (or fold them again)
        Item {
            id: foot
            anchors.bottom: parent.bottom
            width: parent.width
            height: 34
            visible: panel.dropped > 0
            Text {
                objectName: "todoDroppedToggle"
                Accessible.role: Accessible.Button
                Accessible.name: text
                Accessible.onPressAction: panel.showDropped = !panel.showDropped
                x: 14; y: 6
                textFormat: Text.PlainText
                text: panel.showDropped ? (panel.dropped === 1 ? qsTr("Fold the dropped step") : qsTr("Fold the dropped steps"))
                                        : panel.dropped === 1 ? qsTr("1 dropped step folded") : qsTr("%1 dropped steps folded").arg(panel.dropped)
                color: dHover.hovered ? Ui.accentInk : Ui.muted
                font.pixelSize: Ui.fontSmall
                Behavior on color { ColorAnimation { duration: Ui.fast } }
                HoverHandler { id: dHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: panel.showDropped = !panel.showDropped }
            }
        }
    }
}
