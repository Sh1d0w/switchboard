import QtQuick
import QtQuick.Controls
import Switchboard

// The open chat's model, and its reasoning effort in effect (MODEL-006), in the composer: the
// one place the model shows and changes (Ctrl+K opens the same picker). A consult agent keeps
// the model it was asked of: no switching (the server refuses it).
//   ModelChip { onClicked: picker.open() }
Rectangle {
    id: modelChip
    objectName: "modelChip"
    signal clicked()
    readonly property var t: backend.thread
    readonly property bool locked: (t.consult || "") !== ""
    readonly property var effortLevels: (((backend.models, backend.modelInfo(t.model_id || "")).caps || {}).efforts) || []
    readonly property string effortOwn: t.effort && effortLevels.indexOf(t.effort) >= 0 ? t.effort : ""
    readonly property string effortProject: {
        const d = backend.project.default_effort || ""
        return d !== "" && effortLevels.indexOf(d) >= 0 ? d : ""
    }
    readonly property string effortShown: effortOwn || effortProject
    readonly property string effortText: effortShown ? Ui.effortName(effortShown) : qsTr("Default")
    readonly property bool hasEffort: effortLevels.length > 0 && !locked
    implicitWidth: mrow.implicitWidth + 20
    implicitHeight: 28
    radius: 14
    color: mHover.hovered && !locked ? Ui.selection : "transparent"
    border.color: mHover.hovered && !locked ? Ui.line : "transparent"
    Behavior on color { ColorAnimation { duration: Ui.fast } }
    Row {
        id: mrow
        anchors.centerIn: parent
        spacing: 7
        Rectangle { width: 6; height: 6; radius: 3; color: Ui.ok; anchors.verticalCenter: parent.verticalCenter }
        Text {
            id: modelText
            objectName: "modelChipText"
            width: Math.min(implicitWidth, 200)
            elide: Text.ElideRight
            textFormat: Text.PlainText
            anchors.verticalCenter: parent.verticalCenter
            text: (backend.models, backend.providers, backend.modelLabel(modelChip.t.model_id || backend.project.default_model || ""))
                  || qsTr("Default model")
            color: Ui.strong
            font.pixelSize: Ui.fontSmall + 1
        }
        Row { // the effort in effect
            visible: modelChip.hasEffort
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            EffortMeter { anchors.verticalCenter: parent.verticalCenter; level: modelChip.effortShown; tint: modelChip.effortOwn ? Ui.accent : Ui.muted }
            Text {
                objectName: "modelEffortText"
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: modelChip.effortText
                color: Ui.muted
                font.pixelSize: Ui.fontSmall + 1
            }
        }
        Icon { visible: !modelChip.locked; anchors.verticalCenter: parent.verticalCenter; name: "chevron-down"; size: 14; color: mHover.hovered ? Ui.strong : Ui.muted }
    }
    HoverHandler { id: mHover; cursorShape: modelChip.locked ? Qt.ArrowCursor : Qt.PointingHandCursor }
    TapHandler { enabled: !modelChip.locked; onTapped: modelChip.clicked() }
    ToolTip.visible: mHover.hovered
    ToolTip.text: modelChip.locked ? qsTr("The model this consult agent was asked of")
                     : modelChip.effortLevels.length === 0 ? qsTr("Switch model (Ctrl+K)")
                     : qsTr("Switch model or effort (Ctrl+K)")
    ToolTip.delay: 500
    Accessible.role: locked ? Accessible.StaticText : Accessible.Button
    Accessible.name: !hasEffort ? qsTr("Model: %1").arg(modelText.text)
                                : qsTr("Model: %1, reasoning effort: %2").arg(modelText.text).arg(effortText)
    Accessible.description: locked ? "" : effortLevels.length === 0 ? qsTr("Switch model (Ctrl+K)") : qsTr("Switch model or effort (Ctrl+K)")
    Accessible.onPressAction: if (!locked) clicked()
}
