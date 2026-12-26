import QtQuick
import QtQuick.Controls
import Switchboard

// A small help icon that explains more on hover, 200 characters at most: the line it sits beside
// stays short. Tab reaches it (its note then shows), Enter opens its page of the docs, and
// screen readers read it.
//   InfoTip { text: qsTr("…"); doc: "concepts/placement.md" }
Item {
    id: tip
    property string text: ""
    property string doc: "" // its page, under docs/site ("Learn more")
    property int size: 14
    implicitWidth: size + 4
    implicitHeight: size + 4
    activeFocusOnTab: text !== ""
    Accessible.role: Accessible.StaticText
    Accessible.name: qsTr("More about this")
    Accessible.description: text
    function learn() { if (doc !== "") backend.openLink(Ui.docs + doc) }
    Keys.onReturnPressed: learn()
    Keys.onEnterPressed: learn()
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
    Tip.note: true
    Tip.shown: hover.hovered || tip.activeFocus && Ui.showsFocus
    Tip.text: tip.text
    Tip.link: tip.doc !== "" ? Ui.docs + tip.doc : ""
}
