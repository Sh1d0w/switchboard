import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// A compact pill: model names, capability flags, presets.
Rectangle {
    id: chip
    property alias text: label.text
    property color tint: Ui.muted
    property bool filled: false
    property color ink: filled ? Qt.lighter(tint, 1.15) : tint // the text's and icon's colour
    property bool clickable: false
    property string tip: ""
    property string ariaName: "" // when the text hides (a tight form), the reader still gets a name
    signal clicked()
    property string icon: "" // optional, before the text (a name from src/icons)
    property string icon2: "" // optional, a second icon after the first (the resources chip's kinds)
    property bool turning: false // the first icon turns (a loader: something getting ready)
    // when > 0 the chip never grows past it and its text elides (a long repository name would
    // otherwise paint past its cell and under the header's buttons); the tip and ariaName carry
    // the full name
    property int maximumWidth: -1
    onTurningChanged: if (!turning) firstIcon.rotation = 0
    width: maximumWidth > 0 ? Math.min(content.implicitWidth + 14, maximumWidth) : implicitWidth
    implicitWidth: content.implicitWidth + 14
    implicitHeight: 20
    clip: true
    radius: Math.min(10, Math.max(Ui.smallRadius, 4))
    color: filled ? Qt.rgba(tint.r, tint.g, tint.b, hover.hovered && clickable ? 0.28 : 0.18) : "transparent"
    border.color: Qt.rgba(tint.r, tint.g, tint.b, filled ? 0 : 0.55)
    border.width: 1
    Behavior on color { ColorAnimation { duration: Ui.fast } }
    Row {
        id: content
        anchors.verticalCenter: parent.verticalCenter
        anchors.left: parent.left
        anchors.leftMargin: 7 // the chip's padding, from the left: when capped the text elides
                              // at the right edge instead of the row centre-splitting its overflow
        spacing: 4
        Icon {
            id: firstIcon
            anchors.verticalCenter: parent.verticalCenter
            visible: chip.icon !== ""
            name: chip.icon
            size: 12
            color: label.color
            RotationAnimation on rotation { running: chip.turning && chip.visible; from: 0; to: 360; duration: 1100; loops: Animation.Infinite }
        }
        Icon {
            anchors.verticalCenter: parent.verticalCenter
            visible: chip.icon2 !== ""
            name: chip.icon2
            size: 12
            color: label.color
        }
        Text {
            textFormat: Text.PlainText
            id: label
            anchors.verticalCenter: parent.verticalCenter
            color: chip.ink
            font.pixelSize: Ui.fontSmall
            elide: Text.ElideRight
            // from maximumWidth, not from the chip's own width: that width is derived from this
            // text's, and reading it back here is a binding loop Qt breaks with a zero width
            width: chip.maximumWidth > 0
                ? Math.max(0, Math.min(implicitWidth, chip.maximumWidth - 14 - (chip.icon !== "" ? 16 : 0) - (chip.icon2 !== "" ? 16 : 0)))
                : implicitWidth
        }
    }
    HoverHandler { id: hover; cursorShape: chip.clickable ? Qt.PointingHandCursor : Qt.ArrowCursor }
    TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; enabled: chip.clickable; onTapped: chip.clicked() }
    // A clickable chip is a button to a screen reader, and its tip its description (its
    // colour and icon say nothing there). With tabStop, Tab reaches it too (a ring shows
    // where) and Enter or Space clicks.
    property bool tabStop: false
    activeFocusOnTab: clickable && tabStop
    Keys.onReturnPressed: (e) => { if (clickable) clicked(); else e.accepted = false }
    Keys.onEnterPressed: (e) => { if (clickable) clicked(); else e.accepted = false }
    Keys.onSpacePressed: (e) => { if (clickable) clicked(); else e.accepted = false }
    Rectangle {
        visible: chip.activeFocus && chip.clickable
        anchors.fill: parent
        anchors.margins: -2
        radius: chip.radius + 2
        color: "transparent"
        border.color: Ui.accent
        border.width: 1
    }
    Accessible.role: clickable ? Accessible.Button : Accessible.StaticText
    Accessible.name: chip.ariaName !== "" ? chip.ariaName : label.text
    Accessible.description: chip.tip
    Accessible.focusable: clickable && tabStop
    Accessible.onPressAction: if (clickable) clicked()
    // the tip shows as plain text, whatever it holds (file names from repositories)
    ToolTip {
        id: tt
        visible: hover.hovered && chip.tip !== ""
        delay: 300
        text: chip.tip
        width: Math.min(implicitWidth, 440) // long tips wrap
        contentItem: Text { text: tt.text; textFormat: Text.PlainText; font: tt.font; wrapMode: Text.Wrap; color: tt.Material.foreground }
    }
}
