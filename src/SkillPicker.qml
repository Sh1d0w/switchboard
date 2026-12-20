import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts

// The composer's "/" commands: typing "/" at the start of a message opens a list in two
// sections, the built-in actions first (/compact, /clear: they act on the chat's context and
// send nothing) and then the project's skills, filtered as you type; arrows choose across
// both, Tab completes, Enter completes or runs, Esc closes. While a message starts with a
// known skill, or is an action, a pill above the composer says what it does. The server adds
// a skill's instructions when the message arrives; an unknown /word is sent as text.
// /clear asks first: its first Enter (or click) arms it, the second clears.
//   SkillPicker { input: input; card: card }   // in the composer, beside its card
//   send(): if (skillPicker.takeTyped(text)) return   // an action runs instead of a message
Item {
    id: sp
    required property Item input // the composer's TextArea
    required property Item card  // the composer's card, which the list sits above
    z: 10
    // where the card is, in this item (which fills the chat pane); recomputed on resizes
    readonly property point cardAt: (width, height, card.width, card.height, card.parent.y, card.x, card.mapToItem(sp, 0, 0))

    property var skills: []      // the project's skills in effect: {name, description, arguments, source, overrides}
    property string dismissed: "" // the text Esc closed the list for
    property int gen: 0
    property string armed: ""    // an action that waits for its confirmation ("clear")

    // The built-in actions (the server's POST /threads/{id}/compact and /clear).
    readonly property var actions: [
        { action: true, name: "compact", icon: "fold-vertical",
          description: qsTr("Summarise the conversation so far to free the agent's context") },
        { action: true, name: "clear", icon: "eraser",
          description: qsTr("Start the agent afresh: only its instructions and memory. The transcript stays") }
    ]
    signal ran(string name) // an action was sent to the server

    function load() {
        const pid = backend.projectId
        if (!pid) { skills = []; return }
        const g = ++gen
        backend.request("GET", "/projects/" + pid + "/skills", null, (e, r) => {
            if (g !== gen) return
            // (a skill named like an action can't run from here: the action does)
            skills = e ? [] : r.filter(s => !s.shadowed && !sp.actions.some(a => a.name === s.name))
        })
    }
    Component.onCompleted: load()
    readonly property string pid: backend.projectId
    onPidChanged: { skills = []; load() } // another project: its skills, never the last one's
    Connections {
        target: backend
        function onSkillsChanged() { sp.load() }
    }
    // Esc closes the list for the text as it was; any edit after that may open it again. An
    // armed action waits only while the message still is that action.
    Connections {
        target: sp.input
        function onTextChanged() {
            if (sp.input.text !== sp.dismissed) sp.dismissed = ""
            if (sp.armed && sp.input.text.trim() !== "/" + sp.armed) sp.armed = ""
        }
    }

    // "/que" (only the first word, before any space) is what the list filters by
    readonly property var slash: /^\/([a-z0-9-]*)$/.exec(input.text)
    readonly property string query: slash ? slash[1] : ""
    property bool locked: false // a send is waiting (for uploads): the message is fixed until it goes
    readonly property bool shown: slash !== null && input.activeFocus && dismissed !== input.text && !locked
    onShownChanged: if (shown) { list.currentIndex = 0; load() }
    // the first row, or the skill named exactly what's typed (Enter sends that: handleKey)
    onQueryChanged: list.currentIndex = Math.max(0, matches.findIndex(m => !m.action && m.name === query))

    // names that start with the query, then names that hold it, then (two letters on, and for
    // skills only) descriptions: the actions come first, so their wordy descriptions mustn't
    // put one before the skill whose name is being typed
    function rank(items, q, byDescription) {
        const starts = [], within = [], described = []
        for (const s of items) {
            if (s.name.startsWith(q)) starts.push(s)
            else if (s.name.indexOf(q) >= 0) within.push(s)
            else if (byDescription && q.length > 1 && (s.description || "").toLowerCase().indexOf(q) >= 0) described.push(s)
        }
        return starts.concat(within, described)
    }
    readonly property var actionMatches: rank(actions, query, false)
    readonly property var skillMatches: rank(skills, query, true)
    readonly property var matches: actionMatches.concat(skillMatches) // one list: the arrows go across both sections

    // the skill this message runs: "/name " followed by anything
    readonly property var invokedSkill: {
        const m = /^\s*\/([a-z0-9][a-z0-9-]{0,39})(\s|$)/.exec(input.text)
        if (!m || (shown && !/\s/.test(input.text))) return null
        return skills.find(s => s.name === m[1]) || null
    }
    // the action this message is: "/compact" or "/clear", nothing else
    function actionIn(text) {
        const m = /^\s*\/([a-z]+)\s*$/.exec(text)
        return m ? actions.find(a => a.name === m[1]) || null : null
    }
    readonly property var invokedAction: actionIn(input.text)

    function complete(s) {
        if (locked) return
        input.text = "/" + s.name + (s.action ? "" : " ") // (an action takes nothing after it)
        input.cursorPosition = input.length
        input.forceActiveFocus()
    }

    // Enter or a click on a row. A skill completes; an action completes until the message is
    // that action, then runs (a click runs it at once).
    function choose(s, clicked) {
        if (locked) return
        if (!s.action) return complete(s)
        if (!clicked && input.text.trim() !== "/" + s.name) return complete(s)
        if (input.text.trim() !== "/" + s.name) complete(s)
        run(s.name)
    }

    // Runs an action on the open chat; /clear the second time only.
    function run(name) {
        if (locked) return
        if (!backend.threadId) { // (said, not swallowed)
            backend.toast(qsTr("Open a chat first: /%1 acts on the open chat").arg(name))
            return
        }
        if (name === "clear" && armed !== "clear") {
            armed = "clear"
            input.forceActiveFocus()
            return
        }
        armed = ""
        input.text = ""
        const tid = backend.threadId
        backend.request("POST", "/threads/" + tid + "/" + name, null, (e, r) => {
            if (e) backend.toast(e)
            else if (r && r.after_turn)
                backend.toast(name === "compact" ? qsTr("The context is compacted when the agent's current turn ends")
                                                 : qsTr("The context is cleared when the agent's current turn ends"))
            else if (name === "compact") backend.toast(qsTr("Compacting the context…"))
        })
        ran(name)
    }

    // The composer's send: true when the message is an action (it ran, or now asks first).
    function takeTyped(text) {
        const a = actionIn(text)
        if (!a) return false
        run(a.name)
        return true
    }

    // Called first by the composer's key handler: true when the list took the key.
    function handleKey(e) {
        if (!shown) {
            if (e.key === Qt.Key_Escape && armed) { // the pill's "Esc cancels"
                armed = ""
                e.accepted = true
                return true
            }
            return false
        }
        const n = matches.length
        switch (e.key) {
        case Qt.Key_Up:
            if (n) list.currentIndex = (list.currentIndex - 1 + n) % n
            e.accepted = true
            return true
        case Qt.Key_Down:
            if (n) list.currentIndex = (list.currentIndex + 1) % n
            e.accepted = true
            return true
        case Qt.Key_Tab:
            if (n) complete(matches[list.currentIndex])
            e.accepted = true
            return true
        case Qt.Key_Return:
        case Qt.Key_Enter: {
            if (e.modifiers & Qt.ShiftModifier) return false
            if (!n) return false
            // (the highlighted row: a skill named exactly what's typed is highlighted first,
            // onQueryChanged, so /comp + Enter sends that skill and not /compact)
            const s = matches[list.currentIndex]
            if (s.action) {
                choose(s, false)
                e.accepted = true
                return true
            }
            // the name typed in full sends it, as with any message; and Enter completes only a
            // skill whose name matches (one found by its description needs Tab or a click)
            if (s.name === query || s.name.indexOf(query) < 0) return false
            complete(s)
            e.accepted = true
            return true
        }
        case Qt.Key_Escape:
            if (armed) armed = ""
            else dismissed = input.text
            e.accepted = true
            return true
        }
        return false
    }

    // ---- the list ----
    Item {
        id: panelBox
        objectName: "slashPanel"
        x: sp.cardAt.x
        width: Math.min(sp.card.width, 560)
        height: panel.height
        y: sp.cardAt.y - height - 10
        opacity: sp.shown ? 1 : 0
        visible: opacity > 0.01
        transform: Translate { y: sp.shown ? 0 : 10; Behavior on y { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } } }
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
            height: list.y + list.height + (empty.visible ? empty.implicitHeight + 14 : 6)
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
                Item { Layout.fillWidth: true }
                KeyCap { text: qsTr("Tab"); tint: Ui.muted; pixelSize: Ui.fontSmall - 1 }
                Text { textFormat: Text.PlainText; text: qsTr("complete"); color: Ui.muted; font.pixelSize: Ui.fontSmall - 1; Layout.rightMargin: 6 }
                KeyCap { text: qsTr("Enter"); tint: Ui.muted; pixelSize: Ui.fontSmall - 1 }
                Text { textFormat: Text.PlainText; text: qsTr("choose"); color: Ui.muted; font.pixelSize: Ui.fontSmall - 1; Layout.rightMargin: 6 }
                KeyCap { text: qsTr("Esc"); tint: Ui.muted; pixelSize: Ui.fontSmall - 1 }
                Text { textFormat: Text.PlainText; text: qsTr("close"); color: Ui.muted; font.pixelSize: Ui.fontSmall - 1 }
            }

            ListView {
                id: list
                objectName: "slashList"
                x: 6
                y: head.y + head.height + 2
                width: parent.width - 12
                height: Math.min(contentHeight, 6 * 54 + 2 * 28)
                clip: true
                model: sp.matches
                boundsBehavior: Flickable.StopAtBounds
                // (the highlight doesn't move the view: the current row, with its heading, is kept in it)
                onCurrentIndexChanged: if (currentIndex >= 0) positionViewAtIndex(currentIndex, ListView.Contain)
                // the highlight covers the row, never its section's heading
                highlightFollowsCurrentItem: false
                highlight: Rectangle {
                    y: list.currentItem ? list.currentItem.y + list.currentItem.headH : 0
                    width: list.width
                    height: 54
                    radius: Math.max(Ui.smallRadius, 9)
                    color: Ui.selection
                    border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.35)
                    Behavior on y { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
                }
                ScrollBar.vertical: ScrollBar { policy: list.contentHeight > list.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff }
                delegate: Item {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property bool current: ListView.isCurrentItem
                    readonly property bool isAction: !!modelData.action
                    readonly property bool armed: isAction && sp.armed === modelData.name
                    // the first row of a section carries its heading (not a row: the arrows skip it)
                    readonly property bool first: index === 0 || !!sp.matches[index - 1].action !== isAction
                    readonly property real headH: first ? 28 : 0
                    readonly property string typed: modelData.name.startsWith(sp.query) ? sp.query : ""
                    width: list.width
                    height: headH + 54

                    RowLayout {
                        objectName: "slashSection"
                        visible: row.first
                        x: 10
                        width: parent.width - 22
                        height: row.headH
                        spacing: 6
                        Icon { name: row.isAction ? "zap" : "wand-sparkles"; size: 12; color: Ui.muted }
                        Text {
                            textFormat: Text.PlainText
                            text: row.isAction ? qsTr("Actions") : qsTr("Skills")
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall
                            font.weight: Font.DemiBold
                            font.letterSpacing: 0.4
                        }
                        Rectangle { Layout.fillWidth: true; Layout.leftMargin: 4; implicitHeight: 1; color: Ui.line }
                    }

                    RowLayout {
                        x: 10
                        y: row.headH
                        width: parent.width - 10
                        height: 54
                        spacing: 11
                        Rectangle {
                            implicitWidth: 32; implicitHeight: 32
                            radius: Math.max(Ui.smallRadius, 9)
                            readonly property color tint: row.armed ? Ui.warn : Ui.accent
                            color: row.current || row.armed ? Qt.rgba(tint.r, tint.g, tint.b, 0.24) : Qt.rgba(tint.r, tint.g, tint.b, 0.12)
                            Behavior on color { ColorAnimation { duration: Ui.fast } }
                            Icon {
                                anchors.centerIn: parent
                                name: row.isAction ? row.modelData.icon : row.modelData.source === "project" ? "notebook-pen" : "wand-sparkles"
                                size: 15
                                color: parent.tint
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.rightMargin: 12
                            spacing: 3
                            RowLayout {
                                spacing: 0
                                Layout.fillWidth: true
                                // the typed part in the accent, the rest as usual
                                Text { textFormat: Text.PlainText; text: "/" + row.typed; color: Ui.accent; font.family: Ui.mono; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
                                Text { textFormat: Text.PlainText; text: row.modelData.name.slice(row.typed.length); color: Ui.strong; font.family: Ui.mono; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
                                Text {
                                    visible: !!row.modelData.arguments
                                    Layout.leftMargin: 8
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: row.modelData.arguments || ""
                                    color: Ui.muted
                                    font.pixelSize: Ui.fontSmall
                                    font.italic: true
                                    elide: Text.ElideRight
                                }
                                Item { Layout.fillWidth: !row.modelData.arguments }
                                Chip {
                                    visible: row.modelData.source === "project"
                                    Layout.leftMargin: 8
                                    text: row.modelData.overrides ? qsTr("project · replaces built-in") : qsTr("project")
                                    tint: Ui.ok
                                    implicitHeight: 18
                                }
                            }
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: row.armed ? qsTr("Press Enter again (or click) to clear the agent's context") : row.modelData.description || ""
                                color: row.armed ? Ui.warn : row.current ? Ui.text : Ui.muted
                                font.pixelSize: Ui.fontSmall + 1
                                elide: Text.ElideRight
                                Behavior on color { ColorAnimation { duration: Ui.fast } }
                            }
                        }
                    }
                    Item { // the row, not its heading, takes the pointer
                        y: row.headH
                        width: parent.width
                        height: 54
                        HoverHandler { cursorShape: Qt.PointingHandCursor; onHoveredChanged: if (hovered) list.currentIndex = row.index }
                        TapHandler { onTapped: sp.choose(row.modelData, true) }
                    }
                }
            }
            Text {
                id: empty
                // no skills at all, or nothing matches what's typed
                visible: sp.matches.length === 0 || (sp.skills.length === 0 && sp.query === "")
                x: 16
                y: list.y + list.height + 6
                width: parent.width - 32
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: sp.matches.length > 0 ? qsTr("This project has no skills yet. Add them in the Skills panel (Ctrl+P, then Skills).")
                                            : qsTr("No action or skill “/%1”: sent like this, it's an ordinary message.").arg(sp.query)
                color: Ui.muted
                font.pixelSize: Ui.fontSmall + 1
            }
        }
    }

    // ---- the pill: what this message does (a skill runs, an action, or one that asks first) ----
    Rectangle {
        id: pill
        objectName: "slashPill"
        readonly property bool on: (sp.invokedSkill !== null || sp.invokedAction !== null) && !sp.shown
        x: sp.cardAt.x + 12
        y: sp.cardAt.y - height - 8
        width: Math.min(pillRow.implicitWidth + 20, sp.card.width - 24)
        height: 28
        radius: 14
        color: Ui.raised
        readonly property color tint: sp.armed ? Ui.warn : Ui.accent
        border.color: Qt.rgba(tint.r, tint.g, tint.b, 0.45)
        opacity: on ? 1 : 0
        visible: opacity > 0.01
        scale: on ? 1 : 0.96
        transformOrigin: Item.BottomLeft
        Behavior on opacity { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        Behavior on scale { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        property var last: null // kept while fading out
        Connections {
            target: sp
            function onInvokedSkillChanged() { if (sp.invokedSkill) pill.last = sp.invokedSkill }
            function onInvokedActionChanged() { if (sp.invokedAction) pill.last = sp.invokedAction }
        }
        Row {
            id: pillRow
            anchors.verticalCenter: parent.verticalCenter
            x: 10
            spacing: 7
            readonly property bool action: !!(pill.last && pill.last.action)
            Icon { name: pillRow.action ? pill.last.icon : "wand-sparkles"; size: 13; color: pill.tint; anchors.verticalCenter: parent.verticalCenter }
            Text {
                textFormat: Text.PlainText
                anchors.verticalCenter: parent.verticalCenter
                text: sp.armed ? qsTr("Press Enter again to clear the agent's context")
                               : pillRow.action ? qsTr("Runs the action") : qsTr("Runs the skill")
                color: sp.armed ? Ui.warn : Ui.muted
                font.pixelSize: Ui.fontSmall
            }
            Text {
                textFormat: Text.PlainText
                anchors.verticalCenter: parent.verticalCenter
                visible: !sp.armed
                text: pill.last ? "/" + pill.last.name : ""
                color: Ui.accent
                font.family: Ui.mono
                font.pixelSize: Ui.fontSmall
                font.weight: Font.DemiBold
            }
            Text {
                textFormat: Text.PlainText
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, sp.card.width - 260)
                elide: Text.ElideRight
                text: sp.armed ? "· " + qsTr("Esc cancels") : pill.last ? "· " + pill.last.description : ""
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
            }
        }
    }
}
