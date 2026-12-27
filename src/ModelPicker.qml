import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Switch the chat's model: ModelList above the composer's model chip (in the middle of the
// window without one in sight), and under the list the reasoning effort for the model chosen by
// keyboard (the chat's own on opening; hovering doesn't move it): ← and → choose a level
// while the search is empty (Alt+← / Alt+→ always), Default is the project's or the model's
// own; Enter applies the model and its level together, a click on a level applies it.
Popup {
    id: picker
    property Item chip: null // the composer's model chip
    // whose model it is: the open chat's, or (Operator's page) Operator's: then apply(id, effort)
    // sets it instead of the chat's calls
    property var source: backend.thread
    property string defaultEffort: backend.project.default_effort || ""
    property var models: backend.models
    property string note: qsTr("Switching writes a handoff summary and starts a new session. Files and branch stay as they are.")
    property string effortTip: qsTr("Default: %1. Changing it re-reads the conversation once.").arg(Ui.effortDefaultHint(projectLevel))
    property var apply: null
    readonly property bool anchored: chip !== null && chip.visible
    parent: anchored ? chip : Overlay.overlay
    readonly property real winHeight: Overlay.overlay ? Overlay.overlay.height : 700
    property real room: 600
    function place() { room = anchored ? chip.mapToItem(null, 0, 0).y - 20 : winHeight - 48 }
    onWinHeightChanged: if (visible) Qt.callLater(place)
    x: anchored ? 0 : Math.round(((parent ? parent.width : width) - width) / 2)
    y: anchored ? -height - 8 : Math.round(((parent ? parent.height : height) - height) / 2)
    margins: 8
    width: 420
    modal: true
    dim: !anchored
    focus: true // (Esc reaches it at once, even once the search has lost it)
    padding: 0
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45); Behavior on opacity { NumberAnimation { duration: Ui.normal } } }
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast } }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
    background: Glass {}

    readonly property string current: source.model_id || ""
    onAboutToShow: {
        backend.reloadModels()
        place()
        list.active = true
        list.reset()
        effort = effortFor(target)
    }

    onClosed: list.active = false

    readonly property string highlightedId: list.highlightedId
    property alias targetId: list.target // the model the effort row is for
    readonly property var target: (backend.models, backend.models.find(m => m.id === targetId) || null)
    readonly property var efforts: (target && target.caps && target.caps.efforts) || []
    // the row's room is kept whenever some model has levels, so nothing moves as the choice does
    readonly property bool anyEfforts: models.some(m => ((m.caps && m.caps.efforts) || []).length > 0)
    property string effort: "" // the level chosen for it ("": the default)
    // the project's default, when the model chosen takes it (what Default gives it)
    readonly property string projectLevel: {
        const d = defaultEffort
        return d !== "" && efforts.indexOf(d) >= 0 ? d : ""
    }
    // what a model starts at: the chat's level when it has it (as the server keeps it on a switch)
    function effortFor(r) {
        const cur = source.effort || ""
        const ef = (r && r.caps && r.caps.efforts) || []
        return cur !== "" && ef.indexOf(cur) >= 0 ? cur : ""
    }
    onTargetIdChanged: effort = effortFor(target)
    function stepEffort(d) {
        const keys = [""].concat(efforts)
        effort = keys[Math.max(0, Math.min(keys.length - 1, keys.indexOf(effort) + d))]
    }

    contentItem: ModelList {
        id: list
        active: false
        models: picker.models
        value: picker.current
        steady: picker.anchored
        bodyMax: Math.max(140, Math.min(360, picker.room - 106 - (effortBox.visible ? effortBox.implicitHeight + 23 : 0)))
        note: picker.note
        // ← and → choose the effort while the search is empty, Alt+← and Alt+→ always (else
        // they move in it)
        arrow: (dir, e) => {
            if (picker.efforts.length === 0 || (e.modifiers & (Qt.ShiftModifier | Qt.ControlModifier)) || (query !== "" && !(e.modifiers & Qt.AltModifier))) return false
            picker.stepEffort(dir)
            return true
        }
        onPicked: (id) => picker.chooseModel(backend.models.find(m => m.id === id))
        between: [
            Rectangle { visible: effortBox.visible; Layout.fillWidth: true; implicitHeight: 1; color: Ui.line },
            ColumnLayout { // the chosen model's reasoning effort
                id: effortBox
                objectName: "effortBox"
                visible: picker.anyEfforts
                Layout.fillWidth: true
                Layout.leftMargin: 14
                Layout.rightMargin: 14
                Layout.topMargin: 10
                Layout.bottomMargin: 12
                spacing: 8
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    Icon { name: "gauge"; size: 13; color: Ui.accentInk }
                    Text { textFormat: Text.PlainText; text: qsTr("Reasoning effort"); color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: picker.target ? qsTr("for %1").arg(backend.modelParts(picker.targetId).name) : ""
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                        elide: Text.ElideRight
                    }
                    InfoTip { text: picker.effortTip + " " + qsTr("← and → change it, with Alt while searching.") }
                }
                Segmented {
                    objectName: "effortRow"
                    visible: picker.efforts.length > 0
                    Layout.fillWidth: true
                    Layout.leftMargin: -5 // (six levels need the room)
                    Layout.rightMargin: -5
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
                    Layout.preferredHeight: 40
                    verticalAlignment: Text.AlignVCenter
                    textFormat: Text.PlainText
                    text: qsTr("This model has no effort levels to choose from.")
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                }
            }
        ]
    }

    // The level goes only with the model it was chosen for (another, clicked or under the
    // mouse, switches with what the switch gives).
    function chooseModel(r) {
        if (!r) return
        const levels = (r.caps && r.caps.efforts) || []
        const chosen = r.id === targetId && levels.length > 0 ? effort : effortFor(r)
        if (apply) {
            if (r.id !== current || chosen !== (source.effort || "")) apply(r.id, chosen)
        } else if (r.id !== current) {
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
