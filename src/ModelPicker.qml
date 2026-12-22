import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Switch the chat's model: filter, arrow keys, Enter. Grouped by provider, with
// what each model can do. Under the list, the reasoning effort for the model chosen by
// keyboard (the chat's own on opening; hovering doesn't move it): ← and → choose a level
// while the filter is empty (Alt+← / Alt+→ always), Default is the project's or the model's
// own; Enter applies the model and its level together, a click on a level applies it.
Popup {
    id: picker
    anchors.centerIn: Overlay.overlay
    width: 460
    height: Math.min(600, list.contentHeight + 150 + (effortBox.visible ? effortBox.implicitHeight + 10 : 0))
    modal: true
    focus: true // (Esc reaches it at once, even once the filter has lost it)
    padding: 0
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45); Behavior on opacity { NumberAnimation { duration: Ui.normal } } }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast }
        NumberAnimation { property: "scale"; from: 0.96; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
    background: Rectangle { color: Ui.raised; radius: Math.max(Ui.radius, 8); border.color: Ui.line }

    readonly property string current: backend.thread.model_id || ""
    readonly property var rows: backend.models
        .filter(m => (m.provider_id + " " + m.name + " " + backend.modelLabel(m.id)).toLowerCase().includes(filter.text.toLowerCase()))
        .map(m => Object.assign({ group: (backend.providers, backend.modelLabel(m.id).split(" · ")[0]) }, m))

    onOpened: {
        backend.reloadModels()
        filter.text = ""
        filter.forceActiveFocus()
        list.currentIndex = Math.max(0, rows.findIndex(r => r.id === current))
        targetId = highlightedId
        effort = effortFor(target)
    }

    readonly property var highlighted: rows[list.currentIndex] || null
    readonly property string highlightedId: highlighted ? highlighted.id : ""
    // ---- reasoning effort, for the model chosen by keyboard (not the one under the mouse:
    // the row below the list must stay put while the mouse travels to it) ----
    property string targetId: ""
    function follow() { targetId = highlightedId } // (the keys moved the choice)
    Connections { // the list changed while it's open: the choice stays on its model, not its row
        target: backend
        enabled: picker.opened
        function onModelsChanged() {
            const id = picker.targetId
            Qt.callLater(() => { // (not there, or the list only now arrived: the chat's own model)
                const at = [id, picker.current].map(x => picker.rows.findIndex(r => r.id === x)).find(i => i >= 0)
                list.currentIndex = at === undefined ? 0 : at
                picker.follow()
            })
        }
    }
    readonly property var target: (backend.models, backend.models.find(m => m.id === targetId) || null)
    readonly property var efforts: (target && target.caps && target.caps.efforts) || []
    // the row's room is kept whenever some model has levels, so nothing moves as the choice does
    readonly property bool anyEfforts: backend.models.some(m => ((m.caps && m.caps.efforts) || []).length > 0)
    property string effort: "" // the level chosen for it ("": the default)
    // the project's default, when the model chosen takes it (what Default gives it)
    readonly property string projectLevel: {
        const d = backend.project.default_effort || ""
        return d !== "" && efforts.indexOf(d) >= 0 ? d : ""
    }
    // what a model starts at: the chat's level when it has it (as the server keeps it on a switch)
    function effortFor(r) {
        const cur = backend.thread.effort || ""
        const ef = (r && r.caps && r.caps.efforts) || []
        return cur !== "" && ef.indexOf(cur) >= 0 ? cur : ""
    }
    onTargetIdChanged: effort = effortFor(target)
    function stepEffort(d) {
        const keys = [""].concat(efforts)
        effort = keys[Math.max(0, Math.min(keys.length - 1, keys.indexOf(effort) + d))]
    }

    contentItem: ColumnLayout {
        spacing: 0
        Field {
            id: filter
            Layout.fillWidth: true
            Layout.margins: 14
            placeholderText: qsTr("Switch model for this chat")
            Keys.onDownPressed: { list.incrementCurrentIndex(); picker.follow() }
            Keys.onUpPressed: { list.decrementCurrentIndex(); picker.follow() }
            onTextChanged: Qt.callLater(picker.follow) // (the list is filtered: its first row, or the same one)
            // ← and → choose the effort while the filter is empty, Alt+← and Alt+→ always (else
            // they move in the filter)
            function effortKey(e) {
                return picker.efforts.length > 0 && !(e.modifiers & (Qt.ShiftModifier | Qt.ControlModifier))
                       && (text === "" || (e.modifiers & Qt.AltModifier))
            }
            Keys.onLeftPressed: (e) => { if (effortKey(e)) picker.stepEffort(-1); else e.accepted = false }
            Keys.onRightPressed: (e) => { if (effortKey(e)) picker.stepEffort(1); else e.accepted = false }
            onAccepted: picker.choose(list.currentIndex)
        }
        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: picker.rows
            highlightMoveDuration: Ui.fast
            highlight: Rectangle { color: Ui.selection; radius: Ui.smallRadius }
            section.property: "group"
            section.delegate: Text {
                textFormat: Text.PlainText
                required property string section
                text: section.toUpperCase()
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
                font.letterSpacing: 1.1
                leftPadding: 18; topPadding: 10; bottomPadding: 4
            }
            delegate: Item {
                required property var modelData
                required property int index
                width: list.width
                height: 40
                readonly property bool usable: modelData.caps.tools !== false
                opacity: usable ? 1 : 0.45
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 18
                    anchors.rightMargin: 18
                    spacing: 6
                    Item { Layout.preferredWidth: 16; Layout.preferredHeight: 16; Icon { anchors.centerIn: parent; visible: modelData.id === picker.current; name: "check"; size: 16; color: Ui.accent } }
                    Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: modelData.name; color: Ui.strong; font.pixelSize: Ui.fontBody; elide: Text.ElideRight }
                    Chip {
                        visible: modelData.untested === true
                        icon: modelData.testing ? "loader" : "circle-alert"
                        text: modelData.testing ? qsTr("testing") : qsTr("untested")
                        tint: Ui.warn
                        tip: qsTr("Not tested yet: chats on it can't see images until it is (Settings → Models → Test)")
                    }
                    Chip { visible: modelData.caps.tools === true; text: qsTr("tools") }
                    Chip { visible: modelData.caps.tools === false; text: qsTr("chat only"); tint: Ui.warn }
                    Chip { visible: modelData.caps.vision === true; text: qsTr("vision") }
                    Chip { visible: modelData.caps.reasoning === true; text: qsTr("reasoning") }
                    Chip { visible: (modelData.caps.context || 0) > 0; text: modelData.caps.context >= 1000000 ? (modelData.caps.context / 1048576).toFixed(0) + "M" : Math.round(modelData.caps.context / 1024) + "k" }
                }
                HoverHandler { cursorShape: Qt.PointingHandCursor; onHoveredChanged: if (hovered) list.currentIndex = index }
                TapHandler { onTapped: picker.choose(index) }
            }
        }
        ColumnLayout { // the chosen model's reasoning effort
            id: effortBox
            objectName: "effortBox"
            visible: picker.anyEfforts
            Layout.fillWidth: true
            Layout.leftMargin: 14
            Layout.rightMargin: 14
            Layout.topMargin: 10
            spacing: 6
            Rectangle { Layout.fillWidth: true; Layout.bottomMargin: 4; implicitHeight: 1; color: Ui.line }
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Icon { name: "gauge"; size: 13; color: Ui.accent }
                Text { textFormat: Text.PlainText; text: qsTr("Reasoning effort"); color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; font.weight: Font.DemiBold }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: picker.target ? qsTr("for %1").arg(picker.target.name) : ""
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                    elide: Text.ElideRight
                }
                KeyCap { visible: picker.efforts.length > 0; icon: "arrow-left"; text: ""; tint: Ui.muted; pixelSize: Ui.fontSmall - 1 }
                KeyCap { visible: picker.efforts.length > 0; icon: "arrow-right"; text: ""; tint: Ui.muted; pixelSize: Ui.fontSmall - 1 }
            }
            Segmented {
                objectName: "effortRow"
                visible: picker.efforts.length > 0
                Layout.fillWidth: true
                small: true
                meters: true
                meterDefault: picker.projectLevel
                options: [{ key: "", label: qsTr("Default") }].concat(picker.efforts.map(l => ({ key: l, label: Ui.effortName(l) })))
                current: picker.effort
                repick: true
                onPicked: (k) => { picker.effort = k; picker.chooseModel(picker.target) }
            }
            Text { // (in its room: nothing below moves)
                visible: picker.efforts.length === 0
                Layout.fillWidth: true
                Layout.preferredHeight: 24
                verticalAlignment: Text.AlignVCenter
                textFormat: Text.PlainText
                text: qsTr("This model has no effort levels to choose from.")
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
            }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: qsTr("Default: %1. Changing it re-reads the conversation once.").arg(Ui.effortDefaultHint(picker.projectLevel))
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
                wrapMode: Text.Wrap
            }
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.margins: 14
            text: qsTr("Switching writes a handoff summary and starts a new session on the new model. Files and branch stay as they are.")
            color: Ui.muted
            font.pixelSize: Ui.fontSmall
            wrapMode: Text.Wrap
        }
    }

    function choose(i) { chooseModel(rows[i] || null) }
    // The level goes only with the model it was chosen for (another, clicked or under the
    // mouse, switches with what the switch gives).
    function chooseModel(r) {
        if (!r) return
        const levels = (r.caps && r.caps.efforts) || []
        const chosen = r.id === targetId && levels.length > 0 ? effort : effortFor(r)
        if (r.id !== current) {
            // the level chosen, when it isn't what the switch gives anyway (the chat's own when the
            // new model has it, else the default): "" too, else the chat's own would carry over
            if (chosen !== effortFor(r)) backend.setModel(r.id, chosen)
            else backend.setModel(r.id)
        } else if (levels.length > 0 && chosen !== (backend.thread.effort || "")) {
            backend.setEffort(chosen)
        }
        close()
    }
}
