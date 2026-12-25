import QtQuick
import QtQuick.Controls

// A small info icon that explains more on hover: where the longer story goes, so the line
// it sits beside stays short. Tab reaches it (its text then shows), and screen readers read it.
//   InfoTip { text: qsTr("…") }
Item {
    id: tip
    property string text: ""
    property int size: 14
    implicitWidth: size + 4
    implicitHeight: size + 4
    activeFocusOnTab: text !== ""
    Accessible.role: Accessible.StaticText
    Accessible.name: qsTr("More about this")
    Accessible.description: text
    Icon {
        anchors.centerIn: parent
        name: "circle-help"
        size: tip.size
        color: hover.hovered || tip.activeFocus ? Ui.text : Ui.muted
        opacity: hover.hovered || tip.activeFocus ? 1 : 0.8
    }
    HoverHandler { id: hover }
    Rectangle { // (its focus ring)
        anchors.fill: parent
        radius: width / 2
        color: "transparent"; border.width: 2; border.color: Ui.accent
        visible: tip.activeFocus && Ui.showsFocus
    }
    ToolTip {
        id: tt
        visible: (hover.hovered || tip.activeFocus && Ui.showsFocus) && tip.text !== ""
        delay: 250
        text: tip.text
        width: Math.min(implicitWidth, 360)
        contentItem: Text { text: tt.text; textFormat: Text.PlainText; font: tt.font; wrapMode: Text.Wrap; color: Ui.strong }
    }
}
