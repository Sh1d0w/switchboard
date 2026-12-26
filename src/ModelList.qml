import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as B
import QtQuick.Layouts

// The list every model picker opens (the chat's ModelPicker, a setting's ModelSelect): a search
// field, the setting's own choices, then the models by account with older ones folded. Words
// typed match a model's name, id and account, and give one flat list, the best match first.
//   ModelList { models: backend.models; value: id; onPicked: (id) => … }
ColumnLayout {
    id: ml
    property var models: []     // the models offered
    property var choices: []    // the setting's own: [{ id, name, note }]
    property string value: ""   // the choice now
    property string note: ""    // under the list, until something is searched
    property alias between: middle.data // between the list and the note
    property real bodyMax: 330  // the height of the choices and the list at most
    property bool steady: false // it opens upwards: it keeps its height while searching, so the field stays put
    property bool active: true  // it shows: a closed one has no rows to keep
    property var arrow: null    // (dir, event) => taken: ← and → in the search field
    readonly property alias query: filter.text
    readonly property bool searching: query.trim() !== ""
    signal picked(string id)

    property var unfolded: []   // the accounts whose older models show
    readonly property var fresh: ({
        pins: choices.filter(c => query.toLowerCase().split(/\s+/).every(w => (c.name + " " + (c.note || "")).toLowerCase().includes(w))),
        rows: (backend.models, backend.providers, active ? backend.modelRows(models, query, [value], unfolded) : [])
    })
    property var pins: []
    property var rows: []
    readonly property int matches: rows.filter(r => r.type === "model").length

    // the highlighted row: the pins', then the list's
    property int at: 0
    // (set by light(), not bound: a change of the rows moves at in the same step)
    property var highlighted: null
    function light() { highlighted = (at < pins.length ? pins[at] : rows[at - pins.length]) || null }
    onAtChanged: light()
    readonly property string highlightedId: highlighted ? highlighted.id : ""
    // the model the keys chose last: the mouse over the list doesn't move it, nor does a fold's row
    property string target: ""
    function follow() { if (highlighted && highlighted.type === "model") target = highlighted.id }

    function indexOf(id) {
        const p = pins.findIndex(c => c.id === id)
        if (p >= 0) return p
        const r = rows.findIndex(x => x.type === "model" && x.id === id)
        return r < 0 ? -1 : r + pins.length
    }
    function show(i, mode) {
        at = Math.max(0, Math.min(pins.length + rows.length - 1, i))
        light()
        if (at < pins.length) return
        list.positionViewAtIndex(at - pins.length, mode === undefined ? ListView.Contain : mode)
        // (the account's header stays on top: not over the row)
        const row = list.itemAtIndex(at - pins.length)
        if (row && !searching && row.y - list.contentY < head) list.contentY = Math.max(list.originY, row.y - head)
    }
    readonly property int head: 30
    function goBack() { show([target, value].filter((id, i) => i > 0 || id).map(indexOf).find(i => i >= 0) ?? 0); follow() }
    // (as soon as they change: Enter right after a letter takes what shows)
    onFreshChanged: take()
    property string placed: "" // the search the highlight was placed for
    function take() {
        const was = highlighted, before = list.itemAtIndex(at - pins.length)
        const seen = before !== null && before.y + before.height > list.contentY && before.y < list.contentY + list.height
        let top = null // the first row in sight
        for (let y = 0; !list.atYBeginning && !top && y < list.height; y += 16) top = list.itemAt(20, list.contentY + y)
        const kept = top ? { row: top.modelData, y: top.y - list.contentY } : null
        pins = fresh.pins
        rows = fresh.rows
        if (query !== placed) {
            placed = query
            if (searching) { show(0); follow() } else goBack()
            return
        }
        // the same search: the highlight stays on its row, and the rows in sight where they were
        const find = r => rows.findIndex(x => x.type === r.type && x.id === r.id && x.group === r.group)
        list.positionViewAtBeginning()
        list.forceLayout()
        const first = kept ? find(kept.row) : -1
        if (first >= 0) {
            list.positionViewAtIndex(first, ListView.Beginning)
            list.contentY = list.itemAtIndex(first).y - kept.y
            list.returnToBounds()
        }
        const i = !was ? -1 : was.type ? find(was) : pins.findIndex(c => c.id === was.id)
        if (i < 0) goBack()
        else if (!was.type) show(i)
        else if (seen) show(i + pins.length)
        else { at = i + pins.length; light() }
        if (target !== "" && indexOf(target) < 0) target = indexOf(value) >= 0 ? value : ""
    }
    function move(d) {
        show(at + d)
        follow()
        const row = at < pins.length ? pinRows.itemAt(at) : list.itemAtIndex(at - pins.length)
        if (row) filter.Accessible.announce(row.Accessible.name, Accessible.Polite) // (the focus stays in the search)
    }
    function reset() {
        unfolded = []
        target = ""
        filter.text = ""
        seen = null
        filter.forceActiveFocus()
        const i = indexOf(value)
        show(i < 0 ? 0 : i, ListView.Center)
        follow()
    }
    function choose(i) {
        const r = i < pins.length ? pins[i] : rows[i - pins.length]
        if (!r) return
        if (r.type !== "older") { picked(r.id); return }
        at = i
        light()
        unfolded = r.open ? unfolded.filter(g => g !== r.group) : unfolded.concat([r.group])
    }
    // the mouse highlights when it moves, not when rows move under it
    property var seen: null
    function hover(i, p) {
        if (seen && seen.x === p.x && seen.y === p.y) return
        seen = Qt.point(p.x, p.y)
        at = i
    }
    // text with the searched words in the accent (StyledText)
    function mark(text) {
        const esc = s => s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
        const words = query.trim().split(/\s+/).filter(w => w).map(w => w.replace(/[.*+?^${}()|[\]\\]/g, "\\$&"))
        if (!words.length) return esc(text)
        return text.split(new RegExp("(" + words.join("|") + ")", "i"))
                   .map((s, i) => i % 2 ? "<font color=\"" + Ui.accent + "\">" + esc(s) + "</font>" : esc(s)).join("")
    }

    spacing: 0

    component ModelRow: Rectangle {
        id: mr
        required property int index
        required property var modelData
        property int offset: 0
        readonly property bool older: modelData.type === "older"
        readonly property bool chosen: !older && modelData.id === ml.value
        readonly property bool lit: ml.at === index + offset
        height: 32
        radius: Math.max(Ui.smallRadius, 5)
        color: lit ? Ui.accentSoft : "transparent"
        Accessible.role: Accessible.ListItem
        Accessible.name: older ? olderText.text : [modelData.name, modelData.account || "", modelData.untested ? qsTr("untested") : "", modelData.chatOnly ? qsTr("chat only") : "", modelData.note || modelData.context || ""].filter(s => s).join(", ")
        Accessible.selected: chosen
        Accessible.onPressAction: ml.choose(index + offset)
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 9
            anchors.rightMargin: 11
            spacing: 8
            Item {
                Layout.preferredWidth: 16
                Layout.preferredHeight: 16
                Icon { anchors.centerIn: parent; visible: mr.chosen; name: "check"; size: 15; color: Ui.accent }
                Icon { anchors.centerIn: parent; visible: mr.older; name: "chevron-right"; size: 14; color: Ui.muted; rotation: mr.modelData.open ? 90 : 0 }
            }
            Text {
                id: olderText
                visible: mr.older
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: mr.modelData.open ? qsTr("Hide older models") : mr.modelData.count === 1 ? qsTr("1 older model") : qsTr("%1 older models").arg(mr.modelData.count || 0)
                color: Ui.muted
                font.pixelSize: Ui.fontBody
            }
            Text {
                visible: !mr.older
                opacity: mr.modelData.chatOnly ? 0.55 : 1
                Layout.fillWidth: !account.visible
                textFormat: Text.StyledText
                text: mr.older ? "" : ml.mark(mr.modelData.name)
                color: Ui.strong
                font.pixelSize: Ui.fontBody
                font.weight: mr.chosen ? Font.DemiBold : Font.Normal
                elide: Text.ElideRight
            }
            Text { // (the flat list has no headers)
                id: account
                visible: ml.searching && !!mr.modelData.account
                Layout.fillWidth: true
                Layout.minimumWidth: 40
                textFormat: Text.StyledText
                text: visible ? ml.mark(mr.modelData.account) : ""
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
                elide: Text.ElideRight
            }
            Chip {
                visible: mr.modelData.untested === true
                icon: mr.modelData.testing ? "loader" : "circle-alert"
                text: mr.modelData.testing ? qsTr("testing") : qsTr("untested")
                tint: Ui.warn
                tip: qsTr("Not tested yet: chats on it can't see images until it is (Settings → Models → Test)")
            }
            Chip { visible: mr.modelData.chatOnly === true; text: qsTr("chat only"); tint: Ui.warn; tip: qsTr("It can't use tools, so it can't run an agent") }
            Text {
                visible: text !== ""
                Layout.maximumWidth: mr.width / 2
                textFormat: Text.PlainText
                text: mr.modelData.note || mr.modelData.context || ""
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
                elide: Text.ElideRight
            }
        }
        HoverHandler { cursorShape: Qt.PointingHandCursor; onPointChanged: if (hovered) ml.hover(mr.index + mr.offset, point.scenePosition) }
        TapHandler { onTapped: ml.choose(mr.index + mr.offset) }
    }

    Item {
        Layout.fillWidth: true
        implicitHeight: 42
        Icon { x: 14; anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 15; color: Ui.muted }
        B.TextField {
            id: filter
            objectName: "modelSearch"
            anchors.left: parent.left
            anchors.leftMargin: 37
            anchors.right: count.left
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            height: 34
            topPadding: 0; bottomPadding: 0; leftPadding: 0; rightPadding: 0
            verticalAlignment: TextInput.AlignVCenter
            background: null
            color: Ui.strong
            font.pixelSize: Ui.fontBody
            placeholderText: qsTr("Search models or accounts")
            placeholderTextColor: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.75)
            selectionColor: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.35)
            selectedTextColor: Ui.strong
            selectByMouse: true
            Accessible.name: placeholderText
            Keys.onDownPressed: ml.move(1)
            Keys.onUpPressed: ml.move(-1)
            Keys.onLeftPressed: (e) => e.accepted = !!ml.arrow && ml.arrow(-1, e)
            Keys.onRightPressed: (e) => e.accepted = !!ml.arrow && ml.arrow(1, e)
            Keys.onPressed: (e) => {
                if (e.key !== Qt.Key_PageDown && e.key !== Qt.Key_PageUp) return
                ml.move(e.key === Qt.Key_PageDown ? 8 : -8)
                e.accepted = true
            }
            onAccepted: ml.choose(ml.at)
        }
        Text {
            id: count
            objectName: "modelCount"
            anchors.right: parent.right
            anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            text: ml.searching ? qsTr("%1 of %2").arg(ml.matches).arg(ml.models.length) : ml.models.length
            color: Ui.muted
            font.pixelSize: Ui.fontSmall
        }
    }
    Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
    Column { // the setting's own choices
        id: pinned
        visible: ml.pins.length > 0
        Layout.fillWidth: true
        Layout.margins: 5
        Repeater {
            id: pinRows
            model: ml.pins
            ModelRow { width: parent.width }
        }
    }
    Rectangle { visible: ml.pins.length > 0; Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
    ListView {
        id: list
        objectName: "modelList"
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.leftMargin: 5
        Layout.rightMargin: 5
        Layout.topMargin: 5
        Layout.bottomMargin: 5
        readonly property real beside: (pinned.visible ? pinned.implicitHeight + 11 : 0) + (keys.visible && ml.note === "" ? foot.implicitHeight + 1 : 0)
        readonly property real wanted: Math.min(ml.bodyMax - beside, nothing.visible ? 64 : contentHeight)
        property real rest: 0 // (the body's height with nothing searched)
        onWantedChanged: if (!ml.searching) rest = wanted + beside
        Layout.preferredHeight: Math.floor(ml.steady && ml.searching ? rest - beside : wanted)
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: ml.rows
        currentIndex: -1 // (at is the highlight)
        section.property: "group"
        section.labelPositioning: ViewSection.InlineLabels | ViewSection.CurrentLabelAtStart
        section.delegate: Rectangle { // the account, on top while its models scroll
            id: header
            // (no required section: in a dialog with a section of its own Qt never updates it on a reused header)
            readonly property var account: backend.providers.find(p => p.id === section) || { name: section, kind: "" }
            width: ListView.view ? ListView.view.width : 0
            height: section === "" ? 0 : ml.head
            visible: height > 0
            color: Ui.raised
            // (over its own place in the list, as that scrolls off)
            z: ListView.view && y > ListView.view.contentY - 0.5 ? 3 : 2
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 11
                spacing: 9
                Icon { name: Ui.providerIcon(header.account.kind); size: 13; color: Ui.muted }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: header.account.name
                    color: Ui.text
                    font.pixelSize: Ui.fontSmall
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                Text {
                    textFormat: Text.PlainText
                    text: header.account.kind === "claude-subscription" ? qsTr("subscription")
                          : ["anthropic", "openai", "google"].includes(header.account.kind) ? qsTr("API key") : ""
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                }
            }
        }
        delegate: ModelRow { width: ListView.view ? ListView.view.width : 0; offset: ml.pins.length }
        B.ScrollBar.vertical: B.ScrollBar { // (slim: clear of the rows' text)
            id: bar
            policy: list.contentHeight > list.height + 1 ? B.ScrollBar.AsNeeded : B.ScrollBar.AlwaysOff
            padding: 1
            contentItem: Rectangle { implicitWidth: 4; radius: 2; color: Ui.muted; opacity: bar.active || bar.hovered ? 0.7 : 0.35 }
        }
        Text {
            id: nothing
            visible: ml.rows.length === 0 && ml.pins.length === 0
            width: parent.width - 24
            anchors.centerIn: parent
            horizontalAlignment: Text.AlignHCenter
            textFormat: Text.PlainText
            text: ml.models.length === 0 ? qsTr("No models yet: add a provider in Settings → Models.") : qsTr("No model matches “%1”.").arg(ml.query.trim())
            color: Ui.muted
            font.pixelSize: Ui.fontSmall
            wrapMode: Text.Wrap
        }
    }
    ColumnLayout { id: middle; visible: children.length > 0; Layout.fillWidth: true; spacing: 0 }
    Rectangle { visible: foot.visible; Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
    Item { // what choosing does, or the keys while searching
        id: foot
        visible: ml.searching || ml.note !== ""
        Layout.fillWidth: true
        implicitHeight: Math.max(noteText.text !== "" ? noteText.implicitHeight : 0, keys.implicitHeight) + 16
        Text {
            id: noteText
            visible: !keys.visible
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: 14
            anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            text: ml.note
            color: Ui.muted
            font.pixelSize: Ui.fontSmall
            wrapMode: Text.Wrap
        }
        Row {
            id: keys
            visible: ml.searching
            x: 14
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            component Say: Text { anchors.verticalCenter: parent.verticalCenter; textFormat: Text.PlainText; color: Ui.muted; font.pixelSize: Ui.fontSmall; rightPadding: 8 }
            KeyCap { text: ""; icon: "arrow-up"; tint: Ui.muted; pixelSize: Ui.fontSmall - 1 }
            KeyCap { text: ""; icon: "arrow-down"; tint: Ui.muted; pixelSize: Ui.fontSmall - 1 }
            Say { text: qsTr("Move") }
            KeyCap { text: ""; icon: "corner-down-left"; tint: Ui.muted; pixelSize: Ui.fontSmall - 1 }
            Say { text: qsTr("Choose") }
            KeyCap { text: "Esc"; tint: Ui.muted; pixelSize: Ui.fontSmall - 1 }
            Say { text: qsTr("Close") }
        }
    }
}
