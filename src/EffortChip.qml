import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The open chat's reasoning effort, next to its model in the chat header (MODEL-006), in the
// model chip's style: the level in effect, and a click opens the levels its model takes.
// Nothing for a model without levels. The model picker sets it too, with the model (← and →).
Rectangle {
    id: chip
    objectName: "effortChip"
    readonly property var t: backend.thread
    readonly property var levels: (((backend.models, backend.modelInfo(t.model_id || "")).caps || {}).efforts) || []
    // the chat's own level (one its model takes: the server ignores any other), else ""
    readonly property string own: t.effort && levels.indexOf(t.effort) >= 0 ? t.effort : ""
    // the project's default, when this model takes it
    readonly property string projectLevel: {
        const d = backend.project.default_effort || ""
        return d !== "" && levels.indexOf(d) >= 0 ? d : ""
    }
    readonly property string shown: own || projectLevel // ("": the model's own default)
    readonly property string text: shown ? Ui.effortName(shown) : qsTr("Default")
    readonly property string tip: menu.visible ? "" : (own ? qsTr("Reasoning effort: %1 (this chat's). Click to change it.").arg(Ui.effortName(own))
                             : projectLevel ? qsTr("Reasoning effort: %1 (the project's default). Click to change it.").arg(Ui.effortName(projectLevel))
                             : qsTr("Reasoning effort: the model's default. Click to change it."))
    // the menu's rows: Default, then the levels
    readonly property var keys: [""].concat(levels)
    property int current: 0 // the row the keyboard is on
    readonly property bool busy: backend.settingModel // a change on its way: one at a time (the menu waits for it)

    visible: levels.length > 0
    implicitWidth: erow.implicitWidth + 22
    implicitHeight: 32
    radius: 16
    color: eHover.hovered || menu.visible ? Ui.selection : Ui.surface
    border.color: menu.visible ? Ui.accent : Ui.line
    Behavior on color { ColorAnimation { duration: Ui.fast } }
    Row {
        id: erow
        anchors.centerIn: parent
        spacing: 6
        EffortMeter { anchors.verticalCenter: parent.verticalCenter; level: chip.shown; tint: chip.own ? Ui.accent : Ui.muted }
        Text {
            objectName: "effortChipText"
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            text: chip.text
            color: chip.shown ? Ui.strong : Ui.muted
            font.pixelSize: Ui.fontSmall + 1
        }
        Icon { anchors.verticalCenter: parent.verticalCenter; name: "chevron-down"; size: 14; color: eHover.hovered ? Ui.strong : Ui.muted }
    }
    HoverHandler { id: eHover; cursorShape: Qt.PointingHandCursor }
    TapHandler { onTapped: menu.visible ? menu.close() : chip.open() }
    ToolTip.visible: eHover.hovered && chip.tip !== ""
    ToolTip.text: chip.tip
    ToolTip.delay: 500
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Reasoning effort: %1").arg(text)
    Accessible.onPressAction: menu.visible ? menu.close() : chip.open()

    function open() {
        if (busy) return
        current = Math.max(0, keys.indexOf(own))
        menu.open()
    }
    // against the stored level, not own: one the model no longer takes can still be cleared
    function choose(level) {
        menu.close()
        if (busy || level === undefined || level === (t.effort || "")) return
        backend.setEffort(level)
    }
    onLevelsChanged: {
        if (levels.length === 0) menu.close()
        current = Math.min(current, levels.length) // (keys: Default and the levels)
    }
    Connections { target: backend; function onThreadSelected() { menu.close() } }

    Popup {
        id: menu
        objectName: "effortMenu"
        y: chip.height + 6
        x: chip.width - width
        width: 260
        padding: 6
        focus: true // (Esc and the arrows reach it at once)
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        enter: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast }
            NumberAnimation { property: "scale"; from: 0.95; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }
        }
        exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
        background: Rectangle { radius: Math.max(Ui.radius, 8); color: Ui.raised; border.color: Ui.line }
        contentItem: Column {
            focus: true
            spacing: 2
            Keys.onUpPressed: chip.current = Math.max(0, chip.current - 1)
            Keys.onDownPressed: chip.current = Math.min(chip.keys.length - 1, chip.current + 1)
            Keys.onReturnPressed: chip.choose(chip.keys[chip.current])
            Keys.onEnterPressed: chip.choose(chip.keys[chip.current])
            RowLayout {
                x: 10
                width: parent.width - 20
                height: 30
                spacing: 6
                Icon { name: "gauge"; size: 13; color: Ui.accent }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: qsTr("Reasoning effort")
                    color: Ui.strong
                    font.pixelSize: Ui.fontSmall + 1
                    font.weight: Font.DemiBold
                }
                Text {
                    Layout.maximumWidth: 120
                    textFormat: Text.PlainText
                    text: (backend.models, backend.providers, backend.modelLabel(chip.t.model_id || "")).split(" · ").pop()
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                    elide: Text.ElideRight
                }
            }
            Repeater {
                model: chip.keys
                Rectangle {
                    id: row
                    required property string modelData
                    required property int index
                    objectName: "effortOption"
                    readonly property bool chosen: modelData === chip.own
                    readonly property string label: modelData ? Ui.effortName(modelData) : qsTr("Default")
                    width: menu.availableWidth
                    height: 34
                    radius: Math.max(Ui.smallRadius, 5)
                    // (one row lit: hovering a row makes it the current one, and after Up/Down the
                    //  keys' row alone is lit, not also the one the pointer rests on)
                    color: chip.current === index ? Ui.selection : "transparent"
                    Behavior on color { ColorAnimation { duration: Ui.fast } }
                    Accessible.role: Accessible.MenuItem
                    Accessible.name: label
                    Accessible.checkable: true
                    Accessible.checked: chosen
                    Accessible.onPressAction: chip.choose(modelData)
                    HoverHandler { id: rh; cursorShape: Qt.PointingHandCursor; onHoveredChanged: if (hovered) chip.current = row.index }
                    TapHandler { onTapped: chip.choose(row.modelData) }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 10
                        EffortMeter { // (Default: the level it gives, dimmed)
                            level: row.modelData || chip.projectLevel
                            tint: row.modelData ? Ui.accent : Ui.muted
                        }
                        Text {
                            textFormat: Text.PlainText
                            text: row.label
                            color: Ui.strong
                            font.pixelSize: Ui.fontBody
                        }
                        Text { // what Default means here
                            Layout.fillWidth: true
                            visible: row.modelData === ""
                            textFormat: Text.PlainText
                            text: Ui.effortDefaultHint(chip.projectLevel)
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall
                            elide: Text.ElideRight
                        }
                        Item { Layout.fillWidth: row.modelData !== "" }
                        Icon { visible: row.chosen; name: "check"; size: 14; color: Ui.accent }
                    }
                }
            }
            Text {
                x: 10
                width: parent.width - 20
                topPadding: 6
                bottomPadding: 4
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: qsTr("Changing it re-reads the conversation once.")
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
            }
        }
    }
}
