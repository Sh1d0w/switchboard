import QtQuick
import QtQuick.Controls
import Switchboard

// The chat's model and effort (MODEL-006), the one place they show; a consult agent can't switch.
// Operator's box shows Operator's own (source: its model_id and effort; project: no defaults).
//   ModelChip { onClicked: picker.open() }
Rectangle {
    id: modelChip
    objectName: "modelChip"
    signal clicked()
    property bool open: false // its picker shows
    property string noModel: qsTr("Default model")
    property var source: backend.thread
    property var project: backend.project
    readonly property var t: source
    readonly property bool locked: (t.consult || "") !== ""
    readonly property var effortLevels: (((backend.models, backend.modelInfo(t.model_id || "")).caps || {}).efforts) || []
    readonly property string effortOwn: t.effort && effortLevels.indexOf(t.effort) >= 0 ? t.effort : ""
    readonly property string effortProject: {
        const d = modelChip.project.default_effort || ""
        return d !== "" && effortLevels.indexOf(d) >= 0 ? d : ""
    }
    readonly property string effortShown: effortOwn || effortProject
    readonly property string effortText: effortShown ? Ui.effortName(effortShown) : qsTr("Default")
    readonly property bool hasEffort: effortLevels.length > 0 && !locked
    // squeezed, the account gives way, never the model's name
    readonly property real leastWidth: besides + Math.min(240, Math.ceil(modelText.nameWidth))
    readonly property real besides: 20 + 6 + mrow.spacing + (effortRow.visible ? effortRow.implicitWidth + mrow.spacing : 0) + (locked ? 0 : 14 + mrow.spacing)
    implicitWidth: besides + modelText.implicitWidth
    implicitHeight: 28
    radius: height / 2
    color: (mHover.hovered || open) && !locked ? Ui.selection : "transparent"
    border.color: open ? Ui.accent : mHover.hovered && !locked ? Ui.line : "transparent"
    Behavior on color { ColorAnimation { duration: Ui.fast } }
    Row {
        id: mrow
        x: 10
        anchors.verticalCenter: parent.verticalCenter
        spacing: 7
        Rectangle { width: 6; height: 6; radius: height / 2; color: Ui.ok; anchors.verticalCenter: parent.verticalCenter }
        ModelText {
            id: modelText
            nameObject: "modelChipText"
            anchors.verticalCenter: parent.verticalCenter
            width: fit(Math.max(0, Math.min(implicitWidth, modelChip.width - modelChip.besides)))
            pixelSize: Ui.fontBody
            readonly property string modelId: modelChip.t.model_id || modelChip.project.default_model || ""
            readonly property var parts: (backend.models, backend.providers, backend.modelParts(modelId))
            name: modelId === "" ? modelChip.noModel : parts.name
            readonly property var provider: backend.providers.find(p => p.id === backend.modelInfo(modelId).provider_id)
            account: provider && provider.kind === "chatgpt-plan" ? qsTr("Using ChatGPT plan") : parts.shared ? parts.account : ""
        }
        Row { // the effort in effect
            id: effortRow
            visible: modelChip.hasEffort
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            EffortMeter { anchors.verticalCenter: parent.verticalCenter; level: modelChip.effortShown; tint: modelChip.effortOwn ? Ui.accentInk : Ui.muted }
            Text {
                objectName: "modelEffortText"
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: modelChip.effortText
                color: Ui.muted
                font.pixelSize: Ui.fontBody
            }
        }
        Icon { visible: !modelChip.locked; anchors.verticalCenter: parent.verticalCenter; name: "chevron-down"; size: 14; color: mHover.hovered || modelChip.open ? Ui.strong : Ui.muted; rotation: modelChip.open ? 180 : 0; Behavior on rotation { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } } }
    }
    HoverHandler { id: mHover; cursorShape: modelChip.locked ? Qt.ArrowCursor : Qt.PointingHandCursor }
    TapHandler { enabled: !modelChip.locked; onTapped: modelChip.clicked() }
    Tip.shown: mHover.hovered && !open
    Tip.text: modelText.cut ? modelText.full : ""
    Accessible.role: locked ? Accessible.StaticText : Accessible.Button
    Accessible.name: !hasEffort ? qsTr("Model: %1").arg(modelText.full)
                                : qsTr("Model: %1, reasoning effort: %2").arg(modelText.full).arg(effortText)
    Accessible.description: locked ? "" : effortLevels.length === 0 ? qsTr("Switch model") : qsTr("Switch model or effort")
    Accessible.onPressAction: if (!locked) clicked()
}
