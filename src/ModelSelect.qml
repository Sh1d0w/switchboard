import QtQuick
import QtQuick.Controls.Basic as B
import Switchboard

// A setting whose value is a model, styled like Select: the closed field names the model, then
// its account when more than one has it (ModelText); a click opens ModelList under it.
//   ModelSelect { models: backend.models; choices: [{ id: "", name: qsTr("None") }]; value: id; onPicked: (id) => … }
B.AbstractButton {
    id: c
    property var models: []
    property var choices: []       // the setting's own, above the models: [{ id, name, note }]
    property string value: ""
    property string phrase: "%1"   // around a model's name: qsTr("Switch to %1")
    signal picked(string id)       // (the value again too: what shows may only stand in for none)
    readonly property var choice: choices.find(x => x.id === value) || null
    readonly property var parts: (backend.models, backend.providers, backend.modelsLoaded, backend.modelParts(value))
    readonly property string displayText: label.full
    readonly property alias popup: pop

    implicitWidth: 240
    implicitHeight: 34
    leftPadding: 11
    rightPadding: 32
    opacity: enabled ? 1 : 0.5
    hoverEnabled: true
    activeFocusOnTab: true
    Accessible.role: Accessible.ComboBox
    Accessible.name: displayText
    onClicked: pop.visible ? pop.close() : pop.open()
    Keys.onReturnPressed: pop.open()
    Keys.onEnterPressed: pop.open()
    Keys.onDownPressed: pop.open()
    Tip.shown: (hovered || activeFocus && Ui.showsFocus) && label.cut && !pop.visible
    Tip.text: displayText
    contentItem: Item {
        Icon { id: warn; visible: label.gone; anchors.verticalCenter: parent.verticalCenter; name: "triangle-alert"; size: 14; color: Ui.warn }
        ModelText {
            id: label
            x: warn.visible ? 21 : 0
            width: parent.width - x
            anchors.verticalCenter: parent.verticalCenter
            gone: !c.choice && c.value !== "" && c.parts.gone
            name: c.choice ? c.choice.name : c.value === "" ? qsTr("No model yet") : c.phrase.arg(c.parts.name)
            account: c.choice ? c.choice.note || "" : c.parts.shared ? c.parts.account : ""
        }
    }
    background: Rectangle {
        radius: Math.max(Ui.smallRadius, 3)
        color: c.hovered && !pop.visible ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.55)
        border.width: 1
        border.color: pop.visible || c.visualFocus ? Ui.accent : Ui.line
        Behavior on color { ColorAnimation { duration: Ui.fast } }
        HoverHandler { cursorShape: Qt.PointingHandCursor }
        Icon {
            anchors.right: parent.right
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            name: "chevron-down"
            size: 16
            color: c.hovered || pop.visible ? Ui.strong : Ui.muted
            rotation: pop.visible ? 180 : 0
            Behavior on rotation { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        }
    }
    B.Popup {
        id: pop
        // the side with room for a useful list: under the field, else the larger one
        property bool above: false
        property real room: 300
        function place() {
            const top = c.mapToItem(null, 0, 0).y, win = c.Window.window ? c.Window.window.height : 700
            const under = win - top - c.height - 16, over = top - 16
            above = under < 300 && over > under
            room = above ? over : under
        }
        width: Math.min(460, Math.max(c.width, 340))
        x: c.width < width ? c.width - width : 0
        y: above ? -height - 4 : c.height + 4
        margins: 8
        padding: 0
        focus: true
        closePolicy: B.Popup.CloseOnEscape | B.Popup.CloseOnPressOutsideParent
        onAboutToShow: {
            place()
            ml.active = true
            ml.reset()
        }
        onClosed: { ml.active = false; c.forceActiveFocus() }
        contentItem: ModelList {
            id: ml
            active: false
            models: c.models
            choices: c.choices
            value: c.value
            steady: pop.above
            bodyMax: Math.max(140, Math.min(360, pop.room - 54))
            onPicked: (id) => { pop.close(); c.picked(id) }
        }
        background: Rectangle { radius: Math.max(Ui.radius, 6); color: Ui.raised; border.color: Ui.line }
        enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast } }
    }
}
