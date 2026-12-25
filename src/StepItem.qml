import QtQuick
import QtQuick.Layouts

// One step of a guided setup: a numbered dot (a check when done), a title, and content
// that is shown only while the step is current. A rail connects it to the next step.
Item {
    id: step
    property int number: 1
    property string title: ""
    property string summary: ""   // one line shown when the step is done
    property int state_: 0        // 0 upcoming, 1 current, 2 done
    property bool last: false
    default property alias content: body.data
    implicitHeight: col.implicitHeight + (last ? 0 : 14)

    Rectangle { // rail to the next step
        visible: !step.last
        x: 13; y: 30
        width: 2
        height: step.height - 30
        color: step.state_ === 2 ? Qt.rgba(Ui.ok.r, Ui.ok.g, Ui.ok.b, 0.5) : Ui.line
        Behavior on color { ColorAnimation { duration: Ui.slow } }
    }
    Rectangle { // dot
        width: 28; height: 28; radius: 14
        color: step.state_ === 2 ? Ui.ok : step.state_ === 1 ? Ui.accent : "transparent"
        border.color: step.state_ === 0 ? Ui.line : "transparent"
        border.width: 2
        Behavior on color { ColorAnimation { duration: Ui.normal } }
        Text {
            textFormat: Text.PlainText
            anchors.centerIn: parent
            visible: step.state_ !== 2
            text: step.number
            color: step.state_ === 0 ? Ui.secondary : Ui.accentText
            font.pixelSize: 13
            font.bold: true
        }
        Icon { anchors.centerIn: parent; visible: step.state_ === 2; name: "check"; size: 16; color: Ui.accentText }
        scale: step.state_ === 1 ? 1 : 0.92
        Behavior on scale { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutBack } }
    }
    ColumnLayout {
        id: col
        x: 44
        width: step.width - 44
        spacing: 8
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.topMargin: 4
            text: step.title
            color: step.state_ === 0 ? Ui.secondary : Ui.strong
            font.pixelSize: Ui.fontBody + 1
            font.weight: Font.DemiBold
        }
        Text {
            textFormat: Text.PlainText
            visible: step.state_ === 2 && step.summary !== ""
            Layout.fillWidth: true
            text: step.summary
            color: Ui.secondary
            font.pixelSize: Ui.fontSmall + 1
            wrapMode: Text.Wrap
        }
        ColumnLayout {
            id: body
            visible: step.state_ === 1
            Layout.fillWidth: true
            spacing: 10
            opacity: visible ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Ui.slow } }
        }
    }
}
