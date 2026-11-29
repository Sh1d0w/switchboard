import QtQuick
import QtQuick.Controls

// A small info icon that explains more on hover: where the longer story goes, so the line
// it sits beside stays short.
//   InfoTip { text: qsTr("…") }
Item {
    id: tip
    property string text: ""
    property int size: 14
    implicitWidth: size + 4
    implicitHeight: size + 4
    Icon {
        anchors.centerIn: parent
        name: "circle-help"
        size: tip.size
        color: hover.hovered ? Ui.text : Ui.muted
        opacity: hover.hovered ? 1 : 0.8
    }
    HoverHandler { id: hover }
    ToolTip {
        id: tt
        visible: hover.hovered && tip.text !== ""
        delay: 250
        text: tip.text
        width: Math.min(implicitWidth, 360)
        contentItem: Text { text: tt.text; textFormat: Text.PlainText; font: tt.font; wrapMode: Text.Wrap; color: Ui.strong }
    }
}
