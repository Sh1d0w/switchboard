import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts

// Skills for the composer: typing "/" at the start of a message opens a list of the project's
// skills, filtered as you type; arrows choose, Tab or Enter completes, Esc closes. While a
// message starts with a known skill, a pill above the composer says it will run. The server
// adds the skill's instructions when the message arrives; an unknown /word is sent as text.
//   SkillPicker { input: input; card: card }   // in the composer, beside its card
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

    function load() {
        const pid = backend.projectId
        if (!pid) { skills = []; return }
        const g = ++gen
        backend.request("GET", "/projects/" + pid + "/skills", null, (e, r) => {
            if (g !== gen) return
            skills = e ? [] : r.filter(s => !s.shadowed)
        })
    }
    Component.onCompleted: load()
    readonly property string pid: backend.projectId
    onPidChanged: { skills = []; load() } // another project: its skills, never the last one's
    Connections {
        target: backend
        function onSkillsChanged() { sp.load() }
    }
    // Esc closes the list for the text as it was; any edit after that may open it again
    Connections { target: sp.input; function onTextChanged() { if (sp.input.text !== sp.dismissed) sp.dismissed = "" } }

    // "/que" (only the first word, before any space) is what the list filters by
    readonly property var slash: /^\/([a-z0-9-]*)$/.exec(input.text)
    readonly property string query: slash ? slash[1] : ""
    property bool locked: false // a send is waiting (for uploads): the message is fixed until it goes
    readonly property bool shown: slash !== null && input.activeFocus && dismissed !== input.text && !locked
    onShownChanged: if (shown) { list.currentIndex = 0; load() }
    onQueryChanged: list.currentIndex = 0

    readonly property var matches: {
        const q = query
        const starts = [], within = [], described = []
        for (const s of skills) {
            if (s.name.startsWith(q)) starts.push(s)
            else if (s.name.indexOf(q) >= 0) within.push(s)
            else if (q.length > 1 && (s.description || "").toLowerCase().indexOf(q) >= 0) described.push(s)
        }
        return starts.concat(within, described)
    }
    // the skill this message runs: "/name " followed by anything
    readonly property var invokedSkill: {
        const m = /^\s*\/([a-z0-9][a-z0-9-]{0,39})(\s|$)/.exec(input.text)
        if (!m || (shown && !/\s/.test(input.text))) return null
        return skills.find(s => s.name === m[1]) || null
    }

    function complete(s) {
        if (locked) return
        input.text = "/" + s.name + " "
        input.cursorPosition = input.length
        input.forceActiveFocus()
    }

    // Called first by the composer's key handler: true when the list took the key.
    function handleKey(e) {
        if (!shown) return false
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
        case Qt.Key_Enter:
            if (e.modifiers & Qt.ShiftModifier) return false
            // the name typed in full sends it, as with any message; and Enter completes only a
            // skill whose name matches (one found by its description needs Tab or a click)
            if (!n || matches[list.currentIndex].name === query || matches[list.currentIndex].name.indexOf(query) < 0) return false
            complete(matches[list.currentIndex])
            e.accepted = true
            return true
        case Qt.Key_Escape:
            dismissed = input.text
            e.accepted = true
            return true
        }
        return false
    }

    // ---- the list ----
    Item {
        id: panelBox
        x: sp.cardAt.x
        width: Math.min(sp.card.width, 560)
        height: panel.height
        y: sp.cardAt.y - height - 10
        opacity: sp.shown ? 1 : 0
        visible: opacity > 0.01
        transform: Translate { y: sp.shown ? 0 : 10; Behavior on y { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } } }
        Behavior on opacity { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }

        RectangularShadow {
            anchors.fill: panel
            radius: panel.radius
            offset.y: 8
            blur: 30
            color: Qt.rgba(0, 0, 0, 0.45)
        }
        Rectangle {
            id: panel
            width: parent.width
            height: list.y + (empty.visible ? empty.implicitHeight + 12 : list.height + 6)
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
                Icon { name: "wand-sparkles"; size: 13; color: Ui.accent }
                Text { textFormat: Text.PlainText; text: qsTr("Skills"); color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; font.weight: Font.DemiBold }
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
                x: 6
                y: head.y + head.height + 6
                width: parent.width - 12
                height: Math.min(contentHeight, 6 * 54)
                clip: true
                model: sp.matches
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
                    height: 54
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 12
                        spacing: 11
                        Rectangle {
                            implicitWidth: 32; implicitHeight: 32
                            radius: Math.max(Ui.smallRadius, 9)
                            color: row.current ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.24) : Ui.accentSoft
                            Behavior on color { ColorAnimation { duration: Ui.fast } }
                            Icon { anchors.centerIn: parent; name: row.modelData.source === "project" ? "notebook-pen" : "wand-sparkles"; size: 15; color: Ui.accent }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 3
                            RowLayout {
                                spacing: 0
                                Layout.fillWidth: true
                                // the typed part in the accent, the rest as usual
                                Text { textFormat: Text.PlainText; text: "/" + row.modelData.name.slice(0, row.modelData.name.startsWith(sp.query) ? sp.query.length : 0); color: Ui.accent; font.family: Ui.mono; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
                                Text { textFormat: Text.PlainText; text: row.modelData.name.slice(row.modelData.name.startsWith(sp.query) ? sp.query.length : 0); color: Ui.strong; font.family: Ui.mono; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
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
                                text: row.modelData.description || ""
                                color: row.current ? Ui.text : Ui.muted
                                font.pixelSize: Ui.fontSmall + 1
                                elide: Text.ElideRight
                                Behavior on color { ColorAnimation { duration: Ui.fast } }
                            }
                        }
                    }
                    HoverHandler { cursorShape: Qt.PointingHandCursor; onHoveredChanged: if (hovered) list.currentIndex = row.index }
                    TapHandler { onTapped: sp.complete(row.modelData) }
                }
            }
            Text {
                id: empty
                visible: sp.matches.length === 0
                x: 16
                y: head.y + head.height + 8
                width: parent.width - 32
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: sp.skills.length === 0 ? qsTr("This project has no skills yet. Add them in the Skills panel (Ctrl+Shift+K).")
                                             : qsTr("No skill “/%1”: sent like this, it's an ordinary message.").arg(sp.query)
                color: Ui.muted
                font.pixelSize: Ui.fontSmall + 1
            }
        }
    }

    // ---- the pill: this message runs a skill ----
    Rectangle {
        id: pill
        readonly property bool on: sp.invokedSkill !== null && !sp.shown
        x: sp.cardAt.x + 12
        y: sp.cardAt.y - height - 8
        width: Math.min(pillRow.implicitWidth + 20, sp.card.width - 24)
        height: 28
        radius: 14
        color: Ui.raised
        border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.45)
        opacity: on ? 1 : 0
        visible: opacity > 0.01
        scale: on ? 1 : 0.96
        transformOrigin: Item.BottomLeft
        Behavior on opacity { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        Behavior on scale { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        property var last: null // kept while fading out
        Connections { target: sp; function onInvokedSkillChanged() { if (sp.invokedSkill) pill.last = sp.invokedSkill } }
        Row {
            id: pillRow
            anchors.verticalCenter: parent.verticalCenter
            x: 10
            spacing: 7
            Icon { name: "wand-sparkles"; size: 13; color: Ui.accent; anchors.verticalCenter: parent.verticalCenter }
            Text {
                textFormat: Text.PlainText
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Runs the skill")
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
            }
            Text {
                textFormat: Text.PlainText
                anchors.verticalCenter: parent.verticalCenter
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
                text: pill.last ? "· " + pill.last.description : ""
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
            }
        }
    }
}
