import QtQuick

// A small fact of a Work card: an icon and a few words (an artifact, who checked it).
Item {
    id: fact
    property string icon: ""
    property color tint: Ui.muted
    property string text: ""
    property real maxWidth: 400
    property bool clickable: false
    signal tapped()
    implicitWidth: line.width
    implicitHeight: 20
    Row {
        id: line
        height: parent.height
        spacing: 5
        Icon { anchors.verticalCenter: parent.verticalCenter; name: fact.icon; size: 13; color: Ui.ink(fact.tint) }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(Math.ceil(implicitWidth), fact.maxWidth - 18)
            textFormat: Text.PlainText
            text: fact.text
            color: hover.hovered && fact.clickable ? Ui.strong : Ui.muted
            font.pixelSize: Ui.fontSmall + 1
            elide: Text.ElideRight
        }
    }
    KeyPress { inset: false; enabled: fact.clickable; onPressed: fact.tapped() }
    HoverHandler { id: hover; enabled: fact.clickable; cursorShape: Qt.PointingHandCursor }
    TapHandler { enabled: fact.clickable; gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: fact.tapped() }
    Accessible.role: clickable ? Accessible.Button : Accessible.StaticText
    Accessible.name: fact.text
    Accessible.onPressAction: if (clickable) tapped()
}
